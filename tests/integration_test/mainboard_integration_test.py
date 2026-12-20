#!/usr/bin/env python3

# Copyright 2026 WheelOS. All Rights Reserved.
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

import os
import shutil
import signal
import subprocess
import tempfile
import time
import unittest
from pathlib import Path


def _runfile(*parts):
    return os.path.join(os.environ["TEST_SRCDIR"], os.environ["TEST_WORKSPACE"], *parts)


def _mainboard_environment(runtime_root=None):
    root = runtime_root or str(
        Path(_runfile("cyber", "conf", "cyber.pb.conf")).resolve().parents[1]
    )
    return {
        **os.environ,
        "GLOG_logtostderr": "1",
        "WHEELOS_RUNTIME_ROOT": root,
    }


def _run_mainboard(*args):
    return subprocess.run(
        [_runfile("cyber", "mainboard", "mainboard"), *args],
        capture_output=True,
        env=_mainboard_environment(),
        text=True,
        timeout=10,
    )


class MainboardIntegrationTest(unittest.TestCase):
    def test_missing_dag_option_exits_with_argument_error(self):
        result = _run_mainboard("--process_name", "mainboard-integration-test")

        self.assertEqual(1, result.returncode)
        self.assertIn("-d parameter must be specified", result.stdout + result.stderr)

    def test_missing_dag_file_exits_after_load_failure(self):
        result = _run_mainboard("-d", "mainboard_missing_input.dag")

        self.assertEqual(255, result.returncode)
        self.assertIn("Failed to resolve dag config:", result.stdout + result.stderr)
        self.assertIn("module start error.", result.stdout + result.stderr)

    def test_loaded_timer_component_stops_cleanly(self):
        component_library = _runfile(
            "examples",
            "components",
            "timer_component_example",
            "libtimer_component_example.so",
        )
        with tempfile.TemporaryDirectory() as software_root:
            shutil.copytree(
                _runfile("cyber", "conf"),
                os.path.join(software_root, "cyber", "conf"),
            )
            dag_path = os.path.join(software_root, "timer.dag")
            with open(dag_path, "w") as dag_file:
                dag_file.write("""module_config {
  module_library: "%s"
  timer_components {
    class_name: "TimerComponentSample"
    config {
      name: "mainboard-timer-component"
      interval: 10
    }
  }
}
""" % component_library)

            with tempfile.TemporaryFile(mode="w+") as log_file:
                with subprocess.Popen(
                    [
                        _runfile("cyber", "mainboard", "mainboard"),
                        "--process_name",
                        "mainboard-timer-component-test",
                        "-d",
                        dag_path,
                    ],
                    stdout=log_file,
                    stderr=subprocess.STDOUT,
                    env=_mainboard_environment(os.path.join(software_root, "cyber")),
                    text=True,
                ) as process:
                    try:
                        deadline = time.monotonic() + 15
                        output = ""
                        while time.monotonic() < deadline and process.poll() is None:
                            log_file.seek(0)
                            output = log_file.read()
                            if "timer_component_example: Write drivermsg" in output:
                                break
                            time.sleep(0.05)
                        else:
                            self.fail(
                                "Timer component did not publish "
                                f"(exit={process.poll()}):\n{output}"
                            )
                        process.send_signal(signal.SIGINT)
                        process.wait(timeout=10)
                        log_file.seek(0)
                        self.assertEqual(0, process.returncode, log_file.read())
                    finally:
                        if process.poll() is None:
                            process.send_signal(signal.SIGINT)
                            process.wait(timeout=5)


if __name__ == "__main__":
    unittest.main()
