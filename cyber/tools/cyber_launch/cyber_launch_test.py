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
    def test_explicit_launch_environment_clears_managed_default_ownership(self):
        state = {"root": "/parent", "values": {"sysmo_start": "0", "TERM": "xterm"}}
        env = {
            "WHEELOS_RUNTIME_ENV_DEFAULTS": json.dumps(state),
            "sysmo_start": "0",
            "TERM": "xterm",
        }
        cyber_launch._apply_explicit_environment(env, {"sysmo_start": "0"})
        self.assertEqual(env["sysmo_start"], "0")
        self.assertEqual(
            json.loads(env["WHEELOS_RUNTIME_ENV_DEFAULTS"])["values"], {"TERM": "xterm"}
        )

    def test_config_resolution_order_and_explicit_paths(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            software, first, second = (root / name for name in ("software", "a", "b"))
            for path in (software, first, second):
                (path / "conf").mkdir(parents=True)
                (path / "conf/example").write_text(str(path))
            external = root / "external"
            external.write_text("external")
            with mock.patch.dict(
                os.environ,
                {
                    "APOLLO_ROOT_DIR": str(software),
                    "WHEELOS_CONFIG_ROOT": str(first) + ":" + str(second),
                },
                clear=True,
            ):
                cyber_launch._config_roots = None
                self.addCleanup(setattr, cyber_launch, "_config_roots", None)
                self.assertEqual(
                    cyber_launch.resolve_config_path("conf/example")[0],
                    str(first / "conf/example"),
                )
                (first / "conf/example").unlink()
                self.assertEqual(
                    cyber_launch.resolve_config_path("conf/example")[0],
                    str(second / "conf/example"),
                )
                (second / "conf/example").unlink()
                self.assertEqual(
                    cyber_launch.resolve_config_path("conf/example")[0],
                    str(software / "conf/example"),
                )
                self.assertEqual(
                    cyber_launch.resolve_config_path(str(external))[0], str(external)
                )
                with self.assertRaises(ValueError):
                    cyber_launch.resolve_config_path("./missing")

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
            env = dict(
                os.environ, APOLLO_ROOT_DIR=directory, WHEELOS_RUNTIME_ROOT=directory
            )
            env.pop("CYBER_PATH", None)
            env.pop("WHEELOS_CONFIG_ROOT", None)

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
        root = ET.fromstring(
            """
            <cyber>
              <module><process_name>same</process_name>
                <executable>/one</executable><arg>two words</arg>
                <environment><VALUE>one</VALUE></environment></module>
              <module><process_name>same</process_name>
                <executable>/one</executable><arg>two words</arg>
                <environment><VALUE>one</VALUE></environment></module>
            </cyber>
        """
        )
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

    def test_runtime_mainboard_uses_wrapper(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            wrapper = root / "bin/commands/mainboard"
            wrapper.parent.mkdir(parents=True)
            wrapper.touch()
            module = ET.fromstring(
                f"<module><executable>{root}/bin/mainboard</executable></module>"
            )
            self.assertEqual(
                cyber_launch._process_options(module)["executable"], str(wrapper)
            )
            wrapper.unlink()
            with self.assertRaisesRegex(ValueError, "wrapper is missing"):
                cyber_launch._process_options(module)

    def test_explicit_runtime_must_match_mainboard_wrapper(self):
        module = ET.fromstring(
            "<module><executable>/one/bin/commands/mainboard</executable>"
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

    def test_cross_runtime_wrapper_does_not_inherit_other_runtime_paths(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            parent, child = root / "parent", root / "child"
            for runtime in (parent, child):
                executable = runtime / "bin/commands/mainboard"
                executable.parent.mkdir(parents=True)
                executable.write_text(
                    "#!/usr/bin/env python3\n"
                    "import json, os\n"
                    "with open(os.environ['OUTPUT'], 'w') as stream:\n"
                    " json.dump({key: os.environ.get(key) for key in "
                    "('WHEELOS_CONFIG_ROOT', 'WHEELOS_ASSET_ROOT', "
                    "'WHEELOS_RUNTIME_LIBRARY_PATH', 'CYBER_DOMAIN_ID')}, stream)\n"
                )
                executable.chmod(0o755)
            alias = root / "mainboard"
            alias.symlink_to(child / "bin/commands/mainboard")
            output = root / "environment.json"
            inherited = {
                "WHEELOS_RUNTIME_ROOT": str(parent),
                "WHEELOS_CONFIG_ROOT": "/parent/config",
                "WHEELOS_ASSET_ROOT": "/parent/assets",
                "WHEELOS_RUNTIME_LIBRARY_PATH": "/parent/lib",
                "CYBER_DOMAIN_ID": "231",
            }
            with mock.patch.dict(os.environ, inherited):

                def run(executable, overrides):
                    process = cyber_launch.ProcessWrapper(
                        str(executable),
                        0,
                        [],
                        "test",
                        "binary",
                        "",
                        environment={"OUTPUT": str(output), **overrides},
                        explicit_executable=True,
                    )
                    self.assertEqual(process.start(), 0)
                    self.assertEqual(process.wait(timeout=10), 0)
                    return json.loads(output.read_text())

                self.assertEqual(
                    run(alias, {}),
                    {
                        "WHEELOS_CONFIG_ROOT": None,
                        "WHEELOS_ASSET_ROOT": None,
                        "WHEELOS_RUNTIME_LIBRARY_PATH": None,
                        "CYBER_DOMAIN_ID": "231",
                    },
                )
                overrides = {
                    "WHEELOS_CONFIG_ROOT": "/child/config",
                    "WHEELOS_ASSET_ROOT": "/child/assets",
                    "WHEELOS_RUNTIME_LIBRARY_PATH": "/child/lib",
                }
                self.assertEqual(
                    run(alias, overrides), {**overrides, "CYBER_DOMAIN_ID": "231"}
                )
                self.assertEqual(
                    run(parent / "bin/commands/mainboard", {})["WHEELOS_CONFIG_ROOT"],
                    "/parent/config",
                )


if __name__ == "__main__":
    unittest.main()
