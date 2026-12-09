#!/usr/bin/env python3
"""Exercise materialized CUDA zero-copy and inference examples in gpu_runtime."""

import os
import shutil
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


class GpuRuntimeSmokeTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.directory = Path(self.temporary.name)
        self.runtime = self.directory / "runtime"
        shutil.copytree(RUNTIME, self.runtime)
        self.runtime_dir = self.directory / "xdg_runtime"
        self.runtime_dir.mkdir(mode=0o700)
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
        ):
            self.env.pop(key, None)
        sourced = subprocess.run(
            [
                "bash",
                "-c",
                'source "$1/bin/setup.bash" && env -0',
                "test",
                str(self.runtime),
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
        self.env["XDG_RUNTIME_DIR"] = str(self.runtime_dir)
        self.env["GLOG_logtostderr"] = "1"
        self.env["CYBER_IP"] = "127.0.0.1"
        self.env["CYBER_DOMAIN_ID"] = str(40 + os.getpid() % 160)
        self.env["PYTHONUNBUFFERED"] = "1"

    def start(self, *args):
        log = tempfile.TemporaryFile(mode="w+")
        self.logs.append(log)
        process = subprocess.Popen(
            [str(self.runtime / args[0]), *args[1:]],
            cwd=self.directory,
            env=self.env,
            stdout=log,
            stderr=subprocess.STDOUT,
        )
        self.processes.append((process, log))
        return process, log

    def wait_for(self, process, log, text, timeout=30):
        deadline = time.monotonic() + timeout
        output = ""
        while time.monotonic() < deadline:
            log.seek(0)
            output = log.read()
            if text in output:
                return output
            if process.poll() is not None:
                break
            time.sleep(0.1)
        self.fail(f"Missing {text!r}; exit={process.poll()}:\n{output}")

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
        self.processes.clear()
        for log in self.logs:
            log.close()
        self.logs.clear()
        if failures:
            self.fail("\n".join(failures))

    def test_gpu_inference_pipeline(self):
        image = self.directory / "red.ppm"
        image.write_bytes(b"P6\n64 64\n255\n" + bytes((255, 0, 0)) * (64 * 64))

        listener, listener_log = self.start(
            "bin/gpu_examples/gpu_inference_listener", "1"
        )
        talker, talker_log = self.start(
            "bin/gpu_examples/gpu_inference_talker", str(image), "5"
        )
        self.assertEqual(
            talker.wait(timeout=40), 0, (talker_log.seek(0), talker_log.read())[1]
        )
        self.wait_for(listener, listener_log, "Inference frame=4 class=1")
        listener.send_signal(signal.SIGINT)
        self.assertEqual(listener.wait(timeout=15), 0)
        listener_log.seek(0)
        output = listener_log.read()
        self.assertIn("Received 5 frames; inference errors=0", output)

    def test_gpu_talker_and_listener(self):
        listener, listener_log = self.start("bin/gpu_examples/gpu_listener")
        talker, talker_log = self.start("bin/gpu_examples/gpu_talker")
        self.wait_for(talker, talker_log, "GPU Talker initialized.")
        self.wait_for(listener, listener_log, "Received frame ")
        talker.send_signal(signal.SIGINT)
        self.assertEqual(talker.wait(timeout=15), 0)
        listener.send_signal(signal.SIGINT)
        self.assertEqual(listener.wait(timeout=15), 0)


if __name__ == "__main__":
    unittest.main()
