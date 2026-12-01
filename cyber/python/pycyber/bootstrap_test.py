#!/usr/bin/env python3
"""Verify zero-config WHEELOS_RUNTIME_ROOT bootstrap and explicit override."""

import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path


class BootstrapTest(unittest.TestCase):
    def test_unset_runtime_root_bootstraps_automatically(self):
        env = os.environ.copy()
        for key in ("WHEELOS_RUNTIME_ROOT", "CYBER_PATH", "APOLLO_ROOT_DIR"):
            env.pop(key, None)
        result = subprocess.run(
            [
                sys.executable,
                "-c",
                "import os; "
                "from pycyber import cyber, cyber_time, cyber_timer, parameter, record; "
                "from pycyber.proto import record_pb2; "
                "assert hasattr(record_pb2, 'Header'); "
                "assert cyber.init('bootstrap_test'); "
                "assert os.environ.get('WHEELOS_RUNTIME_ROOT'); "
                "cyber.shutdown()",
            ],
            env=env,
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_bundled_wheel_conf_bootstraps_without_external_env(self):
        import pycyber

        with tempfile.TemporaryDirectory() as tmp:
            pkg = Path(tmp) / "pycyber"
            conf = pkg / "conf"
            conf.mkdir(parents=True)
            (conf / "cyber.pb.conf").write_text("# bundled conf\n")
            (pkg / "__init__.py").write_text(
                Path(pycyber.__file__).read_text(encoding="utf-8"),
                encoding="utf-8",
            )
            env = {
                key: value
                for key, value in os.environ.items()
                if key
                not in (
                    "WHEELOS_RUNTIME_ROOT",
                    "CYBER_PATH",
                    "APOLLO_ROOT_DIR",
                    "RUNFILES_DIR",
                    "RUNFILES_MANIFEST_FILE",
                )
            }
            env["PYTHONPATH"] = tmp
            output = subprocess.check_output(
                [
                    sys.executable,
                    "-c",
                    "import os, pycyber; print(os.environ['WHEELOS_RUNTIME_ROOT'])",
                ],
                env=env,
                text=True,
            ).strip()
            self.assertEqual(output, str(pkg.resolve()))

            legacy_ignored_env = dict(env, CYBER_PATH="/nonexistent/legacy_cyber")
            legacy_output = subprocess.check_output(
                [
                    sys.executable,
                    "-c",
                    "import os, pycyber; print(os.environ['WHEELOS_RUNTIME_ROOT'])",
                ],
                env=legacy_ignored_env,
                text=True,
            ).strip()
            self.assertEqual(legacy_output, str(pkg.resolve()))

            custom = Path(tmp) / "custom_runtime"
            custom.mkdir()
            override_env = dict(env, WHEELOS_RUNTIME_ROOT=str(custom))
            override_output = subprocess.check_output(
                [
                    sys.executable,
                    "-c",
                    "import os, pycyber; print(os.environ['WHEELOS_RUNTIME_ROOT'])",
                ],
                env=override_env,
                text=True,
            ).strip()
            self.assertEqual(override_output, str(custom))


if __name__ == "__main__":
    unittest.main()
