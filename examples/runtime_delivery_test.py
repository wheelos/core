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
        examples = (
            Path(os.environ["TEST_SRCDIR"]) / os.environ["TEST_WORKSPACE"] / "examples"
        )
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            archive = root / "archive"
            installed = root / "installed"
            archive.mkdir()
            installed.mkdir()
            subprocess.run(
                ["tar", "-xzf", str(examples / "runtime.tar.gz"), "-C", str(archive)],
                check=True,
            )
            subprocess.run(
                [str(examples / "runtime_install"), "--destdir=" + str(installed)],
                check=True,
            )
            for runtime in (archive, installed):
                with self.subTest(runtime=runtime.name):
                    subprocess.run(
                        [
                            sys.executable,
                            str(examples / "runtime_smoke_test.py"),
                            runtime,
                        ],
                        check=True,
                        timeout=120,
                    )


if __name__ == "__main__":
    unittest.main()
