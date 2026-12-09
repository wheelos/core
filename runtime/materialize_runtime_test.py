"""Filesystem, relocation, runfiles, and archive contracts."""

import json
import os
import shutil
import subprocess
import tarfile
import unittest
import uuid
from pathlib import Path

try:
    from runtime import materialize_runtime as materializer
except ImportError:
    import materialize_runtime as materializer


class RuntimeTest(unittest.TestCase):
    def setUp(self):
        self.directory = Path(".runtime-test-" + uuid.uuid4().hex).resolve()
        self.directory.mkdir()
        self.addCleanup(shutil.rmtree, self.directory)
        self.source = self.directory / "source"
        self.source.mkdir()
        self.runtime = self.directory / "runtime"

    def file(self, name, contents="test"):
        path = self.source / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(contents)
        return str(path)

    def test_setup_switches_runtimes_without_duplicate_paths(self):
        materializer.materialize({}, self.runtime)
        other = self.directory / "other runtime"
        materializer.materialize({}, other)
        external_path = str(self.directory / "library-*")
        result = subprocess.run(
            [
                "bash",
                "-c",
                'source "$1/bin/setup.bash"; source "$1/bin/setup.bash"; '
                'source "$2/bin/setup.bash"; '
                "python3 -c 'import json,os; print(json.dumps("
                '[os.environ["WHEELOS_RUNTIME_ROOT"], os.environ["PATH"], '
                'os.environ["LD_LIBRARY_PATH"], os.environ["PYTHONPATH"], '
                'os.environ["TERM"]]))\'',
                "test",
                str(self.runtime),
                str(other),
            ],
            env={"PATH": os.environ["PATH"], "LD_LIBRARY_PATH": external_path},
            capture_output=True,
            text=True,
            check=True,
        )
        root, path, libraries, pythonpath, term = json.loads(result.stdout)
        self.assertEqual(root, str(other))
        self.assertEqual(term, "xterm")
        for value in (path, libraries, pythonpath):
            self.assertNotIn(str(self.runtime), value)
        self.assertEqual(path.split(":").count(str(other / "bin")), 1)
        self.assertIn(external_path, libraries.split(":"))
        explicit_term = subprocess.check_output(
            [
                "bash",
                "-c",
                'source "$1/bin/setup.bash"; printf "%s" "$TERM"',
                "test",
                str(self.runtime),
            ],
            env={"PATH": os.environ["PATH"], "TERM": "dumb"},
            text=True,
        )
        self.assertEqual(explicit_term, "dumb")

    def test_setup_leaves_sysmo_policy_to_the_caller(self):
        materializer.materialize({}, self.runtime)
        command = [
            "bash",
            "-c",
            'source "$1/bin/setup.bash"; printf "%s" "${sysmo_start-unset}"',
            "test",
            str(self.runtime),
        ]
        for value in (None, "1"):
            env = {"PATH": os.environ["PATH"]}
            if value is not None:
                env["sysmo_start"] = value
            self.assertEqual(
                subprocess.check_output(command, env=env, text=True), value or "unset"
            )

    def test_copy_directory_libraries_and_relocation(self):
        config = self.file("conf/example.pb.txt")
        library = self.file("libexample.so", "library")
        materializer.materialize(
            {
                "files": [
                    [config, "conf/example/example.pb.txt"],
                    [str(self.source / "conf"), "share/example/configs"],
                ],
                "libraries": [library],
            },
            self.runtime,
        )
        moved = self.directory / "relocated runtime"
        self.runtime.rename(moved)
        shutil.rmtree(self.source)
        self.assertEqual((moved / "conf/example/example.pb.txt").read_text(), "test")
        self.assertEqual(
            (moved / "share/example/configs/example.pb.txt").read_text(), "test"
        )
        self.assertEqual((moved / "lib/libexample.so").read_text(), "library")
        self.assertFalse(any(path.is_symlink() for path in moved.rglob("*")))
        for directory in (
            "assets/models",
            "bin",
            "conf",
            "dag",
            "launch",
            "lib/python",
        ):
            self.assertTrue((moved / directory).is_dir())
        self.assertFalse((moved / "bin/commands").exists())

    def test_shared_library_collisions(self):
        first = self.file("one/libshared.so", "same")
        same = self.file("two/libshared.so", "same")
        different = self.file("three/libshared.so", "different")
        materializer.materialize({"libraries": [first, same]}, self.runtime)
        self.assertEqual((self.runtime / "lib/libshared.so").read_text(), "same")
        conflicting = self.directory / "conflicting"
        with self.assertRaisesRegex(ValueError, "conflicting runtime contents"):
            materializer.materialize({"libraries": [first, different]}, conflicting)
        self.assertFalse(conflicting.exists())

    def test_runfiles_share_product_library_after_relocation_and_archive(self):
        library = self.file("libshared.so", "library")
        extension = self.file("_cyber_wrapper.so", "extension")
        unrelated = self.file("other/libshared.so", "other")
        runfile = "share/module/runfiles/repo/libshared.so"
        other_runfile = "bin/tool.runfiles/repo/libshared.so"
        python_extension = "lib/python/repo/_cyber_wrapper.so"
        extension_runfile = "bin/tool.runfiles/repo/_cyber_wrapper.so"
        modes = self.directory / "modes.json"
        materializer.materialize(
            {
                "files": [
                    [library, runfile],
                    [unrelated, other_runfile],
                    [extension, python_extension],
                    [extension, extension_runfile],
                ],
                "libraries": [library],
            },
            self.runtime,
            modes,
        )
        moved = self.directory / "relocated runtime"
        self.runtime.rename(moved)
        shutil.rmtree(self.source)
        self.assertTrue((moved / runfile).is_symlink())
        self.assertFalse((moved / runfile).readlink().is_absolute())
        self.assertEqual((moved / runfile).resolve(), moved / "lib/libshared.so")
        self.assertFalse((moved / other_runfile).is_symlink())
        self.assertEqual((moved / other_runfile).read_text(), "other")
        self.assertTrue((moved / extension_runfile).is_symlink())
        self.assertEqual(
            (moved / extension_runfile).resolve(), moved / python_extension
        )
        archive = self.directory / "runtime.tar"
        materializer.archive_tree(moved, archive, modes)
        with tarfile.open(archive) as result:
            self.assertTrue(result.getmember(runfile).issym())
            self.assertFalse(result.getmember(runfile).linkname.startswith("/"))
            self.assertTrue(result.getmember(extension_runfile).issym())

    def test_python_extension_inside_runfiles_directory_is_not_self_linked(self):
        extension = self.file("_extension.so", "extension")
        destination = "lib/python/repo/runfiles/_extension.so"
        materializer.materialize({"files": [[extension, destination]]}, self.runtime)
        self.assertFalse((self.runtime / destination).is_symlink())
        self.assertEqual((self.runtime / destination).read_text(), "extension")

    def test_missing_traversal_conflicts_and_reserved_files(self):
        first, second = self.file("one", "one"), self.file("two", "two")
        for manifest, exception in (
            ({"files": [["missing", "conf/example/file"]]}, FileNotFoundError),
            ({"files": [[first, "../escape"]]}, ValueError),
            ({"files": [[first, "conf/../escape"]]}, ValueError),
            ({"files": [[first, "/absolute"]]}, ValueError),
            ({"files": [[first, "conf//bad"]]}, ValueError),
            (
                {
                    "files": [
                        [first, "conf/example/file"],
                        [second, "conf/example/file"],
                    ]
                },
                ValueError,
            ),
            (
                {
                    "files": [
                        [first, "conf/example/file"],
                        [second, "conf/example/file/x"],
                    ]
                },
                ValueError,
            ),
            ({"files": [[first, "assets/models"]]}, ValueError),
            ({"files": [[first, "lib/python"]]}, ValueError),
            ({"files": [[first, "bin/setup.bash"]]}, ValueError),
            ({"modules": ["example", "example"]}, ValueError),
            ({"python_imports": ["../outside"]}, ValueError),
            ({"executables": ["bin/missing"]}, FileNotFoundError),
        ):
            with self.subTest(manifest=manifest), self.assertRaises(exception):
                materializer.materialize(manifest, self.runtime)
            self.assertFalse(self.runtime.exists())
        materializer.materialize(
            {"files": [[first, "share/example/file"], [first, "share/example/file"]]},
            self.runtime,
        )
        self.assertEqual((self.runtime / "share/example/file").read_text(), "one")

    def test_nested_resources_and_former_legacy_destinations(self):
        first = self.file("first", "one")
        second = self.file("second", "two")
        materializer.materialize(
            {
                "files": [
                    [first, "conf/module/one/config.pb"],
                    [second, "conf/module/two/config.pb"],
                    [first, "conf/runtime.json"],
                    [second, "conf/core/runtime.env"],
                ]
            },
            self.runtime,
        )
        self.assertEqual(
            (self.runtime / "conf/module/one/config.pb").read_text(), "one"
        )
        self.assertEqual(
            (self.runtime / "conf/module/two/config.pb").read_text(), "two"
        )
        self.assertEqual((self.runtime / "conf/runtime.json").read_text(), "one")
        self.assertEqual((self.runtime / "conf/core/runtime.env").read_text(), "two")

    def test_repository_mappings_merge_and_reject_conflicts(self):
        first = self.file("first", ",main,_main\ncamera+,core,wheelos_core+\n")
        second = self.file("second", ",main,_main\nlidar+,core,wheelos_core+\n")
        destination = "share/hardware/runfiles/_repo_mapping"
        materializer.materialize(
            {"files": [[first, destination], [second, destination]]}, self.runtime
        )
        self.assertEqual(
            (self.runtime / destination).read_text().splitlines(),
            [",main,_main", "camera+,core,wheelos_core+", "lidar+,core,wheelos_core+"],
        )
        shutil.rmtree(self.runtime)
        conflict = self.file("conflict", "camera+,core,other+\n")
        with self.assertRaisesRegex(ValueError, "conflicting repository mappings"):
            materializer.materialize(
                {"files": [[first, destination], [conflict, destination]]}, self.runtime
            )
        self.assertFalse(self.runtime.exists())

    def test_destination_symlink_escape_is_rejected(self):
        self.runtime.mkdir()
        (self.runtime / "conf").symlink_to(self.source, target_is_directory=True)
        with self.assertRaises(ValueError):
            materializer.materialize(
                {"files": [[self.file("one"), "conf/example/file"]]}, self.runtime
            )
        self.assertFalse((self.source / "example").exists())

    def test_python_interpreter_symlink_is_relative_and_declared(self):
        interpreter = self.file("python3", "interpreter")
        Path(interpreter).chmod(0o755)
        link = self.source / "venv_python"
        link.symlink_to("../../external/bin/python3")
        destination = "bin/tool.runfiles/main/.venv/bin/python3"
        target = "bin/tool.runfiles/main/external/bin/python3"
        manifest = {"files": [[str(link), destination], [interpreter, target]]}
        modes = self.directory / "modes.json"
        materializer.materialize(manifest, self.runtime, modes)
        moved = self.directory / "relocated runtime"
        self.runtime.rename(moved)
        shutil.rmtree(self.source)
        self.assertTrue((moved / destination).is_symlink())
        self.assertFalse((moved / destination).readlink().is_absolute())
        self.assertEqual((moved / destination).read_text(), "interpreter")
        archive = self.directory / "runtime.tar"
        materializer.archive_tree(moved, archive, modes)
        with tarfile.open(archive) as result:
            self.assertTrue(result.getmember(destination).issym())
            self.assertEqual(
                result.getmember(destination).linkname,
                str((moved / destination).readlink()),
            )
        with self.assertRaisesRegex(FileNotFoundError, "not declared"):
            materializer.materialize(
                {"files": [[str(moved / destination), destination]]}, self.runtime
            )
        self.assertFalse(self.runtime.exists())

    def test_conflicting_executable_modes_are_rejected(self):
        executable = self.file("executable", "same")
        plain = self.file("plain", "same")
        Path(executable).chmod(0o755)
        Path(plain).chmod(0o644)
        with self.assertRaisesRegex(ValueError, "conflicting runtime contents"):
            materializer.materialize(
                {"files": [[executable, "bin/tool"], [plain, "bin/tool"]]},
                self.runtime,
            )
        self.assertFalse(self.runtime.exists())

    def test_archive_preserves_modes_symlinks_and_standard_directories(self):
        executable = self.file("tool", "#!/bin/sh\nexit 0\n")
        Path(executable).chmod(0o755)
        resource = self.file("data")
        Path(resource).chmod(0o555)
        modes = self.directory / "modes.json"
        materializer.materialize(
            {"files": [[executable, "bin/tool"], [resource, "assets/example/data"]]},
            self.runtime,
            modes,
        )
        for path in self.runtime.rglob("*"):
            if path.is_file():
                path.chmod(0o555)
        (self.runtime / "bin/tool").unlink()
        (self.runtime / "bin/tool").symlink_to(executable)
        (self.runtime / "bin/link").symlink_to("tool")
        archive = self.directory / "runtime.tar"
        materializer.archive_tree(self.runtime, archive, modes)
        with tarfile.open(archive) as result:
            self.assertEqual(result.getmember("bin/tool").mode, 0o755)
            self.assertTrue(result.getmember("bin/tool").isfile())
            self.assertEqual(result.getmember("assets/example/data").mode, 0o644)
            self.assertTrue(result.getmember("bin/link").issym())
            self.assertEqual(result.getmember("bin/link").linkname, "tool")
            for name in ("bin", "conf", "dag", "launch", "lib/python"):
                self.assertTrue(result.getmember(name).isdir())

    def test_declared_python_imports_survive_relocation(self):
        module = self.file("declared_import_fixture.py", 'VALUE = "relocated"\n')
        materializer.materialize(
            {
                "files": [
                    [module, "lib/python/vendor+/src/declared_import_fixture.py"]
                ],
                "python_imports": ["vendor+/src"],
            },
            self.runtime,
        )
        moved = self.directory / "relocated runtime"
        self.runtime.rename(moved)
        shutil.rmtree(self.source)
        result = subprocess.run(
            [
                "bash",
                "-c",
                'source "$1/bin/setup.bash"; '
                "python3 -c 'from declared_import_fixture import VALUE; print(VALUE)'",
                "test",
                str(moved),
            ],
            cwd=self.directory,
            capture_output=True,
            text=True,
            check=True,
        )
        self.assertEqual(result.stdout.strip(), "relocated")

    def test_direct_command_preserves_runfiles_arguments_and_exit(self):
        executable = self.file(
            "tool",
            "#!/usr/bin/env python3\n"
            "import json, sys\nfrom pathlib import Path\n"
            "root = Path(__file__).resolve().parent\n"
            "print(json.dumps([(root / 'tool.runfiles/main/data').read_text(),"
            " sys.argv[1:]]))\n"
            "sys.exit(19)\n",
        )
        Path(executable).chmod(0o755)
        materializer.materialize(
            {
                "files": [
                    [executable, "bin/tool"],
                    [self.file("data", "runfile"), "bin/tool.runfiles/main/data"],
                ],
                "executables": ["bin/tool"],
            },
            self.runtime,
        )
        moved = self.directory / "relocated runtime"
        self.runtime.rename(moved)
        shutil.rmtree(self.source)
        result = subprocess.run(
            [str(moved / "bin/tool"), "space argument"],
            env={"PATH": os.environ["PATH"]},
            capture_output=True,
            text=True,
        )
        self.assertEqual(result.returncode, 19, result.stderr)
        self.assertEqual(json.loads(result.stdout), ["runfile", ["space argument"]])
        self.assertFalse((moved / "bin/tool.real").exists())


if __name__ == "__main__":
    unittest.main()
