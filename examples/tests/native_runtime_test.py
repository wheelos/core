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


def copy_runtime(destination):
    shutil.copytree(
        RUNTIME, destination, symlinks=not (RUNTIME / "bin/setup.bash").is_symlink()
    )


class NativeRuntimeTest(unittest.TestCase):
    def test_product_shares_core_library(self):
        library = RUNTIME / "lib/libcyber_Slibcyber_Ucore.so"
        self.assertTrue(library.is_file())
        runfiles_projection = (RUNTIME / "bin/setup.bash").is_symlink()
        if not runfiles_projection:
            self.assertFalse(library.is_symlink())
        paths = list(RUNTIME.rglob("libcyber_Slibcyber_Ucore.so"))
        self.assertIn(library, paths)
        for path in paths:
            if path != library:
                self.assertTrue(path.is_symlink(), str(path))
                if not runfiles_projection:
                    self.assertFalse(path.readlink().is_absolute())
                self.assertEqual(path.resolve(), library.resolve())

        extension = RUNTIME / "lib/python/_main/cyber/python/internal/_cyber_wrapper.so"
        self.assertTrue(extension.is_file())
        for path in RUNTIME.rglob("_cyber_wrapper.so"):
            if path != extension:
                self.assertTrue(path.is_symlink(), str(path))
                if not runfiles_projection:
                    self.assertFalse(path.readlink().is_absolute())
                self.assertEqual(path.resolve(), extension.resolve())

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
                'source "$1/bin/setup.bash" && "$1/bin/python_examples/example" time',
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
            copy_runtime(root)
            (root / "assets/example").mkdir(parents=True)
            (root / "assets/example/config.pb.txt").write_text("content: 'test'\n")
            (root / "conf/example.pb.txt").write_text("content: 'test'\n")
            (root / "conf/example.flags").write_text("--minloglevel=0\n")
            common_dag = root / "dag/common_component_example/common.dag"
            common_dag.chmod(0o644)
            common_dag.write_text(
                common_dag.read_text().replace(
                    'name : "common"',
                    'name : "common"\n'
                    '            config_file_path: "conf/example.pb.txt"',
                )
            )
            dag = root / "dag/timer_component_example/timer.dag"
            dag.chmod(0o644)
            dag.write_text(
                dag.read_text().replace(
                    "interval : 10",
                    'config_file_path: "assets/example/config.pb.txt"\n'
                    '            flag_file_path: "conf/example.flags"\n'
                    "            interval : 10",
                )
            )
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
                        "exec mainboard "
                        "-d dag/common_component_example/common.dag "
                        "-d dag/timer_component_example/timer.dag",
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
                        text = log.read_text()
                        if all(
                            marker in text
                            for marker in (
                                "Commontest component init",
                                "timer_component_example: Write drivermsg",
                                '[CONFIG] "conf/example.pb.txt"',
                                "[ASSET] example/config.pb.txt",
                                '[CONFIG] "conf/example.flags"',
                            )
                        ):
                            break
                        time.sleep(0.1)
                    else:
                        self.fail(log.read_text())
                    mapped_core = {
                        line.split(maxsplit=5)[-1].strip()
                        for line in Path(f"/proc/{process.pid}/maps")
                        .read_text()
                        .splitlines()
                        if "libcyber_Slibcyber_Ucore.so" in line
                    }
                    self.assertEqual(
                        mapped_core, {str(root / "lib/libcyber_Slibcyber_Ucore.so")}
                    )
                    maps = Path(f"/proc/{process.pid}/maps").read_text()
                    self.assertIn("libcommon_component_example.so", maps)
                    self.assertIn("libtimer_component_example.so", maps)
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
            copy_runtime(root)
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
                        "launch/timer_component_example/timer.launch",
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
