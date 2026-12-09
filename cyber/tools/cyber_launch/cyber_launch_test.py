#!/usr/bin/env python3

import json
import os
import subprocess
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path
from unittest import mock

import cyber_launch


class LaunchProcessTest(unittest.TestCase):
    def test_module_binary_resolves_from_selected_runtime(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory) / "runtime"
            executable = root / "bin/localization/diagnose"
            executable.parent.mkdir(parents=True)
            executable.write_text("#!/bin/sh\nexit 0\n")
            executable.chmod(0o755)
            with mock.patch.dict(os.environ, {"WHEELOS_RUNTIME_ROOT": str(root)}):
                module = ET.fromstring(
                    "<module><type>binary</type>"
                    "<executable>bin/localization/diagnose</executable></module>"
                )
                options = cyber_launch._process_options(module)
                self.assertEqual(options["executable"], str(executable))
                process = cyber_launch.ProcessWrapper(
                    options["executable"],
                    0,
                    [],
                    "diagnose",
                    "binary",
                    "",
                    working_directory=directory,
                    explicit_executable=True,
                )
                self.assertEqual(process.start(), 0)
                self.assertEqual(process.wait(timeout=10), 0)
                module.find("executable").text = "bin/../outside"
                with self.assertRaisesRegex(ValueError, "parent traversal"):
                    cyber_launch._process_options(module)
                outside = Path(directory) / "outside"
                outside.write_text("#!/bin/sh\nexit 0\n")
                outside.chmod(0o755)
                (executable.parent / "escape").symlink_to(outside)
                module.find("executable").text = "bin/localization/escape"
                with self.assertRaisesRegex(ValueError, "escapes"):
                    cyber_launch._process_options(module)

    def test_runtime_mainboard_does_not_redirect_to_legacy_wrapper(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            mainboard = root / "bin/mainboard"
            legacy = root / "bin/commands/mainboard"
            legacy.parent.mkdir(parents=True)
            for path in (mainboard, legacy):
                path.write_text("#!/bin/sh\nexit 0\n")
                path.chmod(0o755)
            with mock.patch.object(cyber_launch, "runtime_root_env", str(root)):
                self.assertEqual(
                    cyber_launch.resolve_mainboard_binary(), str(mainboard)
                )
            module = ET.fromstring(
                f"<module><executable>{mainboard}</executable></module>"
            )
            self.assertEqual(
                cyber_launch._process_options(module)["executable"], str(mainboard)
            )

    def test_config_resolution_uses_runtime_and_explicit_paths(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            software = root / "software"
            (software / "conf").mkdir(parents=True)
            (software / "conf/example").write_text("runtime")
            external = root / "external"
            external.write_text("external")
            with mock.patch.dict(
                os.environ,
                {"WHEELOS_RUNTIME_ROOT": str(software)},
                clear=True,
            ):
                self.assertEqual(
                    cyber_launch.resolve_config_path("conf/example"),
                    (str(software / "conf/example"), "runtime"),
                )
                self.assertEqual(
                    cyber_launch.resolve_config_path("./conf/example")[0],
                    str(software / "conf/example"),
                )
                with self.assertRaisesRegex(ValueError, "parent traversal"):
                    cyber_launch.resolve_config_path("../external")
                self.assertEqual(
                    cyber_launch.resolve_config_path(str(external))[0], str(external)
                )
                with self.assertRaises(ValueError):
                    cyber_launch.resolve_config_path("./missing")
                (software / "conf/escape").symlink_to(external)
                with self.assertRaisesRegex(ValueError, "escaping"):
                    cyber_launch.resolve_config_path("conf/escape")

    def test_library_executable_receives_dags_and_literal_arguments(self):
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory) / "args.txt"
            executable = Path(directory) / "mainboard"
            executable.write_text('#!/bin/sh\nprintf \'%s\\n\' "$@" > "$OUTPUT"\n')
            executable.chmod(0o755)
            process = cyber_launch.ProcessWrapper(
                str(executable),
                0,
                ["dag/one.dag", "dag/two.dag"],
                "shared",
                "library",
                "scheduler",
                environment={"OUTPUT": str(output)},
                extra_args=["two words"],
            )
            self.assertEqual(process.start(), 0)
            self.assertEqual(process.wait(timeout=10), 0)
            self.assertEqual(
                output.read_text().splitlines(),
                [
                    "-d",
                    "dag/one.dag",
                    "-d",
                    "dag/two.dag",
                    "-p",
                    "shared",
                    "-s",
                    "scheduler",
                    "two words",
                ],
            )

    def test_launch_isolates_children_and_rejects_conflict_before_start(self):
        with tempfile.TemporaryDirectory() as directory:
            mainboard = Path(directory) / "bin/mainboard"
            mainboard.parent.mkdir()
            mainboard.write_text("#!/bin/sh\nexit 0\n")
            mainboard.chmod(0o755)
            root = ET.Element("cyber")
            for name in ("first", "second"):
                module = ET.SubElement(root, "module")
                for tag, value in (
                    ("name", name),
                    ("process_name", name),
                    ("type", "binary"),
                    ("executable", sys.executable),
                    ("working_directory", directory),
                    ("arg", "-c"),
                    (
                        "arg",
                        "import os,pathlib; "
                        "pathlib.Path(os.environ['OUTPUT']).write_text("
                        "os.getcwd()+'|'+os.environ['VALUE'])",
                    ),
                ):
                    ET.SubElement(module, tag).text = value
                env = ET.SubElement(module, "environment")
                ET.SubElement(env, "OUTPUT").text = str(Path(directory) / name)
                ET.SubElement(env, "VALUE").text = name
            launch = Path(directory) / "test.launch"
            env = dict(os.environ, WHEELOS_RUNTIME_ROOT=directory)

            def run():
                ET.ElementTree(root).write(launch)
                return subprocess.run(
                    [sys.executable, cyber_launch.__file__, "start", str(launch)],
                    env=env,
                    capture_output=True,
                    timeout=15,
                )

            result = run()
            self.assertEqual(result.returncode, 0, result.stderr.decode())
            for name in ("first", "second"):
                output = Path(directory) / name
                self.assertEqual(output.read_text(), directory + "|" + name)
                output.unlink()

            root.findall("module")[1].find("process_name").text = "first"
            result = run()
            self.assertNotEqual(result.returncode, 0)
            self.assertIn(b"Conflicting process settings", result.stderr)
            self.assertFalse((Path(directory) / "first").exists())
            self.assertFalse((Path(directory) / "second").exists())

            root.findall("module")[1].find("process_name").text = "second"
            child_env = root.findall("module")[1].find("environment")
            child_root = ET.SubElement(child_env, "WHEELOS_RUNTIME_ROOT")
            child_root.text = "/other-runtime"
            result = run()
            self.assertNotEqual(result.returncode, 0)
            self.assertIn(b"cannot change the runtime root", result.stderr)
            self.assertFalse((Path(directory) / "first").exists())
            self.assertFalse((Path(directory) / "second").exists())
            child_env.remove(child_root)
            root_env = ET.SubElement(root, "environment")
            ET.SubElement(root_env, "WHEELOS_RUNTIME_ROOT").text = "/other-runtime"
            result = run()
            self.assertNotEqual(result.returncode, 0)
            self.assertIn(b"cannot change the runtime root", result.stderr)
            self.assertFalse((Path(directory) / "first").exists())
            self.assertFalse((Path(directory) / "second").exists())
            root_env.find("WHEELOS_RUNTIME_ROOT").text = directory
            ET.SubElement(root_env, "WHEELOS_RUNTIME_ROOT").text = "/other-runtime"
            result = run()
            self.assertNotEqual(result.returncode, 0)
            self.assertIn(b"cannot change the runtime root", result.stderr)
            self.assertFalse((Path(directory) / "first").exists())

    def test_start_requires_runtime_root(self):
        env = dict(os.environ)
        env.pop("WHEELOS_RUNTIME_ROOT", None)
        result = subprocess.run(
            [sys.executable, cyber_launch.__file__, "start", "/missing.launch"],
            env=env,
            capture_output=True,
            timeout=15,
        )
        self.assertNotEqual(result.returncode, 0)
        self.assertIn(b"WHEELOS_RUNTIME_ROOT is required", result.stderr)

    def test_child_options_and_respawn_are_isolated(self):
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory) / "child.json"
            script = (
                "import json,os,sys; "
                "json.dump([os.getcwd(),os.environ['LAUNCH_TEST_VALUE'],"
                "sys.argv[1:]],open(sys.argv[1],'w'))"
            )
            process = cyber_launch.ProcessWrapper(
                sys.executable,
                0,
                [],
                "test",
                "binary",
                "",
                working_directory=directory,
                environment={"LAUNCH_TEST_VALUE": "child"},
                extra_args=["-c", script, str(output), "literal argument"],
                explicit_executable=True,
            )
            for _ in range(2):
                self.assertEqual(process.start(), 0)
                self.assertEqual(process.wait(timeout=10), 0)
                cwd, value, args = json.loads(output.read_text())
                self.assertEqual(cwd, directory)
                self.assertEqual(value, "child")
                self.assertEqual(args, [str(output), "literal argument"])
            self.assertNotEqual(os.environ.get("LAUNCH_TEST_VALUE"), "child")

    def test_shared_process_requires_matching_options(self):
        root = ET.fromstring("""
            <cyber>
              <module><process_name>same</process_name>
                <executable>/one</executable><arg>two words</arg>
                <environment><VALUE>one</VALUE></environment></module>
              <module><process_name>same</process_name>
                <executable>/one</executable><arg>two words</arg>
                <environment><VALUE>one</VALUE></environment></module>
            </cyber>
        """)
        self.assertEqual(
            cyber_launch._validate_process_options(root)["same"]["extra_args"],
            ["two words"],
        )
        root.findall("module")[1].find("environment/VALUE").text = "different"
        with self.assertRaisesRegex(ValueError, "Conflicting process settings"):
            cyber_launch._validate_process_options(root)

    def test_duplicate_environment_is_rejected(self):
        module = ET.fromstring(
            "<module><environment><X>one</X><X>two</X></environment></module>"
        )
        with self.assertRaisesRegex(ValueError, "Duplicate environment"):
            cyber_launch._process_options(module)

    def test_library_executable_requires_absolute_path(self):
        module = ET.fromstring(
            "<module><type>library</type><executable>mainboard</executable></module>"
        )
        with self.assertRaisesRegex(ValueError, "absolute path"):
            cyber_launch._process_options(module)

    def test_runtime_mainboard_is_used_directly(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            module = ET.fromstring(
                f"<module><executable>{root}/bin/mainboard</executable></module>"
            )
            self.assertEqual(
                cyber_launch._process_options(module)["executable"],
                str(root / "bin/mainboard"),
            )

    def test_explicit_runtime_must_match_mainboard(self):
        module = ET.fromstring(
            "<module><executable>/one/bin/mainboard</executable>"
            "<environment><WHEELOS_RUNTIME_ROOT>/two</WHEELOS_RUNTIME_ROOT>"
            "</environment></module>"
        )
        with self.assertRaisesRegex(ValueError, "does not match"):
            cyber_launch._process_options(module)
        module.find("environment/WHEELOS_RUNTIME_ROOT").text = "/one"
        self.assertEqual(
            cyber_launch._process_options(module)["environment"][
                "WHEELOS_RUNTIME_ROOT"
            ],
            "/one",
        )

    def test_cross_runtime_mainboard_and_module_root_are_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            parent, child = root / "parent", root / "child"
            module = ET.fromstring(
                f"<module><executable>{child}/bin/mainboard</executable></module>"
            )
            with mock.patch.dict(os.environ, {"WHEELOS_RUNTIME_ROOT": str(parent)}):
                with self.assertRaisesRegex(ValueError, "selected runtime root"):
                    cyber_launch._process_options(module)
                module.find("executable").text = str(parent / "bin/mainboard")
                env = ET.SubElement(module, "environment")
                ET.SubElement(env, "WHEELOS_RUNTIME_ROOT").text = str(child)
                with self.assertRaisesRegex(ValueError, "cannot change"):
                    cyber_launch._process_options(module)
                env.find("WHEELOS_RUNTIME_ROOT").text = str(parent)
                cyber_launch._process_options(module)


if __name__ == "__main__":
    unittest.main()
