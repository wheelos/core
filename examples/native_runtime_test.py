#!/usr/bin/env python3
"""Verify the assembled runtime through its public shell interface."""

import os
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path

runtime = Path(sys.argv.pop(1))
if not runtime.is_absolute() and os.environ.get("TEST_SRCDIR"):
    runtime = Path(os.environ["TEST_SRCDIR"]) / os.environ["TEST_WORKSPACE"] / runtime
RUNTIME = runtime.resolve()


class NativeRuntimeTest(unittest.TestCase):
    def test_setup_loads_python_bindings(self):
        env = dict(os.environ)
        for key in (
            "WHEELOS_RUNTIME_ROOT",
            "PYTHONPATH",
            "LD_LIBRARY_PATH",
            "RUNFILES_DIR",
            "RUNFILES_MANIFEST_FILE",
        ):
            env.pop(key, None)
        result = subprocess.run(
            [
                "bash",
                "-c",
                'source "$1/bin/setup.bash" && '
                'python3 -c "from pycyber import cyber; '
                'from pycyber.proto import record_pb2"',
                "test",
                str(RUNTIME),
            ],
            env=env,
            capture_output=True,
            text=True,
            timeout=30,
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        result = subprocess.run(
            [
                "bash",
                "-c",
                'source "$1/bin/setup.bash" && example time',
                "test",
                str(RUNTIME),
            ],
            env=env,
            capture_output=True,
            text=True,
            timeout=30,
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("test time", result.stdout)

    def test_relocated_runtime_runs_native_timer(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory) / "runtime with spaces"
            shutil.copytree(RUNTIME, root)
            env = dict(os.environ)
            for key in (
                "WHEELOS_RUNTIME_ROOT",
                "LD_LIBRARY_PATH",
                "PYTHONPATH",
                "RUNFILES_DIR",
                "RUNFILES_MANIFEST_FILE",
            ):
                env.pop(key, None)
            env["CYBER_DOMAIN_ID"] = str(40 + os.getpid() % 100)
            env["CYBER_IP"] = "127.0.0.1"
            log = Path(directory) / "mainboard.log"
            with log.open("w") as output:
                process = subprocess.Popen(
                    [
                        "bash",
                        "-c",
                        'source "$1/bin/setup.bash" && unset WHEELOS_RUNTIME_ROOT && '
                        "exec mainboard -d "
                        "dag/timer_component_example/timer.dag",
                        "test",
                        str(root),
                    ],
                    cwd=directory,
                    env=env,
                    stdout=output,
                    stderr=subprocess.STDOUT,
                )
                try:
                    deadline = time.monotonic() + 25
                    while time.monotonic() < deadline and process.poll() is None:
                        if (
                            "timer_component_example: Write drivermsg"
                            in log.read_text()
                        ):
                            break
                        time.sleep(0.1)
                    else:
                        self.fail(log.read_text())
                finally:
                    if process.poll() is None:
                        process.send_signal(signal.SIGINT)
                    try:
                        process.wait(timeout=15)
                    except subprocess.TimeoutExpired:
                        process.kill()
                        process.wait()
                self.assertEqual(process.returncode, 0, log.read_text())

    def test_cyber_launch_starts_timer(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory) / "runtime"
            shutil.copytree(RUNTIME, root)
            env = dict(os.environ)
            for key in (
                "WHEELOS_RUNTIME_ROOT",
                "LD_LIBRARY_PATH",
                "PYTHONPATH",
                "RUNFILES_DIR",
                "RUNFILES_MANIFEST_FILE",
            ):
                env.pop(key, None)
            env["CYBER_DOMAIN_ID"] = str(140 + os.getpid() % 60)
            env["CYBER_IP"] = "127.0.0.1"
            log = Path(directory) / "launch.log"
            with log.open("w") as output:
                process = subprocess.Popen(
                    [
                        "bash",
                        "-c",
                        'source "$1/bin/setup.bash" && exec cyber_launch start '
                        "launch/robot/robot.launch",
                        "test",
                        str(root),
                    ],
                    cwd=directory,
                    env=env,
                    stdout=output,
                    stderr=subprocess.STDOUT,
                )
                try:
                    deadline = time.monotonic() + 25
                    while time.monotonic() < deadline and process.poll() is None:
                        if (
                            "timer_component_example: Write drivermsg"
                            in log.read_text()
                        ):
                            break
                        time.sleep(0.1)
                    else:
                        self.fail(log.read_text())
                finally:
                    if process.poll() is None:
                        process.send_signal(signal.SIGINT)
                    try:
                        process.wait(timeout=15)
                    except subprocess.TimeoutExpired:
                        process.kill()
                        process.wait()
                self.assertEqual(process.returncode, 0, log.read_text())


if __name__ == "__main__":
    unittest.main()
