#!/usr/bin/env python3
"""Regression tests for the Core development-container launcher."""

import os
import platform
import subprocess
import tempfile
import unittest
from pathlib import Path

LAUNCHER = Path(__file__).resolve().with_name("enter_container.sh")

FAKE_DOCKER = r"""#!/usr/bin/env bash
set -eu
printf '%s\n' "$*" >> "$DOCKER_LOG"
if [[ "$1" == "compose" ]]; then
  case " $* " in
    *" ps "*) printf '%s' "${CONTAINER_ID:-}" ;;
  esac
elif [[ "$1" == "image" && "$2" == "inspect" ]]; then
  exit "${IMAGE_MISSING:-0}"
elif [[ "$1" == "inspect" ]]; then
  case "$3" in
    *Config.Image*) printf '%s\n' "${EXISTING_IMAGE:-$CORE_IMAGE}" ;;
    *core.cache*) printf '%s\n' "${EXISTING_CACHE:-$CORE_CACHE_DIR}" ;;
    *core.output*) printf '%s\n' "${EXISTING_OUTPUT:-$CORE_OUTPUT_DIR}" ;;
    *core.gid*) printf '%s\n' "${EXISTING_GID:-$HOST_GID}" ;;
    *State.Running*) printf '%s\n' "${RUNNING:-true}" ;;
    *) printf '%s\n' "${STATE:-running healthy}" ;;
  esac
elif [[ "$1" == "info" ]]; then
  printf '%s\n' '{"nvidia":{}}'
fi
"""


class LauncherTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.bin = self.root / "bin"
        self.bin.mkdir()
        docker = self.bin / "docker"
        docker.write_text(FAKE_DOCKER)
        docker.chmod(0o755)
        nvidia = self.bin / "nvidia-smi"
        nvidia.write_text('#!/usr/bin/env bash\nexit "${FAKE_NO_GPU:-0}"\n')
        nvidia.chmod(0o755)
        self.log = self.root / "docker.log"

    def run_launcher(self, **overrides):
        env = os.environ.copy()
        env.update(
            PATH=f"{self.bin}:{env['PATH']}",
            HOME=str(self.root),
            XDG_CACHE_HOME=str(self.root / "cache"),
            DOCKER_LOG=str(self.log),
            CORE_USE_GPU="false",
            CORE_IMAGE="wheelos-core-candidate:dev-x86_64-22.04-cpu",
        )
        env.pop("CORE_CACHE_DIR", None)
        env.pop("CORE_MODE", None)
        env.pop("CORE_IMAGE_REPO", None)
        env.update(overrides)
        result = subprocess.run(
            ["bash", str(LAUNCHER), "-c", "echo ok"],
            env=env,
            text=True,
            capture_output=True,
            check=False,
        )
        return result, self.log.read_text() if self.log.exists() else ""

    def test_missing_image_prints_pull_without_starting_or_building(self):
        result, calls = self.run_launcher(IMAGE_MISSING="1")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("docker pull wheelos-core-candidate:", result.stdout)
        self.assertNotIn(" up ", calls)
        self.assertNotIn("build", calls)

    def test_existing_image_creates_container_without_pull(self):
        result, calls = self.run_launcher()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("docker pull wheelos-core-candidate:", result.stdout)
        self.assertIn("--no-recreate --no-build --pull never", calls)
        self.assertIn("--user", calls)

    def test_existing_container_is_not_recreated(self):
        result, calls = self.run_launcher(CONTAINER_ID="existing")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertNotIn(" up ", calls)
        self.assertNotIn("image inspect", calls)
        self.assertNotIn("docker pull", result.stdout)

    def test_stopped_container_is_started_without_recreation(self):
        result, calls = self.run_launcher(CONTAINER_ID="existing", RUNNING="false")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("start existing", calls)
        self.assertNotIn(" up ", calls)

    def test_existing_container_with_other_image_is_not_replaced(self):
        result, calls = self.run_launcher(
            CONTAINER_ID="existing", EXISTING_IMAGE="other:tag"
        )
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("remove it explicitly", result.stderr)
        self.assertNotIn(" exec ", calls)

    def test_existing_container_with_other_cache_is_not_replaced(self):
        result, calls = self.run_launcher(
            CONTAINER_ID="existing", EXISTING_CACHE="/other/cache"
        )
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("different cache root", result.stderr)
        self.assertNotIn(" exec ", calls)

    def test_existing_container_with_other_output_is_not_replaced(self):
        result, calls = self.run_launcher(
            CONTAINER_ID="existing", EXISTING_OUTPUT="/other/output"
        )
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("different output root", result.stderr)
        self.assertNotIn(" exec ", calls)

    def test_existing_container_with_other_gid_is_not_replaced(self):
        result, calls = self.run_launcher(CONTAINER_ID="existing", EXISTING_GID="0")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("different group ID", result.stderr)
        self.assertNotIn(" exec ", calls)

    def test_gpu_selects_gpu_override(self):
        result, calls = self.run_launcher(CORE_USE_GPU="true")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("docker-compose.gpu.yml", calls)
        self.assertIn("info --format", calls)

    def test_test_mode_selects_separate_test_image_and_project(self):
        result, calls = self.run_launcher(
            CORE_MODE="test", CORE_IMAGE="", CORE_IMAGE_REPO="candidate"
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        expected_arch = (
            "aarch64" if platform.machine() in ("aarch64", "arm64") else platform.machine()
        )
        self.assertIn(
            f"docker pull candidate:test-{expected_arch}-22.04-cpu", result.stdout
        )
        self.assertIn("-test-cpu", calls)

    def test_architecture_selection_supports_x86_64_aarch64_and_rejects_others(self):
        fake_uname = self.bin / "uname"
        fake_uname.write_text('#!/usr/bin/env bash\necho "${FAKE_UNAME_M}"\n')
        fake_uname.chmod(0o755)

        for machine, expected_arch in (
            ("x86_64", "x86_64"),
            ("aarch64", "aarch64"),
            ("arm64", "aarch64"),
        ):
            with self.subTest(machine=machine):
                result, _ = self.run_launcher(
                    CORE_IMAGE="",
                    CORE_IMAGE_REPO="candidate",
                    FAKE_UNAME_M=machine,
                )
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertIn(
                    f"docker pull candidate:dev-{expected_arch}-22.04-cpu",
                    result.stdout,
                )

        self.log.unlink(missing_ok=True)
        result, calls = self.run_launcher(
            CORE_IMAGE="",
            CORE_IMAGE_REPO="candidate",
            FAKE_UNAME_M="armv7l",
        )
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("x86_64 and aarch64", result.stderr)
        self.assertNotIn(" up ", calls)

    def test_gpu_unavailable_does_not_fall_back_to_cpu(self):
        result, calls = self.run_launcher(CORE_USE_GPU="true", FAKE_NO_GPU="1")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("no NVIDIA GPU", result.stderr)
        self.assertNotIn(" up ", calls)

    def test_unhealthy_existing_container_fails(self):
        result, calls = self.run_launcher(
            CONTAINER_ID="existing", STATE="exited unhealthy"
        )
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("not healthy", result.stderr)
        self.assertNotIn(" exec ", calls)

    def test_dev_mode_configures_idempotent_runtime_autosource(self):
        result, _ = self.run_launcher()
        self.assertEqual(result.returncode, 0, result.stderr)
        homes = list((self.root / "cache/wheelos-core/homes").rglob("cpu"))
        self.assertEqual(len(homes), 1)
        bashrc = homes[0] / ".bashrc"
        self.assertTrue(bashrc.is_file())
        content = bashrc.read_text()
        self.assertEqual(content.count("# >>> wheelos-core runtime >>>"), 1)
        self.assertIn("/workspace/bazel-bin/core/bin/setup.bash", content)

        # Running again must not duplicate the managed block.
        result, _ = self.run_launcher(CONTAINER_ID="existing")
        self.assertEqual(result.returncode, 0, result.stderr)
        content_after = bashrc.read_text()
        self.assertEqual(content_after.count("# >>> wheelos-core runtime >>>"), 1)

    def test_test_mode_does_not_configure_runtime_autosource(self):
        result, _ = self.run_launcher(
            CORE_MODE="test", CORE_IMAGE="", CORE_IMAGE_REPO="candidate"
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        homes = list((self.root / "cache/wheelos-core/homes").rglob("test-cpu"))
        self.assertEqual(len(homes), 1)
        self.assertFalse((homes[0] / ".bashrc").exists())


if __name__ == "__main__":
    unittest.main()
