"""Load declared CcInfo/runtime-runfiles libraries after relocation."""

import json
import os
import shutil
import subprocess
import sys
import unittest
import uuid
from pathlib import Path


class RuntimeLibraryTest(unittest.TestCase):
    def test_python_executable_external_runfiles_are_relocatable(self):
        directory = Path(".runtime-python-" + uuid.uuid4().hex).resolve()
        directory.mkdir()
        self.addCleanup(shutil.rmtree, directory)
        root = directory / "relocated runtime"
        shutil.copytree(Path(__file__).parent / "fixture_layout", root, symlinks=True)
        for path, _, _ in os.walk(root):
            Path(path).chmod(0o755)
        result = subprocess.run(
            [
                "bash",
                "-c",
                'source "$1/bin/setup.bash"; fixture_diagnose "space argument"',
                "test",
                str(root),
            ],
            env={"PATH": os.environ["PATH"], "LD_LIBRARY_PATH": "/not/a/build/cache"},
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(json.loads(result.stdout), [str(root), ["space argument"]])

    def test_declared_shared_library_closure_is_relocatable(self):
        directory = Path(".runtime-libraries-" + uuid.uuid4().hex).resolve()
        directory.mkdir()
        self.addCleanup(shutil.rmtree, directory)
        root = directory / "relocated runtime"
        shutil.copytree(Path(__file__).parent / "fixture_layout", root, symlinks=True)
        for path, _, _ in os.walk(root):
            Path(path).chmod(0o755)
        self.assertTrue((root / "lib/libfixture_dependency.so").is_file())
        result = subprocess.run(
            [
                "bash",
                "-c",
                'source "$1/bin/setup.bash"; exec "$2" -c "$3" "$4"',
                "test",
                str(root),
                sys.executable,
                "import ctypes, sys; "
                "library = ctypes.CDLL(sys.argv[1]); "
                "sys.exit(0 if library.runtime_component_value() == 7 else 1)",
                str(root / "lib/libfixture_component.so"),
            ],
            env={"PATH": os.environ["PATH"], "LD_LIBRARY_PATH": "/not/a/build/cache"},
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(result.returncode, 0, result.stderr)


if __name__ == "__main__":
    unittest.main()
