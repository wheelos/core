#!/usr/bin/env python3
"""Verify packaged runtime trees using the native runtime smoke tests."""

import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

runfiles = Path(os.environ["TEST_SRCDIR"]) / os.environ["TEST_WORKSPACE"]


class NativeDeliveryTest(unittest.TestCase):
    def _assert_deb_matches_host_architecture(self, deb):
        host_arch = subprocess.run(
            ["dpkg", "--print-architecture"],
            check=True,
            capture_output=True,
            text=True,
        ).stdout.strip()
        deb_arch = subprocess.run(
            ["dpkg-deb", "-f", str(deb), "Architecture"],
            check=True,
            capture_output=True,
            text=True,
        ).stdout.strip()
        self.assertEqual(deb_arch, host_arch, str(deb))

    def test_archive_and_debian_installation(self):
        archive, deb = (runfiles / arg for arg in sys.argv[1:3])
        self._assert_deb_matches_host_architecture(deb)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            archive_root = root / "archive"
            deb_root = root / "deb"
            archive_root.mkdir()
            deb_root.mkdir()
            subprocess.run(
                ["tar", "-xzf", str(archive), "-C", str(archive_root)], check=True
            )
            subprocess.run(["dpkg-deb", "-x", str(deb), str(deb_root)], check=True)
            for runtime in (archive_root, deb_root / "opt/wheelos/robot"):
                with self.subTest(runtime=runtime):
                    for path in runtime.rglob("*"):
                        if path.is_symlink():
                            self.assertFalse(path.readlink().is_absolute(), str(path))
                            self.assertTrue(path.exists(), str(path))
                            self.assertTrue(
                                path.resolve().is_relative_to(runtime), str(path)
                            )
                    subprocess.run(
                        [
                            sys.executable,
                            str(Path(__file__).with_name("native_runtime_test.py")),
                            str(runtime),
                        ],
                        check=True,
                        timeout=120,
                    )

    def test_core_debian_installation(self):
        deb = runfiles / sys.argv[3]
        self._assert_deb_matches_host_architecture(deb)
        with tempfile.TemporaryDirectory() as directory:
            subprocess.run(["dpkg-deb", "-x", str(deb), directory], check=True)
            runtime = Path(directory) / "opt/wheelos/core"
            for name in ("bin", "lib", "conf", "dag", "launch", "assets"):
                self.assertTrue((runtime / name).is_dir(), name)
            subprocess.run(
                [
                    "bash",
                    "-c",
                    'source "$1/bin/setup.bash" && '
                    "command -v mainboard cyber_recorder cyber_monitor cyber_launch && "
                    'cyber_launch --help && python3 -c "from pycyber import cyber"',
                    "test",
                    str(runtime),
                ],
                env={"PATH": os.environ["PATH"]},
                check=True,
                timeout=30,
            )


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
