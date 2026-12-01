"""Filesystem and command contracts without starting Cyber or hardware."""

import hashlib
import json
import os
import shutil
import subprocess
import unittest
import uuid
from pathlib import Path

try:
    from runtime import materialize_runtime as materializer
    from runtime import runtime_entry as entry
except ImportError:
    import materialize_runtime as materializer
    import runtime_entry as entry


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
                "default_launch": "launch/example/example.launch",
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
        self.assertTrue((moved / "assets/models").is_dir())
        self.assertEqual(
            entry.command(moved, [])[1:],
            [
                str(moved / "bin/cyber_launch.py"),
                "start",
                "launch/example/example.launch",
            ],
        )

    def test_missing_traversal_conflicts_and_reserved_files(self):
        first = self.file("one", "one")
        second = self.file("two", "two")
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
            ({"files": [[first, "conf/runtime.json"]]}, ValueError),
            ({"default_dag": "a", "default_launch": "b"}, ValueError),
            ({"modules": ["example", "example"]}, ValueError),
            ({"required_configs": ["../outside"]}, ValueError),
            ({"python_imports": ["../outside"]}, ValueError),
            ({"required_assets": {"models/example/model": "invalid"}}, ValueError),
        ):
            with self.subTest(manifest=manifest), self.assertRaises(exception):
                materializer.materialize(manifest, self.runtime)
            self.assertFalse(self.runtime.exists())
        materializer.materialize(
            {"files": [[first, "share/example/file"], [first, "share/example/file"]]},
            self.runtime,
        )
        self.assertEqual((self.runtime / "share/example/file").read_text(), "one")

    def test_component_repository_mappings_merge_and_reject_conflicts(self):
        first = self.file(
            "first.repo_mapping",
            ",apollo_product_tests,_main\ncamera+,core,wheelos_core+\n"
            "shared+,msgs,wheelos_msgs+\n",
        )
        second = self.file(
            "second.repo_mapping",
            ",apollo_product_tests,_main\nlidar+,core,wheelos_core+\n"
            "shared+,msgs,wheelos_msgs+\n",
        )
        destination = "share/hardware/runfiles/_repo_mapping"
        materializer.materialize(
            {"files": [[first, destination], [second, destination]]},
            self.runtime,
        )
        self.assertEqual(
            (self.runtime / destination).read_text().splitlines(),
            [
                ",apollo_product_tests,_main",
                "camera+,core,wheelos_core+",
                "lidar+,core,wheelos_core+",
                "shared+,msgs,wheelos_msgs+",
            ],
        )
        shutil.rmtree(self.runtime)
        conflicting = self.file(
            "conflicting.repo_mapping",
            "camera+,core,other_core+\n",
        )
        with self.assertRaisesRegex(ValueError, "conflicting repository mappings"):
            materializer.materialize(
                {"files": [[first, destination], [conflicting, destination]]},
                self.runtime,
            )
        self.assertFalse(self.runtime.exists())

    def test_package_partitions_preserve_executable_and_data_modes(self):
        executable = self.file("tool", "#!/bin/sh\nexit 0\n")
        Path(executable).chmod(0o755)
        resource = self.file("data", "data")
        Path(resource).chmod(0o555)
        modes = self.directory / "modes.json"
        materializer.materialize(
            {
                "files": [
                    [executable, "bin/modules/example/tool"],
                    [resource, "assets/example/data"],
                ]
            },
            self.runtime,
            modes,
        )
        for path in self.runtime.rglob("*"):
            if path.is_file():
                path.chmod(0o555)  # Bazel normalizes TreeArtifact children.
        binaries = self.directory / "package-executables"
        data = self.directory / "package-data"
        materializer.package_trees(self.runtime, binaries, data, modes)
        self.assertTrue((binaries / "bin/run").is_file())
        self.assertEqual((binaries / "bin/run").stat().st_mode & 0o777, 0o755)
        self.assertEqual((data / "assets/example/data").stat().st_mode & 0o777, 0o644)
        self.assertFalse((data / "bin/run").exists())
        self.assertFalse((binaries / "assets/example/data").exists())
        self.assertTrue((data / "assets/models").is_dir())

    def test_destination_symlink_escape_is_rejected(self):
        self.runtime.mkdir()
        (self.runtime / "conf").symlink_to(self.source, target_is_directory=True)
        with self.assertRaises(ValueError):
            materializer.materialize(
                {"files": [[self.file("one"), "conf/example/file"]]}, self.runtime
            )
        self.assertFalse((self.source / "example").exists())

    def test_runfiles_relative_symlink_resolves_only_declared_target(self):
        interpreter = self.file("python3", "interpreter")
        Path(interpreter).chmod(0o755)
        link = self.source / "venv_python"
        link.symlink_to("../../external/bin/python3")
        destination = "share/example/runfiles/main/venv/bin/python3"
        declared_target = "share/example/runfiles/main/external/bin/python3"
        materializer.materialize(
            {
                "files": [
                    [str(link), destination],
                    [interpreter, declared_target],
                ]
            },
            self.runtime,
        )
        self.assertEqual((self.runtime / destination).read_text(), "interpreter")
        self.assertFalse((self.runtime / destination).is_symlink())
        shutil.rmtree(self.runtime)
        with self.assertRaisesRegex(FileNotFoundError, "not declared"):
            materializer.materialize(
                {"files": [[str(link), destination]]}, self.runtime
            )
        self.assertFalse(self.runtime.exists())

    def test_module_executable_wrapper_preserves_declared_runfiles(self):
        executable = self.file(
            "diagnose.py",
            "#!/usr/bin/env python3\n"
            "import json, os, sys\n"
            "from pathlib import Path\n"
            "data = Path(os.environ['RUNFILES_DIR']) / '_main/data.txt'\n"
            "print(json.dumps([data.read_text(), os.environ['CYBER_PATH'], "
            "os.environ['WHEELOS_ASSET_ROOT'], sys.argv[1:]]))\n"
            "sys.exit(19)\n",
        )
        Path(executable).chmod(0o755)
        destination = "bin/modules/example/diagnose"
        materializer.materialize(
            {
                "files": [
                    [executable, destination],
                    [
                        self.file("data.txt", "declared runfile"),
                        destination + ".runfiles/_main/data.txt",
                    ],
                ],
                "executables": [destination],
            },
            self.runtime,
        )
        moved = self.directory / "relocated runtime"
        self.runtime.rename(moved)
        result = subprocess.run(
            [str(moved / destination), "space argument"],
            env={"PATH": os.environ["PATH"], "LD_LIBRARY_PATH": "/caller/cache"},
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(result.returncode, 19, result.stderr)
        self.assertEqual(
            json.loads(result.stdout),
            [
                "declared runfile",
                str(moved),
                str(moved / "assets"),
                ["space argument"],
            ],
        )
        setup_result = subprocess.run(
            [
                "bash",
                "-c",
                'source "$1/bin/setup.bash"; diagnose "from path"',
                "test",
                str(moved),
            ],
            env={"PATH": os.environ["PATH"]},
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(setup_result.returncode, 19, setup_result.stderr)
        self.assertEqual(json.loads(setup_result.stdout)[-1], ["from path"])

    def tools(self, requirements=None):
        fake = self.file(
            "fake.py",
            "#!/usr/bin/env python3\n"
            "import json, os, sys\n"
            "print(json.dumps([sys.argv[1:], os.getcwd(), "
            "os.environ['APOLLO_ROOT_DIR'], os.environ['CYBER_PATH'], "
            "os.environ['LD_LIBRARY_PATH'], os.environ['WHEELOS_ASSET_ROOT'], "
            "os.getenv('WHEELOS_CONFIG_ROOT'), os.getenv('GLOG_logtostderr')]))\n"
            "sys.exit(17)\n",
        )
        manifest = {
            "files": [
                [fake, "bin/" + name]
                for name in (
                    "mainboard",
                    "cyber_launch.py",
                    "cyber_recorder",
                    "cyber_monitor",
                    "cyber_node.py",
                    "cyber_channel.py",
                    "cyber_service.py",
                )
            ],
            **(requirements or {}),
        }
        materializer.materialize(manifest, self.runtime)
        return {
            "PATH": os.environ["PATH"],
            "LD_LIBRARY_PATH": "/caller/cache",
            "WHEELOS_RUNTIME_LIBRARY_PATH": "/reviewed/sdk",
        }

    def test_relocated_commands_preserve_arguments_cwd_and_exit(self):
        env = self.tools()
        moved = self.directory / "runtime with spaces"
        self.runtime.rename(moved)
        for name in materializer.COMMANDS:
            with self.subTest(command=name):
                result = subprocess.run(
                    [str(moved / "bin/commands" / name), "argument with spaces", "$x"],
                    cwd=self.directory,
                    env=env,
                    capture_output=True,
                    text=True,
                    check=False,
                )
                self.assertEqual(result.returncode, 17, result.stderr)
                payload = json.loads(result.stdout)
                self.assertEqual(payload[0], ["argument with spaces", "$x"])
                self.assertEqual(
                    payload[1],
                    str(self.directory),
                )
                self.assertEqual(
                    payload[2:],
                    [
                        str(moved),
                        str(moved),
                        str(moved / "lib") + ":/reviewed/sdk",
                        str(moved / "assets"),
                        None,
                        "1",
                    ],
                )
        result = subprocess.run(
            [
                "bash",
                "-c",
                'source "$1/bin/setup.bash"; mainboard "space argument"',
                "test",
                str(moved),
            ],
            env=env,
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(result.returncode, 17, result.stderr)
        self.assertEqual(json.loads(result.stdout)[0], ["space argument"])

    def test_setup_and_wrapper_use_same_tool_precedence(self):
        inherited = self.tools()
        for module in ("a", "z"):
            directory = self.runtime / "bin/modules" / module
            directory.mkdir(parents=True)
            for name in ("mainboard", "probe"):
                executable = directory / name
                executable.write_text("#!/bin/sh\n")
                executable.chmod(0o755)
        expected = [
            str(self.runtime / "bin/commands/mainboard"),
            str(self.runtime / "bin/modules/a/probe"),
        ]
        env = entry.environment(self.runtime, inherited)
        self.assertEqual(
            [shutil.which(name, path=env["PATH"]) for name in ("mainboard", "probe")],
            expected,
        )
        result = subprocess.run(
            [
                "bash",
                "-c",
                'source "$1/bin/setup.bash"; command -v mainboard; command -v probe',
                "test",
                str(self.runtime),
            ],
            env=inherited,
            capture_output=True,
            text=True,
            check=True,
        )
        self.assertEqual(result.stdout.splitlines(), expected)

    def test_environment_config_for_setup_and_direct_commands(self):
        fake = self.file(
            "env_probe",
            "#!/usr/bin/env python3\n"
            "import json, os\n"
            "keys = ('CYBER_DOMAIN_ID', 'CYBER_IP', 'TERM', 'TERMINFO', "
            "'sysmo_start', 'GLOG_log_dir', 'GLOG_logtostderr', "
            "'GLOG_minloglevel')\n"
            "print(json.dumps({key: os.getenv(key) for key in keys}))\n",
        )
        Path(fake).chmod(0o755)
        materializer.materialize({"files": [[fake, "bin/cyber_monitor"]]}, self.runtime)
        override = self.directory / "config with spaces.ini"
        override.write_text(
            "[defaults]\nCYBER_DOMAIN_ID = 91\nCYBER_IP = 10.1.2.3\n"
            "GLOG_log_dir = /tmp/log with spaces\nGLOG_minloglevel = 2\n"
        )
        env = {
            "PATH": os.environ["PATH"],
            "WHEELOS_RUNTIME_ENV_FILE": str(override),
            "CYBER_DOMAIN_ID": "42",
            "TERM": "",
        }
        expected = {
            "CYBER_DOMAIN_ID": "42",
            "CYBER_IP": "10.1.2.3",
            "TERM": "xterm-256color",
            "TERMINFO": entry._configured_environment(
                self.runtime, {"TERM": "xterm-256color"}
            ).get("TERMINFO"),
            "sysmo_start": "0",
            "GLOG_log_dir": "/tmp/log with spaces",
            "GLOG_logtostderr": None,
            "GLOG_minloglevel": "2",
        }
        commands = (
            [str(self.runtime / "bin/commands/cyber_monitor")],
            [
                "bash",
                "-c",
                'source "$1/bin/setup.bash" || exit; cyber_monitor',
                "test",
                str(self.runtime),
            ],
        )
        for command in commands:
            with self.subTest(command=command):
                result = subprocess.run(
                    command, env=env, capture_output=True, text=True, check=True
                )
                self.assertEqual(json.loads(result.stdout), expected)
        env["TERM"] = "screen-256color"
        result = subprocess.run(
            commands[0], env=env, capture_output=True, text=True, check=True
        )
        self.assertEqual(json.loads(result.stdout)["TERM"], "screen-256color")

    def test_environment_reload_switch_and_clear(self):
        materializer.materialize({}, self.runtime)
        other = self.directory / "other"
        materializer.materialize({}, other)
        (other / "conf/core/runtime.env").write_text(
            "[defaults]\nCYBER_DOMAIN_ID = 81\nsysmo_start = 1\n"
            "TERM = xterm-256color\nGLOG_minloglevel = 2\n"
        )
        env = {"PATH": os.environ["PATH"], "TERM": "screen"}
        command = (
            'source "$1/bin/setup.bash" || exit; '
            'source "$2/bin/setup.bash" || exit; '
            "python3 -c 'import json,os; print(json.dumps("
            '[os.getenv("CYBER_DOMAIN_ID"),os.getenv("sysmo_start"),'
            'os.getenv("TERM"),os.getenv("GLOG_minloglevel")]))\''
        )
        result = subprocess.run(
            ["bash", "-c", command, "test", str(self.runtime), str(other)],
            env=env,
            capture_output=True,
            text=True,
            check=True,
        )
        self.assertEqual(json.loads(result.stdout), ["81", "1", "screen", "2"])
        parent = entry.environment(self.runtime, env)
        child = entry.environment(other, parent)
        self.assertEqual(child["CYBER_DOMAIN_ID"], "80")
        self.assertEqual(child["sysmo_start"], "1")
        self.assertEqual(child["GLOG_minloglevel"], "2")
        changed = dict(parent, sysmo_start="7")
        self.assertEqual(entry.environment(other, changed)["sysmo_start"], "7")

        script = (
            'source "$1/bin/setup.bash" || exit; '
            'source "$2"; _wheelos_clear_runtime_env; '
            "python3 -c 'import json,os; print(json.dumps("
            '[os.getenv("CYBER_DOMAIN_ID"),os.getenv("sysmo_start"),'
            'os.getenv("TERM"),os.getenv("WHEELOS_RUNTIME_ENV_DEFAULTS")]))\''
        )
        container_script = (
            Path(__file__).resolve().parents[1] / "scripts/env/container_bashrc.sh"
        )
        result = subprocess.run(
            ["bash", "-c", script, "test", str(self.runtime), str(container_script)],
            env=env,
            capture_output=True,
            text=True,
            check=True,
        )
        self.assertEqual(json.loads(result.stdout), [None, None, "screen", None])

    def test_completion_is_opt_in_for_interactive_setup(self):
        materializer.materialize({}, self.runtime)
        override = self.directory / "completion.ini"
        override.write_text("[defaults]\nWHEELOS_CYBER_COMPLETION = 1\n")
        result = subprocess.run(
            [
                "bash",
                "--noprofile",
                "--norc",
                "-ic",
                'source "$1/bin/setup.bash" && complete -p cyber_launch',
                "test",
                str(self.runtime),
            ],
            env={
                "PATH": os.environ["PATH"],
                "WHEELOS_RUNTIME_ENV_FILE": str(override),
            },
            capture_output=True,
            text=True,
            check=True,
        )
        self.assertIn("_cyber_launch_complete", result.stdout)

    def test_invalid_environment_config_fails_before_setup_or_execution(self):
        env = self.tools()
        override = self.directory / "invalid.ini"
        env["WHEELOS_RUNTIME_ENV_FILE"] = str(override)
        commands = (
            [str(self.runtime / "bin/commands/mainboard")],
            [
                "bash",
                "-c",
                'source "$1/bin/setup.bash" || exit 23; exit 0',
                "test",
                str(self.runtime),
            ],
        )
        for contents in (None, "[defaults]\nUNKNOWN = 1\n", "[defaults]\nTERM =\n"):
            if contents is not None:
                override.write_text(contents)
            for command in commands:
                with self.subTest(contents=contents, command=command):
                    result = subprocess.run(
                        command, env=env, capture_output=True, text=True
                    )
                    self.assertNotEqual(result.returncode, 0)
                    self.assertIn("runtime environment:", result.stderr)

    def test_declared_python_imports_survive_relocation(self):
        module = self.file("declared_import_fixture.py", 'VALUE = "relocated"\n')
        tool = self.file(
            "cyber_node.py",
            "from declared_import_fixture import VALUE\nprint(VALUE)\n",
        )
        materializer.materialize(
            {
                "files": [
                    [module, "python/vendor+/src/declared_import_fixture.py"],
                    [tool, "bin/cyber_node.py"],
                ],
                "python_imports": ["vendor+/src"],
            },
            self.runtime,
        )
        moved = self.directory / "relocated runtime"
        self.runtime.rename(moved)
        shutil.rmtree(self.source)
        commands = [
            [str(moved / "bin/commands/cyber_node")],
            [
                "bash",
                "-c",
                'source "$1/bin/setup.bash"; '
                "python3 -c 'from declared_import_fixture import VALUE; print(VALUE)'",
                "test",
                str(moved),
            ],
        ]
        for command in commands:
            with self.subTest(command=command):
                result = subprocess.run(
                    command,
                    cwd=self.directory,
                    capture_output=True,
                    text=True,
                    check=True,
                )
                self.assertEqual(result.stdout.strip(), "relocated")

    def test_required_assets_and_explicit_configuration_block_start_only(self):
        model = self.file("model", "weights")
        digest = hashlib.sha256(b"weights").hexdigest()
        env = self.tools(
            {
                "required_assets": {"models/example/model": digest},
                "required_configs": ["conf/example/reviewed.pb.txt"],
            }
        )
        with self.assertRaisesRegex(ValueError, "WHEELOS_CONFIG_ROOT"):
            entry.validate_required(self.runtime, entry.environment(self.runtime, env))
        config = self.directory / "overlay"
        (config / "conf/example").mkdir(parents=True)
        (config / "conf/example/reviewed.pb.txt").write_text("reviewed")
        env["WHEELOS_CONFIG_ROOT"] = str(config)
        model_path = self.runtime / "assets/models/example/model"
        model_path.parent.mkdir(parents=True)
        shutil.copyfile(model, model_path)
        entry.validate_required(self.runtime, entry.environment(self.runtime, env))
        empty = self.directory / "empty-overlay"
        empty.mkdir()
        env["WHEELOS_CONFIG_ROOT"] = str(empty) + ":" + str(config)
        entry.validate_required(self.runtime, entry.environment(self.runtime, env))
        env["WHEELOS_CONFIG_ROOT"] = str(empty)
        with self.assertRaisesRegex(ValueError, "required runtime input is missing"):
            entry.validate_required(self.runtime, entry.environment(self.runtime, env))
        default = self.runtime / "conf/example/reviewed.pb.txt"
        default.parent.mkdir(parents=True, exist_ok=True)
        default.write_text("default")
        env["WHEELOS_CONFIG_ROOT"] = str(empty) + ":" + str(self.runtime)
        with self.assertRaisesRegex(ValueError, "required config must be external"):
            entry.validate_required(self.runtime, entry.environment(self.runtime, env))
        env["WHEELOS_CONFIG_ROOT"] = str(config)
        model_path.write_text("wrong")
        for name in ("mainboard", "cyber_launch", "cyber_recorder", "cyber_monitor"):
            result = subprocess.run(
                [str(self.runtime / "bin/commands" / name), "-h"],
                env=env,
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertEqual(
                result.returncode,
                1 if name == "mainboard" else 17,
                result.stderr,
            )
        model_path.unlink()
        model_path.symlink_to(model)
        with self.assertRaisesRegex(ValueError, "escapes root"):
            entry.validate_required(self.runtime, entry.environment(self.runtime, env))

    def test_launch_validates_each_mainboard_with_child_environment(self):
        mainboard = self.file("mainboard", "#!/bin/sh\nexit 0\n")
        Path(mainboard).chmod(0o755)
        launcher = (
            Path(__file__).resolve().parents[1]
            / "cyber/tools/cyber_launch/cyber_launch.py"
        )
        materializer.materialize(
            {
                "files": [
                    [mainboard, "bin/mainboard"],
                    [str(launcher), "bin/cyber_launch.py"],
                ],
                "required_configs": ["conf/example/reviewed.pb.txt"],
            },
            self.runtime,
        )
        good = self.directory / "good"
        bad = self.directory / "bad"
        (good / "conf/example").mkdir(parents=True)
        (good / "conf/example/reviewed.pb.txt").write_text("reviewed")
        bad.mkdir()
        launch = self.directory / "test.launch"
        env = {"PATH": os.environ["PATH"], "WHEELOS_CONFIG_ROOT": str(bad)}
        for overlay, expected in ((good, 0), (bad, 1)):
            launch.write_text(
                "<cyber><module><name>test</name>"
                "<process_name>test</process_name><type>library</type>"
                "<dag_conf>dag/test.dag</dag_conf><environment>"
                f"<WHEELOS_CONFIG_ROOT>{overlay}</WHEELOS_CONFIG_ROOT>"
                "</environment></module></cyber>"
            )
            result = subprocess.run(
                [str(self.runtime / "bin/commands/cyber_launch"), "start", str(launch)],
                env=env,
                capture_output=True,
                text=True,
                timeout=15,
            )
            self.assertEqual(result.returncode, expected, result.stderr)

    def test_launch_explicit_value_wins_in_another_runtime(self):
        output = self.directory / "child-environment.json"
        executable = self.file(
            "child-mainboard",
            "#!/usr/bin/env python3\n"
            "import json, os\n"
            "from pathlib import Path\n"
            "Path(os.environ['OUTPUT']).write_text(json.dumps("
            "[os.environ['sysmo_start'], os.environ['CYBER_DOMAIN_ID']]))\n",
        )
        Path(executable).chmod(0o755)
        child = self.directory / "child"
        materializer.materialize({"files": [[executable, "bin/mainboard"]]}, child)
        (child / "conf/core/runtime.env").write_text(
            "[defaults]\nCYBER_DOMAIN_ID = 81\nsysmo_start = 1\nTERM = xterm-256color\n"
        )
        launcher = (
            Path(__file__).resolve().parents[1]
            / "cyber/tools/cyber_launch/cyber_launch.py"
        )
        materializer.materialize(
            {"files": [[str(launcher), "bin/cyber_launch.py"]]}, self.runtime
        )
        launch = self.directory / "test.launch"
        launch.write_text(
            "<cyber><module><name>test</name>"
            "<process_name>test</process_name><type>library</type>"
            f"<executable>{child}/bin/commands/mainboard</executable>"
            "<dag_conf>dag/test.dag</dag_conf><environment>"
            f"<OUTPUT>{output}</OUTPUT><sysmo_start>0</sysmo_start>"
            "</environment></module></cyber>"
        )
        result = subprocess.run(
            [str(self.runtime / "bin/commands/cyber_launch"), "start", str(launch)],
            env={"PATH": os.environ["PATH"]},
            capture_output=True,
            text=True,
            timeout=15,
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(json.loads(output.read_text()), ["0", "80"])

    def test_entry_selection_and_overlay_keys(self):
        self.runtime.mkdir()
        self.assertEqual(
            entry.command(self.runtime, ["--dag", "override.dag", "--", "-p", "x"]),
            [
                str(self.runtime / "bin/mainboard"),
                "-d",
                "override.dag",
                "-p",
                "x",
            ],
        )
        for arguments in (
            [],
            ["--dag", "a", "--launch", "b"],
            ["--launch", "a", "--", "-p", "x"],
        ):
            with self.subTest(arguments=arguments), self.assertRaises(SystemExit):
                entry.command(self.runtime, arguments)


if __name__ == "__main__":
    unittest.main()
