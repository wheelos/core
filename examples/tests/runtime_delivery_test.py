#!/usr/bin/env python3
"""Verify the example product after archive extraction and pkg_install."""

import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path


class RuntimeDeliveryTest(unittest.TestCase):
    def test_delivery_paths(self):
        runfiles = Path(os.environ["TEST_SRCDIR"]) / os.environ["TEST_WORKSPACE"]
        archive_file, deb_file = (runfiles / arg for arg in sys.argv[1:3])
        smoke_test = Path(__file__).with_name("runtime_smoke_test.py")
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            archive = root / "archive"
            installed = root / "installed"
            archive.mkdir()
            installed.mkdir()
            subprocess.run(
                ["tar", "-xzf", str(archive_file), "-C", str(archive)],
                check=True,
            )
            subprocess.run(
                ["dpkg-deb", "-x", str(deb_file), str(installed)],
                check=True,
            )
            for runtime in (archive, installed / "opt/wheelos/robot"):
                with self.subTest(runtime=runtime.name):
                    subprocess.run(
                        [
                            sys.executable,
                            str(smoke_test),
                            runtime,
                        ],
                        check=True,
                        timeout=120,
                    )


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
