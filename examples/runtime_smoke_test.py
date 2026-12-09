#!/usr/bin/env python3
"""Exercise the actual examples in a built, installed, or extracted runtime."""

import atexit
import os
import signal
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path

runtime_argument = Path(sys.argv.pop(1))
if not runtime_argument.is_absolute() and "TEST_SRCDIR" in os.environ:
    runtime_argument = (
        Path(os.environ["TEST_SRCDIR"])
        / os.environ["TEST_WORKSPACE"]
        / runtime_argument
    )
RUNTIME = runtime_argument.resolve()
if RUNTIME.is_file():
    unpacked = tempfile.TemporaryDirectory()
    atexit.register(unpacked.cleanup)
    subprocess.run(["tar", "-xzf", str(RUNTIME), "-C", unpacked.name], check=True)
    RUNTIME = Path(unpacked.name)


class RuntimeSmokeTest(unittest.TestCase):
    _domain_counter = 0

    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.directory = Path(self.temporary.name)
        self.processes = []
        self.logs = []
        self.addCleanup(self.stop)
        self.env = os.environ.copy()
        for key in (
            "WHEELOS_RUNTIME_ROOT",
            "GLOG_log_dir",
            "RUNFILES_DIR",
            "RUNFILES_MANIFEST_FILE",
            "PYTHONPATH",
            "LD_LIBRARY_PATH",
        ):
            self.env.pop(key, None)
        sourced = subprocess.run(
            [
                "bash",
                "-c",
                'source "$1/bin/setup.bash" && env -0',
                "test",
                str(RUNTIME),
            ],
            cwd=self.directory,
            env=self.env,
            capture_output=True,
            check=True,
        )
        self.env = dict(
            item.decode().split("=", 1)
            for item in sourced.stdout.split(b"\0")
            if item and b"=" in item
        )
        self.env["GLOG_logtostderr"] = "1"
        self.env["CYBER_IP"] = "127.0.0.1"
        type(self)._domain_counter += 1
        self.env["CYBER_DOMAIN_ID"] = str(
            40 + (os.getpid() + type(self)._domain_counter) % 180
        )
        self.env["PYTHONUNBUFFERED"] = "1"

    def start(self, *args):
        log = tempfile.TemporaryFile(mode="w+")
        self.logs.append(log)
        process = subprocess.Popen(
            [str(RUNTIME / args[0]), *args[1:]],
            cwd=self.directory,
            env=self.env,
            stdout=log,
            stderr=subprocess.STDOUT,
        )
        self.processes.append((process, log))
        return process, log

    def wait_for(self, process, log, text):
        deadline = time.monotonic() + 25
        output = ""
        while time.monotonic() < deadline:
            log.seek(0)
            output = log.read()
            if text in output:
                return
            if process.poll() is not None:
                break
            time.sleep(0.1)
        all_logs = []
        for idx, (proc, proc_log) in enumerate(self.processes):
            proc_log.seek(0)
            all_logs.append(
                f"--- process[{idx}] exit={proc.poll()} ---\n{proc_log.read()}"
            )
        self.fail(
            f"Missing {text!r}; exit={process.poll()}:\n{output}\n"
            + "\n".join(all_logs)
        )

    def stop(self):
        for process, _ in reversed(self.processes):
            if process.poll() is None:
                process.send_signal(signal.SIGINT)
        failures = []
        for process, log in reversed(self.processes):
            try:
                result = process.wait(timeout=15)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
                result = "timeout"
            if result != 0:
                log.seek(0)
                failures.append(f"exit={result}:\n{log.read()}")
        for log in self.logs:
            log.close()
        if failures:
            self.fail("\n".join(failures))

    def test_pubsub(self):
        listener, listener_log = self.start("bin/examples/listener")
        self.start("bin/examples/talker")
        self.wait_for(listener, listener_log, "msgcontent->Hello, apollo!")

    def test_python_pubsub(self):
        listener, log = self.start("bin/python_examples/example", "listener")
        self.start("bin/python_examples/example", "talker")
        self.wait_for(listener, log, "I am python talker.")

    def test_python_service(self):
        self.start("bin/python_examples/example", "service")
        client, log = self.start("bin/python_examples/example", "client")
        self.wait_for(client, log, "svr: Hello client!")

    def test_setup_supports_canonical_python_imports(self):
        extensions = list((RUNTIME / "lib/python").rglob("_cyber_wrapper*.so"))
        self.assertEqual(len(extensions), 1, extensions)
        self.assertFalse((RUNTIME / "lib/_cyber_wrapper.so").exists())
        for statement in (
            "from pycyber import cyber, cyber_time, cyber_timer, parameter, record",
            "from pycyber.proto import record_pb2",
        ):
            result = subprocess.run(
                [
                    "bash",
                    "-c",
                    'source "$1/bin/setup.bash"; python3 -c "$2"',
                    "test",
                    str(RUNTIME),
                    statement,
                ],
                cwd=self.directory,
                env=self.env,
                capture_output=True,
                text=True,
                timeout=15,
            )
            self.assertEqual(result.returncode, 0, result.stderr)

    def test_setup_does_not_install_legacy_python_modules(self):
        statement = """
import importlib
for module in ("cyber", "cyber_time", "cyber_timer", "parameter", "record"):
    name = "cyber.python.cyber_py3." + module
    try:
        importlib.import_module(name)
    except ModuleNotFoundError as error:
        if not (error.name == name or name.startswith(error.name + ".")):
            raise
    else:
        raise AssertionError(f"legacy module is importable: {name}")
"""
        result = subprocess.run(
            [
                "bash",
                "-c",
                'source "$1/bin/setup.bash"; python3 -c "$2"',
                "test",
                str(RUNTIME),
                statement,
            ],
            cwd=self.directory,
            env=self.env,
            capture_output=True,
            text=True,
            timeout=15,
        )
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_common_launch(self):
        launch, log = self.start(
            "bin/cyber_launch", "start", "launch/common_component_example/common.launch"
        )
        self.start("bin/common_component_example/channel_prediction_writer")
        self.start("bin/common_component_example/channel_test_writer")
        self.wait_for(launch, log, "Start common component Proc")

    def test_timer_launch(self):
        launch, log = self.start(
            "bin/cyber_launch", "start", "launch/timer_component_example/timer.launch"
        )
        self.wait_for(launch, log, "timer_component_example: Write drivermsg")

    def test_record_paths_are_explicit(self):
        for executable, option in (
            ("bin/examples/record", "<output.record>"),
            ("bin/record_play/record_play_example", "--record=<record>"),
            ("bin/record_play/record_play_tool_example", "--source=<record>"),
        ):
            result = subprocess.run(
                [str(RUNTIME / executable)],
                cwd=self.directory,
                env=self.env,
                capture_output=True,
                text=True,
                timeout=10,
            )
            self.assertNotEqual(result.returncode, 0)
            self.assertIn(option, result.stderr)
        self.assertEqual(list(self.directory.iterdir()), [])
        output = self.directory / "example.record"
        env = self.env.copy()
        env.pop("WHEELOS_RUNTIME_ROOT", None)
        result = subprocess.run(
            [str(RUNTIME / "bin/examples/record"), str(output)],
            cwd=self.directory,
            env=env,
            capture_output=True,
            text=True,
            timeout=15,
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertTrue(output.is_file())
        self.assertIn("100:100", result.stderr)


if __name__ == "__main__":
    unittest.main()
