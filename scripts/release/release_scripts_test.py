#!/usr/bin/env python3

import json
import os
import shlex
import shutil
import stat
import subprocess
import sys
import tarfile
import tempfile
import unittest
import zipfile
from pathlib import Path


class ReleaseScriptsTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory(
            prefix="release-scripts-", dir=os.environ.get("TEST_TMPDIR")
        )
        self.addCleanup(directory.cleanup)
        self.work = Path(directory.name)
        self.repo = self.work / "repo"
        self.fake_bin = self.work / "bin"
        self.repo.mkdir(parents=True)
        self.fake_bin.mkdir(parents=True)
        self.call_log = self.work / "calls.log"
        (self.repo / "MODULE.bazel").write_text(
            'module(\n    name = "wheelos_core",\n    version = "1.0.5",\n)\n',
            encoding="utf-8",
        )
        (self.repo / "BUILD").write_text(
            'pkg_deb(\n    name = "core_deb",\n    version = "1.0.5",\n)\n',
            encoding="utf-8",
        )
        checker = self.repo / "scripts" / "release" / "check_release_version.py"
        checker.parent.mkdir(parents=True)
        shutil.copyfile(
            Path(__file__).resolve().with_name("check_release_version.py"),
            checker,
        )
        layer_checker = (
            self.repo / "scripts" / "testing" / "check_test_layers.py"
        )
        layer_checker.parent.mkdir(parents=True)
        layer_checker.write_text(
            'import os\n'
            'log = os.environ.get("CALL_LOG")\n'
            'if log:\n'
            '    with open(log, "a", encoding="utf-8") as fh:\n'
            '        fh.write("check_test_layers\\n")\n',
            encoding="utf-8",
        )
        self._write_executable(
            "git",
            """#!/bin/bash
if [ "$1 $2" = "rev-parse --show-toplevel" ]; then
  printf '%s\n' "$PWD"
elif [ "$1 $2" = "rev-parse HEAD" ]; then
  echo deadbeef
elif [ "$1 $2" = "rev-parse --short" ]; then
  echo deadbee
elif [ "$1 $2" = "rev-list --count" ]; then
  echo 144
elif [ "$1 $2" = "tag --points-at" ]; then
  if [ -n "${MOCK_RELEASE_TAG:-}" ]; then
    printf '%s\n' "$MOCK_RELEASE_TAG"
  fi
elif [ "$1 $2" = "status --porcelain" ]; then
  printf '%s' "${MOCK_GIT_DIRTY:-}"
else
  exit 1
fi
""",
        )

    def _script(self, name):
        return Path(__file__).resolve().with_name(name)

    def _write_executable(self, name, contents):
        path = self.fake_bin / name
        path.write_text(contents, encoding="utf-8")
        path.chmod(path.stat().st_mode | stat.S_IXUSR)
        return path

    def _env(self, **updates):
        env = dict(os.environ)
        env.update(
            {
                "PATH": str(self.fake_bin) + os.pathsep + env["PATH"],
                "CALL_LOG": str(self.call_log),
            }
        )
        for name in (
            "CYBER_RECORD_PLAY_FIXTURE",
            "PYCYBER_VERSION",
            "GITHUB_REF",
            "MOCK_RELEASE_TAG",
            "MOCK_GIT_DIRTY",
        ):
            env.pop(name, None)
        env.update(updates)
        return env

    def _install_fake_bazel(self, cquery_output=""):
        self._write_executable(
            "bazel",
            f"""#!/bin/bash
echo "bazel $*" >> "$CALL_LOG"
case "$1" in
  --version) echo "bazel fake";;
  cquery) printf '%b' {cquery_output!r};;
esac
""",
        )

    def test_pycyber_staging_requires_a_new_explicit_directory(self):
        staging = self.work / "existing-staging"
        staging.mkdir()
        (staging / "keep").write_text("user data")
        for args in ([], ["--staging-dir", str(staging)]):
            with self.subTest(args=args):
                result = subprocess.run(
                    [sys.executable, str(self._script("build_pycyber.py")), *args],
                    capture_output=True,
                    text=True,
                )
                self.assertNotEqual(0, result.returncode)
                self.assertEqual("user data", (staging / "keep").read_text())

    def _install_acceptance_bash(self, build_exit):
        self._write_executable(
            "bash",
            f"""#!/bin/bash
echo "bash $*" >> "$CALL_LOG"
case "$1" in
  scripts/release/check_bzlmod_lockfile.sh) exit 0;;
  scripts/release/build_release_artifacts.sh) exit {build_exit};;
  *) exit 0;;
esac
""",
        )

    def _install_fake_dpkg(self):
        self._write_executable(
            "dpkg-deb",
            """#!/bin/bash
if [ "$1" = "-f" ]; then
  case "$3" in
    Package) echo "${MOCK_DEB_PACKAGE:-wheelos-core}";;
    Version) echo "${MOCK_DEB_VERSION:-1.0.5}";;
    *) exit 1;;
  esac
  exit 0
fi
dest="$3"
root="$dest/opt/wheelos/core"
mkdir -p "$root/bin"
cat > "$root/bin/setup.bash" <<'EOF'
export PATH="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd):$PATH"
EOF
for tool in mainboard cyber_recorder cyber_monitor cyber_launch; do
  cat > "$root/bin/$tool" <<'EOF'
#!/bin/bash
exit 0
EOF
  chmod +x "$root/bin/$tool"
done
""",
        )

    def _install_fake_pycyber_tools(self):
        project = self.repo / "packaging" / "pycyber"
        stage = project / "staging" / "src" / "pycyber"
        stage.mkdir(parents=True, exist_ok=True)
        (stage / "__init__.py").write_text("original")
        for name in ("pyproject.toml", "setup.py", "README.md"):
            (project / name).write_text("fixture")
        python = self._write_executable(
            "release-python",
            """#!/bin/bash
set -e
echo "python $*" >> "$CALL_LOG"
if [ "$1" = "-c" ]; then
  case "$2" in
    *sys.executable*) echo "$0";;
    *sys.version_info.major*) echo 3.10;;
    "import build")
      if [ "${MOCK_MISSING_BUILD:-}" = 1 ] &&
         [ ! -f "$(dirname "$(dirname "$0")")/.installed-build" ]; then exit 1; fi;;
  esac
elif [ "$1 $2" = "-m venv" ]; then
  mkdir -p "$4/bin"
  cp "$0" "$4/bin/python"
  if [ "${MOCK_VENV_FAIL:-}" = 1 ]; then exit 10; fi
elif [ "$1 $2" = "-m pip" ]; then
  if [ "${MOCK_PIP_FAIL:-}" = 1 ]; then exit 11; fi
  root="$(dirname "$(dirname "$0")")"
  touch "$root/.installed-build"
  printf '#!/bin/bash\\n' > "$root/bin/patchelf"
  printf 'echo "${MOCK_INSTALLED_PATCHELF_VERSION:-patchelf 0.18.0}"\\n' \\
    >> "$root/bin/patchelf"
  chmod +x "$root/bin/patchelf"
elif [ "$1" = "scripts/release/build_pycyber.py" ]; then
  [ "$2" = "--staging-dir" ]
  mkdir -p "$3/src/pycyber"
  echo staged > "$3/src/pycyber/__init__.py"
elif [ "$1 $2" = "-m build" ]; then
  want_sdist=false
  while [ "$#" -gt 0 ]; do
    case "$1" in
      --sdist) want_sdist=true; shift;;
      --outdir) dist="$2"; shift 2;;
      *) project="$1"; shift;;
    esac
  done
  echo changed > "$project/staging/src/pycyber/__init__.py"
  if [ "${MOCK_BUILD_FAIL:-}" = 1 ]; then exit 1; fi
  /usr/bin/python3 - "$dist" "$want_sdist" <<'PY'
import io, pathlib, sys, tarfile, zipfile
dist = pathlib.Path(sys.argv[1])
with zipfile.ZipFile(dist / "pycyber-1.0.5-py3-none-any.whl", "w") as wheel:
    wheel.writestr("pycyber-1.0.5.dist-info/METADATA",
                   "Name: pycyber\\nVersion: 1.0.5\\n")
if sys.argv[2] == "true":
    data = b"Name: pycyber\\nVersion: 1.0.5\\n"
    info = tarfile.TarInfo("pycyber-1.0.5/PKG-INFO")
    info.size = len(data)
    with tarfile.open(dist / "pycyber-1.0.5.tar.gz", "w:gz") as archive:
        archive.addfile(info, io.BytesIO(data))
PY
elif [ "$1 $2" = "-m auditwheel" ] && [ "${MOCK_EMPTY_REPAIR:-}" != 1 ]; then
  if [ "${MOCK_REQUIRE_PRIVATE_PATCHELF:-}" = 1 ]; then
    case "$(command -v patchelf)" in
      */.pycyber-build-*/venv/bin/patchelf) ;; *) exit 12;;
    esac
  fi
  cp "$4" "$6/"
fi
""",
        )
        self._write_executable("patchelf", "#!/bin/bash\necho 'patchelf 0.18.0'\n")
        return python

    def test_release_output_directories_preserve_existing_data(self):
        self._install_fake_bazel()
        occupied = self.repo / "occupied"
        occupied.mkdir()
        sentinel = occupied / "keep"
        sentinel.write_text("user data", encoding="utf-8")
        link = self.repo / "link"
        link.symlink_to(occupied, target_is_directory=True)
        empty = self.repo / "empty"
        empty.mkdir()
        empty_link = self.repo / "empty-link"
        empty_link.symlink_to(empty, target_is_directory=True)
        for script in (
            "build_release_artifacts.sh",
            "build_and_package_pycyber.sh",
            "run_release_acceptance.sh",
        ):
            for target in (occupied, link, empty_link):
                with self.subTest(script=script, target=target):
                    result = subprocess.run(
                        [
                            "/bin/bash",
                            str(self._script(script)),
                            "--outdir",
                            f"{target}//",
                        ],
                        cwd=self.repo,
                        env=self._env(),
                        capture_output=True,
                        text=True,
                    )
                    self.assertNotEqual(0, result.returncode)
                    self.assertIn("non-existing or empty", result.stderr)
                    self.assertEqual("user data", sentinel.read_text())

    def test_acceptance_preserves_unrelated_root_logs(self):
        self._install_fake_bazel()
        files = [
            self.repo / name for name in ("test.record", "app.INFO", "app.log.INFO.1")
        ]
        for path in files:
            path.write_text("keep", encoding="utf-8")
        result = subprocess.run(
            [
                "/bin/bash",
                str(self._script("run_release_acceptance.sh")),
                "--stage",
                "runtime",
                "--outdir",
                str(self.repo / "report"),
            ],
            cwd=self.repo,
            env=self._env(),
            capture_output=True,
            text=True,
        )
        self.assertEqual(0, result.returncode, result.stderr)
        self.assertTrue(all(path.read_text() == "keep" for path in files))

    def test_pycyber_rejects_output_inside_build_tree(self):
        outdir = self.repo / "packaging" / "pycyber" / "dist" / "output"
        result = subprocess.run(
            [
                "/bin/bash",
                str(self._script("build_and_package_pycyber.sh")),
                "--outdir",
                str(outdir),
            ],
            cwd=self.repo,
            env=self._env(),
            capture_output=True,
            text=True,
        )
        self.assertNotEqual(0, result.returncode)
        self.assertIn("overlaps pycyber build directory", result.stderr)
        self.assertFalse(outdir.exists())

    def test_artifact_builder_propagates_query_and_checksum_failures(self):
        self._write_executable(
            "bazel",
            """#!/bin/bash
if [ "$1" = cquery ]; then
  echo bazel-bin/wheelos-core_1.0.5_amd64.deb
  exit 7
fi
echo "bazel fake"
""",
        )
        deb = self.repo / "bazel-bin" / "wheelos-core_1.0.5_amd64.deb"
        deb.parent.mkdir()
        deb.write_text("package")
        self._install_fake_dpkg()
        self._write_executable("bash", "#!/bin/bash\nexit 0\n")
        command = [
            "/bin/bash",
            str(self._script("build_release_artifacts.sh")),
            "--skip-baseline",
            "--skip-pycyber",
        ]
        result = subprocess.run(
            command + ["--outdir", str(self.repo / "query-failure")],
            cwd=self.repo,
            env=self._env(),
            capture_output=True,
            text=True,
        )
        self.assertNotEqual(0, result.returncode)
        self._install_fake_bazel("bazel-bin/wheelos-core_1.0.5_amd64.deb\n")
        self._write_executable("sha256sum", "#!/bin/bash\nexit 42\n")
        result = subprocess.run(
            command + ["--outdir", str(self.repo / "checksum-failure")],
            cwd=self.repo,
            env=self._env(),
            capture_output=True,
            text=True,
        )
        self.assertNotEqual(0, result.returncode)
        self.assertNotIn("Release artifacts are available", result.stdout)

    def test_pycyber_requires_repaired_wheel_and_checksums(self):
        python = self._install_fake_pycyber_tools()
        env = self._env(PYTHON=str(python), MOCK_RELEASE_TAG="wheelos_core-v1.0.5")
        for name, updates in (
            ("empty-repair", {"MOCK_EMPTY_REPAIR": "1"}),
            ("good", {}),
            ("bad-checksum", {}),
        ):
            with self.subTest(name=name):
                if name == "bad-checksum":
                    self._write_executable("sha256sum", "#!/bin/bash\nexit 42\n")
                outdir = self.repo / name
                result = subprocess.run(
                    [
                        "/bin/bash",
                        str(self._script("build_and_package_pycyber.sh")),
                        "--skip-build",
                        "--skip-validate",
                        "--skip-sdist",
                        "--outdir",
                        str(outdir),
                    ],
                    cwd=self.repo,
                    env={**env, **updates},
                    capture_output=True,
                    text=True,
                )
                if name == "good":
                    self.assertEqual(0, result.returncode, result.stderr)
                    sums = (outdir / "SHA256SUMS").read_text()
                    self.assertIn("pycyber-1.0.5-py3-none-any.whl", sums)
                    self.assertNotIn("SHA256SUMS", sums)
                else:
                    self.assertNotEqual(0, result.returncode)
                    if name == "empty-repair":
                        self.assertIn(
                            "auditwheel produced no repaired wheels", result.stderr
                        )
        calls = self.call_log.read_text()
        self.assertNotIn("-m pip install", calls)

    def test_pycyber_bootstraps_missing_tools_in_private_venv(self):
        python = self._install_fake_pycyber_tools()
        shared = self.repo / "packaging" / "pycyber" / ".venv"
        (shared / "bin").mkdir(parents=True)
        shared_python = shared / "bin" / "python"
        shared_python.write_text("#!/bin/bash\nexit 88\n")
        shared_python.chmod(0o755)
        (shared / "keep").write_text("user venv")
        for failure in ("none", "venv", "pip"):
            with self.subTest(failure=failure):
                outdir = self.repo / f"wheelhouse-{failure}"
                result = subprocess.run(
                    [
                        "/bin/bash",
                        str(self._script("build_and_package_pycyber.sh")),
                        "--skip-build",
                        "--skip-validate",
                        "--skip-sdist",
                        "--outdir",
                        str(outdir),
                    ],
                    cwd=self.repo,
                    env=self._env(
                        PYTHON=str(python),
                        MOCK_RELEASE_TAG="wheelos_core-v1.0.5",
                        MOCK_MISSING_BUILD="1",
                        MOCK_VENV_FAIL="1" if failure == "venv" else "0",
                        MOCK_PIP_FAIL="1" if failure == "pip" else "0",
                        MOCK_REQUIRE_PRIVATE_PATCHELF="1",
                    ),
                    capture_output=True,
                    text=True,
                )
                self.assertEqual(
                    failure == "none", result.returncode == 0, result.stderr
                )
                self.assertEqual("user venv", (shared / "keep").read_text())
                self.assertEqual("#!/bin/bash\nexit 88\n", shared_python.read_text())
                self.assertEqual([], list(outdir.glob(".pycyber-build-*")))
                self.assertEqual(
                    ["bin", "keep"], sorted(path.name for path in shared.iterdir())
                )
        calls = self.call_log.read_text()
        self.assertRegex(
            calls, r"-m venv --system-site-packages .*/\.pycyber-build-[0-9a-f]+/venv"
        )
        self.assertRegex(
            calls,
            r"-m pip install --no-user --ignore-installed --prefix "
            r".*/\.pycyber-build-[0-9a-f]+/venv build\n",
        )
        self.assertNotIn("--upgrade", calls)
        self.assertNotIn(str(shared), calls)

    def test_pycyber_help_describes_private_tool_venv(self):
        result = subprocess.run(
            ["/bin/bash", str(self._script("build_and_package_pycyber.sh")), "--help"],
            cwd=self.repo,
            capture_output=True,
            text=True,
        )
        self.assertEqual(0, result.returncode)
        self.assertIn("private temporary venv", result.stdout)
        self.assertNotIn("packaging/pycyber/.venv", result.stdout)

    def test_pycyber_patchelf_version_validation_and_private_bootstrap(self):
        if sys.platform != "linux":
            self.skipTest("auditwheel repair is Linux-only")
        python = self._install_fake_pycyber_tools()
        for name in (
            "python3",
            "date",
            "realpath",
            "mkdir",
            "uname",
            "dirname",
            "cp",
            "chmod",
            "touch",
            "rm",
            "sha256sum",
        ):
            executable = shutil.which(name)
            self.assertIsNotNone(executable, name)
            (self.fake_bin / name).symlink_to(executable)
        shared = self.repo / "packaging" / "pycyber" / ".venv"
        shared.mkdir()
        (shared / "keep").write_text("user venv")
        for name, output, exit_code, install, succeeds in (
            ("missing", None, 0, True, True),
            ("old", "patchelf 0.14.3", 0, True, True),
            ("invalid", "not a version", 0, True, True),
            ("prerelease", "patchelf 0.14.5-rc1", 0, True, True),
            ("broken", "", 1, True, True),
            ("minimum", "patchelf 0.14.5", 0, False, True),
            ("newer", "patchelf 0.18.0", 0, False, True),
            ("major", "patchelf 1.0.0", 0, False, True),
            ("bad-install", "patchelf 0.14.3", 0, True, False),
            ("skipped", "patchelf 0.14.3", 0, False, True),
        ):
            with self.subTest(case=name):
                patchelf = self.fake_bin / "patchelf"
                patchelf.unlink(missing_ok=True)
                if output is not None:
                    self._write_executable(
                        "patchelf",
                        f"#!/bin/bash\nprintf '%s\\n' {shlex.quote(output)}\n"
                        f"exit {exit_code}\n",
                    )
                self.call_log.write_text("")
                outdir = self.repo / f"version-{name}"
                command = [
                    "/bin/bash",
                    str(self._script("build_and_package_pycyber.sh")),
                    "--skip-build",
                    "--skip-validate",
                    "--skip-sdist",
                    "--outdir",
                    str(outdir),
                ]
                if name == "skipped":
                    command.append("--skip-auditwheel")
                result = subprocess.run(
                    command,
                    cwd=self.repo,
                    env=self._env(
                        PATH=str(self.fake_bin),
                        PYTHON=str(python),
                        MOCK_RELEASE_TAG="wheelos_core-v1.0.5",
                        MOCK_REQUIRE_PRIVATE_PATCHELF="1" if install else "0",
                        MOCK_INSTALLED_PATCHELF_VERSION=(
                            "patchelf 0.14.3"
                            if name == "bad-install"
                            else "patchelf 0.14.5"
                        ),
                    ),
                    capture_output=True,
                    text=True,
                )
                self.assertEqual(succeeds, result.returncode == 0, result.stderr)
                calls = self.call_log.read_text()
                self.assertEqual(install, "-m pip install" in calls)
                if install:
                    self.assertIn("patchelf>=0.14.5", calls)
                    self.assertIn("version >= 0.14.5 is required", result.stderr)
                if not succeeds:
                    self.assertIn("pycyber build tools still missing", result.stderr)
                self.assertEqual([], list(outdir.glob(".pycyber-build-*")))
                self.assertEqual("user venv", (shared / "keep").read_text())

    def test_pycyber_build_preserves_shared_directories_on_success_and_failure(self):
        python = self._install_fake_pycyber_tools()
        project = self.repo / "packaging" / "pycyber"
        for name in ("staging", "build", "dist"):
            directory = project / name
            directory.mkdir(exist_ok=True)
            (directory / "keep").write_text(f"user {name}")
        source = project / "staging" / "src" / "pycyber" / "__init__.py"
        source.unlink()
        external = self.repo / "user-source.py"
        external.write_text("user source")
        source.symlink_to(external)
        for skip in (False, True):
            for fail in (False, True):
                with self.subTest(skip_build=skip, build_fails=fail):
                    outdir = self.repo / f"private-{skip}-{fail}"
                    command = [
                        "/bin/bash",
                        str(self._script("build_and_package_pycyber.sh")),
                        "--skip-validate",
                        "--outdir",
                        str(outdir),
                    ]
                    if skip:
                        command.append("--skip-build")
                    result = subprocess.run(
                        command,
                        cwd=self.repo,
                        env=self._env(
                            PYTHON=str(python),
                            MOCK_RELEASE_TAG="wheelos_core-v1.0.5",
                            MOCK_BUILD_FAIL="1" if fail else "0",
                        ),
                        capture_output=True,
                        text=True,
                    )
                    self.assertEqual(not fail, result.returncode == 0, result.stderr)
                    for name in ("staging", "build", "dist"):
                        self.assertEqual(
                            f"user {name}", (project / name / "keep").read_text()
                        )
                    self.assertEqual("user source", external.read_text())
                    self.assertTrue(source.is_symlink())
                    self.assertEqual([], list(outdir.glob(".pycyber-build-*")))
                    if not fail:
                        self.assertTrue(list(outdir.glob("*.whl")))
                        self.assertTrue(list(outdir.glob("*.tar.gz")))

    def test_pycyber_skip_build_requires_existing_stage(self):
        python = self._install_fake_pycyber_tools()
        shutil.rmtree(self.repo / "packaging" / "pycyber" / "staging")
        outdir = self.repo / "missing-stage"
        result = subprocess.run(
            [
                "/bin/bash",
                str(self._script("build_and_package_pycyber.sh")),
                "--skip-build",
                "--skip-validate",
                "--outdir",
                str(outdir),
            ],
            cwd=self.repo,
            env=self._env(PYTHON=str(python), MOCK_RELEASE_TAG="wheelos_core-v1.0.5"),
            capture_output=True,
            text=True,
        )
        self.assertNotEqual(0, result.returncode)
        self.assertIn("--skip-build requires", result.stderr)
        self.assertEqual([], list(outdir.glob(".pycyber-build-*")))

    def test_pycyber_private_staging_builds_real_wheel_and_sdist(self):
        python = shutil.which("python3.10")
        if (
            not python
            or subprocess.run(
                [
                    python,
                    "-c",
                    "import build, setuptools, setuptools_scm, twine, wheel",
                ],
                capture_output=True,
            ).returncode
        ):
            self.skipTest("Python 3.10 packaging tools are unavailable")
        project = self.repo / "packaging" / "pycyber"
        project.mkdir(parents=True)
        (project / "pyproject.toml").write_text(
            """[build-system]
requires = ["setuptools>=69", "wheel", "setuptools_scm"]
build-backend = "setuptools.build_meta"
[project]
name = "pycyber"
dynamic = ["version"]
readme = "README.md"
[tool.setuptools]
package-dir = {"" = "staging/src"}
[tool.setuptools.packages.find]
where = ["staging/src"]
[tool.setuptools.package-data]
"pycyber.internal" = ["*.so"]
"pycyber.proto" = ["*.proto"]
[tool.setuptools_scm]
write_to = "staging/src/pycyber/_version.py"
""",
        )
        (project / "README.md").write_text("Fixture")
        (project / "setup.py").write_text(
            "from setuptools import Distribution, setup\n"
            "class BinaryDistribution(Distribution):\n"
            "    def has_ext_modules(self): return True\n"
            "setup(distclass=BinaryDistribution)\n"
        )
        for name in ("staging", "build", "dist"):
            (project / name).mkdir()
            (project / name / "keep").write_text("user")
        builder = self.repo / "scripts" / "release" / "build_pycyber.py"
        shutil.copyfile(self._script("build_pycyber.py"), builder)
        source = self.repo / "cyber" / "python" / "pycyber"
        source.mkdir(parents=True)
        for name in (
            "__init__.py",
            "_internal.py",
            "cyber.py",
            "cyber_time.py",
            "cyber_timer.py",
            "parameter.py",
            "record.py",
        ):
            (source / name).write_text("# fixture\n")
        extension = self.repo / "bazel-bin" / "cyber" / "python" / "internal"
        extension.mkdir(parents=True)
        (extension / "_cyber_wrapper.so").write_bytes(b"fixture")
        conf = self.repo / "cyber" / "conf"
        conf.mkdir(parents=True)
        (conf / "test.conf").write_text("fixture")
        proto = self.repo / "cyber" / "proto"
        proto.mkdir(parents=True)
        (proto / "record.proto").write_text('syntax = "proto3";')
        (proto / "record_pb2.py").write_text("# fixture\n")
        self._install_fake_bazel("cyber/proto/record_pb2.py\n")
        wrapper = self._write_executable(
            "real-release-python",
            f"""#!/bin/bash
if [ "$1" = "-c" ] && [[ "$2" == *sys.executable* ]]; then
  echo "$0"
elif [ "$1 $2" = "-m build" ]; then
  shift 2
  exec {shlex.quote(python)} -m build --no-isolation "$@"
else
  exec {shlex.quote(python)} "$@"
fi
""",
        )
        outdir = self.repo / "real-wheelhouse"
        result = subprocess.run(
            [
                "/bin/bash",
                str(self._script("build_and_package_pycyber.sh")),
                "--skip-auditwheel",
                "--skip-validate",
                "--outdir",
                str(outdir),
            ],
            cwd=self.repo,
            env=self._env(PYTHON=str(wrapper), MOCK_RELEASE_TAG="wheelos_core-v1.0.5"),
            capture_output=True,
            text=True,
        )
        self.assertEqual(0, result.returncode, result.stdout + result.stderr)
        wheels = list(outdir.glob("*.whl"))
        sdists = list(outdir.glob("*.tar.gz"))
        self.assertEqual(1, len(wheels))
        self.assertEqual(1, len(sdists))
        with zipfile.ZipFile(wheels[0]) as wheel:
            self.assertIn("pycyber/internal/_cyber_wrapper.so", wheel.namelist())
            self.assertIn("pycyber/proto/record_pb2.py", wheel.namelist())
        with tarfile.open(sdists[0]) as archive:
            self.assertTrue(
                any(
                    name.endswith("/staging/src/pycyber/cyber.py")
                    for name in archive.getnames()
                )
            )
        for name in ("staging", "build", "dist"):
            self.assertEqual("user", (project / name / "keep").read_text())
        self.assertEqual([], list(outdir.glob(".pycyber-build-*")))

    def test_acceptance_only_skips_baseline_when_requested(self):
        self._install_fake_bazel()
        self._install_acceptance_bash(build_exit=7)

        for skip_requested in (False, True):
            with self.subTest(skip_requested=skip_requested):
                self.call_log.write_text("", encoding="utf-8")
                outdir = self.repo / ("skip" if skip_requested else "default")
                command = [
                    "/bin/bash",
                    str(self._script("run_release_acceptance.sh")),
                    "--stage",
                    "packaging",
                    "--outdir",
                    str(outdir),
                ]
                if skip_requested:
                    command.append("--skip-baseline")
                result = subprocess.run(
                    command,
                    cwd=self.repo,
                    env=self._env(),
                    capture_output=True,
                    text=True,
                )
                self.assertNotEqual(0, result.returncode)
                build_call = next(
                    line
                    for line in self.call_log.read_text(encoding="utf-8").splitlines()
                    if "build_release_artifacts.sh" in line
                )
                self.assertEqual(
                    skip_requested,
                    "--skip-baseline" in build_call,
                    build_call,
                )
                report = json.loads((outdir / "report.json").read_text())
                self.assertEqual("failed", report["overall_status"])
                self.assertTrue(report["stage_results"])

    def test_runtime_report_records_self_contained_fixture_coverage(self):
        self._install_fake_bazel()
        outdir = self.repo / "runtime-success"
        result = subprocess.run(
            [
                "/bin/bash",
                str(self._script("run_release_acceptance.sh")),
                "--stage",
                "runtime",
                "--outdir",
                str(outdir),
            ],
            cwd=self.repo,
            env=self._env(),
            capture_output=True,
            text=True,
        )
        self.assertEqual(0, result.returncode, result.stderr)
        report = json.loads((outdir / "report.json").read_text())
        self.assertEqual("passed", report["overall_status"])
        self.assertEqual(
            {
                "mode": "self_contained",
                "path": None,
                "self_contained": "actual",
                "external": "skipped",
            },
            report["fixture_coverage"],
        )
        calls = self.call_log.read_text(encoding="utf-8")
        self.assertEqual(1, calls.count("core_tool_matrix_tests"))
        self.assertNotIn("examples_regression_tests", calls)

    def test_explicit_missing_fixture_fails_acceptance(self):
        self._install_fake_bazel()
        missing = self.repo / "missing.record"
        outdir = self.repo / "missing-fixture"
        result = subprocess.run(
            [
                "/bin/bash",
                str(self._script("run_release_acceptance.sh")),
                "--stage",
                "runtime",
                "--outdir",
                str(outdir),
            ],
            cwd=self.repo,
            env=self._env(CYBER_RECORD_PLAY_FIXTURE=str(missing)),
            capture_output=True,
            text=True,
        )
        self.assertNotEqual(0, result.returncode)
        report = json.loads((outdir / "report.json").read_text())
        self.assertEqual("failed", report["overall_status"])
        self.assertEqual("failed", report["fixture_coverage"]["external"])
        self.assertNotIn(
            "core_tool_matrix_tests",
            self.call_log.read_text(encoding="utf-8"),
        )

    def test_explicit_fixture_is_forwarded_and_reported_as_actual(self):
        self._install_fake_bazel()
        fixture = self.repo / "fixture.record"
        fixture.write_text("record", encoding="utf-8")
        outdir = self.repo / "external-fixture"
        result = subprocess.run(
            [
                "/bin/bash",
                str(self._script("run_release_acceptance.sh")),
                "--stage",
                "runtime",
                "--outdir",
                str(outdir),
            ],
            cwd=self.repo,
            env=self._env(CYBER_RECORD_PLAY_FIXTURE=str(fixture)),
            capture_output=True,
            text=True,
        )
        self.assertEqual(0, result.returncode, result.stderr)
        report = json.loads((outdir / "report.json").read_text())
        self.assertEqual("actual", report["fixture_coverage"]["external"])
        self.assertEqual("skipped", report["fixture_coverage"]["self_contained"])
        self.assertIn(
            f"--test_env=CYBER_RECORD_PLAY_FIXTURE={fixture}",
            self.call_log.read_text(encoding="utf-8"),
        )

    def test_artifact_builder_validates_and_copies_ci_deb(self):
        deb = self.repo / "bazel-bin" / "wheelos-core_1.0.5_amd64.deb"
        deb.parent.mkdir(parents=True)
        deb.write_text("ci package", encoding="utf-8")
        self._install_fake_bazel("bazel-bin/wheelos-core_1.0.5_amd64.deb\n")
        self._install_fake_dpkg()
        self._write_executable(
            "bash",
            """#!/bin/bash
echo "bash $*" >> "$CALL_LOG"
exit 0
""",
        )
        outdir = self.repo / "release"
        result = subprocess.run(
            [
                "/bin/bash",
                str(self._script("build_release_artifacts.sh")),
                "--outdir",
                str(outdir),
                "--skip-baseline",
                "--skip-pycyber",
            ],
            cwd=self.repo,
            env=self._env(),
            capture_output=True,
            text=True,
        )
        self.assertEqual(0, result.returncode, result.stderr)
        calls = self.call_log.read_text(encoding="utf-8")
        self.assertIn("bazel build --config=ci", calls)
        self.assertIn("bazel cquery --config=ci", calls)
        self.assertIn(f"--deb {deb}", calls)
        self.assertEqual(
            "ci package",
            (outdir / "core" / deb.name).read_text(encoding="utf-8"),
        )
        self.assertIn(
            "core_version=1.0.5",
            (outdir / "manifest.txt").read_text(encoding="utf-8"),
        )

    def test_release_version_rejects_drift_and_wrong_tag(self):
        script = str(self._script("check_release_version.py"))

        def verify(**env):
            return subprocess.run(
                [sys.executable, script, "--release"],
                cwd=self.repo,
                env=self._env(**env),
                capture_output=True,
                text=True,
            )

        self.assertEqual("1.0.5", verify().stdout.strip())
        self.assertEqual(
            "1.0.5",
            verify(MOCK_RELEASE_TAG="wheelos_core-v1.0.5").stdout.strip(),
        )
        wrong_tag = verify(MOCK_RELEASE_TAG="wheelos_core-v1.0.4")
        self.assertNotEqual(0, wrong_tag.returncode)
        self.assertIn("release tag(s)", wrong_tag.stderr)
        wrong_wheel = verify(
            MOCK_RELEASE_TAG="wheelos_core-v1.0.5", PYCYBER_VERSION="1.0.4"
        )
        self.assertNotEqual(0, wrong_wheel.returncode)
        self.assertIn("PYCYBER_VERSION", wrong_wheel.stderr)
        (self.repo / "BUILD").write_text(
            'pkg_deb(\n    name = "core_deb",\n    version = "1.0.4",\n)\n',
            encoding="utf-8",
        )
        drift = verify()
        self.assertNotEqual(0, drift.returncode)
        self.assertIn("Debian package version", drift.stderr)

    def test_artifact_builder_rejects_wrong_deb_before_copy(self):
        deb = self.repo / "bazel-bin" / "wheelos-core_1.0.4_amd64.deb"
        deb.parent.mkdir(parents=True)
        deb.write_text("old package", encoding="utf-8")
        self._install_fake_bazel("bazel-bin/wheelos-core_1.0.4_amd64.deb\n")
        self._install_fake_dpkg()
        outdir = self.repo / "release"
        result = subprocess.run(
            [
                "/bin/bash",
                str(self._script("build_release_artifacts.sh")),
                "--outdir",
                str(outdir),
                "--skip-baseline",
                "--skip-pycyber",
            ],
            cwd=self.repo,
            env=self._env(),
            capture_output=True,
            text=True,
        )
        self.assertNotEqual(0, result.returncode)
        self.assertIn("unexpected Debian artifact", result.stderr)
        self.assertEqual([], list((outdir / "core").iterdir()))

    def test_artifact_builder_rejects_renamed_old_deb(self):
        deb = self.repo / "bazel-bin" / "wheelos-core_1.0.5_amd64.deb"
        deb.parent.mkdir(parents=True)
        deb.write_text("old package renamed", encoding="utf-8")
        self._install_fake_bazel("bazel-bin/wheelos-core_1.0.5_amd64.deb\n")
        self._install_fake_dpkg()
        outdir = self.repo / "release"
        result = subprocess.run(
            [
                "/bin/bash",
                str(self._script("build_release_artifacts.sh")),
                "--outdir",
                str(outdir),
                "--skip-baseline",
                "--skip-pycyber",
            ],
            cwd=self.repo,
            env=self._env(MOCK_DEB_VERSION="1.0.4"),
            capture_output=True,
            text=True,
        )
        self.assertNotEqual(0, result.returncode)
        self.assertIn("Debian artifact metadata", result.stderr)
        self.assertEqual([], list((outdir / "core").iterdir()))

    def test_tagged_release_rejects_wrong_wheel_version(self):
        wheelhouse = self.repo / "wheelhouse"
        wheelhouse.mkdir()
        wheel = wheelhouse / "pycyber-1.0.4-py3-none-any.whl"
        with zipfile.ZipFile(wheel, "w") as archive:
            archive.writestr(
                "pycyber-1.0.4.dist-info/METADATA",
                "Name: pycyber\nVersion: 1.0.4\n",
            )
        command = [
            sys.executable,
            str(self._script("check_release_version.py")),
            "--release",
            "--wheelhouse",
            str(wheelhouse),
        ]
        result = subprocess.run(
            command,
            cwd=self.repo,
            env=self._env(MOCK_RELEASE_TAG="wheelos_core-v1.0.5"),
            capture_output=True,
            text=True,
        )
        self.assertNotEqual(0, result.returncode)
        self.assertIn("unexpected pycyber artifact", result.stderr)
        wheel.rename(wheelhouse / "pycyber-1.0.5-py3-none-any.whl")
        result = subprocess.run(
            command,
            cwd=self.repo,
            env=self._env(MOCK_RELEASE_TAG="wheelos_core-v1.0.5"),
            capture_output=True,
            text=True,
        )
        self.assertNotEqual(0, result.returncode)
        self.assertIn("pycyber artifact metadata", result.stderr)
        wheel = wheelhouse / "pycyber-1.0.5-py3-none-any.whl"
        with zipfile.ZipFile(wheel, "w") as archive:
            archive.writestr(
                "pycyber-1.0.5.dist-info/METADATA",
                "Name: pycyber\nVersion: 1.0.5\n",
            )
        result = subprocess.run(
            command,
            cwd=self.repo,
            env=self._env(MOCK_RELEASE_TAG="wheelos_core-v1.0.5"),
            capture_output=True,
            text=True,
        )
        self.assertEqual(0, result.returncode, result.stderr)

    def test_tagged_release_rejects_sdist_metadata_drift(self):
        wheelhouse = self.repo / "wheelhouse"
        wheelhouse.mkdir()
        wheel = wheelhouse / "pycyber-1.0.5-py3-none-any.whl"
        with zipfile.ZipFile(wheel, "w") as archive:
            archive.writestr(
                "pycyber-1.0.5.dist-info/METADATA",
                "Name: pycyber\nVersion: 1.0.5\n",
            )
        sdist = wheelhouse / "pycyber-1.0.5.tar.gz"
        metadata = self.repo / "PKG-INFO"
        metadata.write_text("Name: pycyber\nVersion: 1.0.4\n", encoding="utf-8")
        with tarfile.open(sdist, "w:gz") as archive:
            archive.add(metadata, arcname="pycyber-1.0.5/PKG-INFO")
            metadata.write_text("Name: pycyber\nVersion: 1.0.5\n", encoding="utf-8")
            archive.add(
                metadata,
                arcname="pycyber-1.0.5/staging/src/pycyber.egg-info/PKG-INFO",
            )
        result = subprocess.run(
            [
                sys.executable,
                str(self._script("check_release_version.py")),
                "--release",
                "--wheelhouse",
                str(wheelhouse),
            ],
            cwd=self.repo,
            env=self._env(MOCK_RELEASE_TAG="wheelos_core-v1.0.5"),
            capture_output=True,
            text=True,
        )
        self.assertNotEqual(0, result.returncode)
        self.assertIn("pycyber artifact metadata", result.stderr)

    def test_untagged_dev_artifacts_validate_name_and_embedded_version(self):
        wheelhouse = self.repo / "wheelhouse"
        wheelhouse.mkdir()
        version = "1.0.5.dev144+gdeadbee"
        wheel = wheelhouse / f"pycyber-{version}-py3-none-any.whl"
        command = [
            sys.executable,
            str(self._script("check_release_version.py")),
            "--release",
            "--wheelhouse",
            str(wheelhouse),
        ]
        with zipfile.ZipFile(wheel, "w") as archive:
            archive.writestr(
                f"pycyber-{version}.dist-info/METADATA",
                "Name: pycyber\nVersion: 1.0.4\n",
            )
        result = subprocess.run(
            command,
            cwd=self.repo,
            env=self._env(),
            capture_output=True,
            text=True,
        )
        self.assertNotEqual(0, result.returncode)
        self.assertIn("pycyber artifact metadata", result.stderr)
        with zipfile.ZipFile(wheel, "w") as archive:
            archive.writestr(
                f"pycyber-{version}.dist-info/METADATA",
                f"Name: pycyber\nVersion: {version}\n",
            )
        sdist = wheelhouse / f"pycyber-{version}.tar.gz"
        metadata = self.repo / "PKG-INFO"
        metadata.write_text("Name: pycyber\nVersion: 1.0.4\n", encoding="utf-8")
        with tarfile.open(sdist, "w:gz") as archive:
            archive.add(metadata, arcname=f"pycyber-{version}/PKG-INFO")
        result = subprocess.run(
            command,
            cwd=self.repo,
            env=self._env(),
            capture_output=True,
            text=True,
        )
        self.assertNotEqual(0, result.returncode)
        self.assertIn("pycyber artifact metadata", result.stderr)
        metadata.write_text(f"Name: pycyber\nVersion: {version}\n", encoding="utf-8")
        with tarfile.open(sdist, "w:gz") as archive:
            archive.add(metadata, arcname=f"pycyber-{version}/PKG-INFO")
            metadata.write_text("Name: pycyber\nVersion: 1.0.4\n", encoding="utf-8")
            archive.add(
                metadata,
                arcname=f"pycyber-{version}/staging/src/pycyber.egg-info/PKG-INFO",
            )
        result = subprocess.run(
            command,
            cwd=self.repo,
            env=self._env(),
            capture_output=True,
            text=True,
        )
        self.assertEqual(0, result.returncode, result.stderr)
        self.assertEqual(
            version,
            subprocess.run(
                [
                    sys.executable,
                    str(self._script("check_release_version.py")),
                    "--python-version",
                ],
                cwd=self.repo,
                env=self._env(),
                capture_output=True,
                text=True,
                check=True,
            ).stdout.strip(),
        )

    def test_publish_requires_matching_tag_ref_and_override(self):
        command = [
            sys.executable,
            str(self._script("check_release_version.py")),
            "--publish",
        ]

        def verify(**env):
            return subprocess.run(
                command,
                cwd=self.repo,
                env=self._env(**env),
                capture_output=True,
                text=True,
            )

        self.assertIn("publish requires", verify().stderr)
        self.assertIn(
            "clean worktree",
            verify(
                MOCK_RELEASE_TAG="wheelos_core-v1.0.5",
                MOCK_GIT_DIRTY=" M BUILD",
            ).stderr,
        )
        self.assertIn(
            "publish ref",
            verify(
                MOCK_RELEASE_TAG="wheelos_core-v1.0.5",
                GITHUB_REF="refs/tags/wheelos_core-v1.0.4",
            ).stderr,
        )
        self.assertIn(
            "PYCYBER_VERSION",
            verify(
                MOCK_RELEASE_TAG="wheelos_core-v1.0.5",
                GITHUB_REF="refs/tags/wheelos_core-v1.0.5",
                PYCYBER_VERSION="9.9.9",
            ).stderr,
        )
        self.assertEqual(
            0,
            verify(
                MOCK_RELEASE_TAG="wheelos_core-v1.0.5",
                GITHUB_REF="refs/tags/wheelos_core-v1.0.5",
            ).returncode,
        )
        self.assertEqual(
            "9.9.9",
            subprocess.run(
                [
                    sys.executable,
                    str(self._script("check_release_version.py")),
                    "--python-version",
                ],
                cwd=self.repo,
                env=self._env(PYCYBER_VERSION="9.9.9"),
                capture_output=True,
                text=True,
                check=True,
            ).stdout.strip(),
        )

    def test_publish_entrypoints_reject_untagged_head_before_build(self):
        for script in (
            "build_release_artifacts.sh",
            "build_and_package_pycyber.sh",
        ):
            with self.subTest(script=script):
                result = subprocess.run(
                    ["/bin/bash", str(self._script(script)), "--publish"],
                    cwd=self.repo,
                    env=self._env(),
                    capture_output=True,
                    text=True,
                )
                self.assertNotEqual(0, result.returncode)
                self.assertIn("publish requires", result.stderr)
        self.assertFalse((self.repo / "packaging" / "pycyber" / ".venv").exists())

    def test_baseline_uses_test_layers_and_forwards_fixture(self):
        self._install_fake_bazel()
        self._write_executable(
            "bash",
            """#!/bin/bash
echo "bash $*" >> "$CALL_LOG"
exit 0
""",
        )
        fixture = self.repo / "fixture.record"
        fixture.write_text("record", encoding="utf-8")
        result = subprocess.run(
            ["/bin/bash", str(self._script("ubuntu2204_baseline.sh"))],
            cwd=self.repo,
            env=self._env(CYBER_RECORD_PLAY_FIXTURE=str(fixture)),
            capture_output=True,
            text=True,
        )
        self.assertEqual(0, result.returncode, result.stderr)
        calls = self.call_log.read_text(encoding="utf-8")
        self.assertIn("check_test_layers", calls)
        for target in (
            "//tests:unit",
            "//tests:integration",
            "//tests:performance_regression",
        ):
            self.assertEqual(1, calls.count(target))
        self.assertNotIn("core_tool_matrix_tests", calls)
        self.assertNotIn("examples_regression_tests", calls)
        self.assertIn(
            f"--test_env=CYBER_RECORD_PLAY_FIXTURE={fixture}",
            calls,
        )

    def test_leak_checks_reject_possible_losses(self):
        self._install_fake_bazel()
        self._write_executable(
            "valgrind",
            """#!/bin/bash
printf '%s\\n' "$*" >> "$CALL_LOG"
case " $* " in
  *" --errors-for-leak-kinds=definite,indirect,possible "*) exit 1;;
  *) exit 0;;
esac
""",
        )
        for script in (
            "run_memory_leak_check.sh",
            "run_cyber_memory_leak_matrix.sh",
        ):
            with self.subTest(script=script):
                result = subprocess.run(
                    [
                        "/bin/bash",
                        str(self._script(script)),
                        "--outdir",
                        str(self.repo / script),
                    ],
                    cwd=self.repo,
                    env=self._env(),
                    capture_output=True,
                    text=True,
                )
                self.assertNotEqual(0, result.returncode)
        calls = self.call_log.read_text(encoding="utf-8")
        self.assertEqual(
            6,
            calls.count("--errors-for-leak-kinds=definite,indirect,possible"),
        )

    def test_downstream_sdk_declares_direct_build_rule_dependencies(self):
        (self.repo / ".bazelversion").write_text("8.8.1\n", encoding="utf-8")
        self._write_executable(
            "bazel",
            """#!/bin/bash
set -e
grep -q 'bazel_dep(name = "rules_cc", version = "0.2.26")' MODULE.bazel
grep -q 'bazel_dep(name = "rules_python", version = "2.4.1")' MODULE.bazel
grep -q 'python_version = "3.10"' MODULE.bazel
echo "bazel $*" >> "$CALL_LOG"
""",
        )
        result = subprocess.run(
            [
                "/bin/bash",
                str(self._script("validate_downstream_bazel_sdk.sh")),
            ],
            cwd=self.repo,
            env=self._env(),
            capture_output=True,
            text=True,
        )
        self.assertEqual(0, result.returncode, result.stderr)
        calls = self.call_log.read_text(encoding="utf-8")
        self.assertIn("//:cpp_consumer", calls)
        self.assertIn("//:python_consumer", calls)

    def test_exact_deb_validation_does_not_invoke_bazel(self):
        deb = self.repo / "input.deb"
        deb.write_text("package", encoding="utf-8")
        self._write_executable(
            "bazel",
            """#!/bin/bash
echo "unexpected bazel $*" >> "$CALL_LOG"
exit 99
""",
        )
        self._install_fake_dpkg()
        result = subprocess.run(
            [
                "/bin/bash",
                str(self._script("validate_runtime_bundle.sh")),
                "--deb",
                str(deb),
                "--workdir",
                str(self.repo / "validation"),
            ],
            cwd=self.repo,
            env=self._env(),
            capture_output=True,
            text=True,
        )
        self.assertEqual(0, result.returncode, result.stderr)
        self.assertNotIn(
            "unexpected bazel",
            (
                self.call_log.read_text(encoding="utf-8")
                if self.call_log.exists()
                else ""
            ),
        )

    def test_config_validation_builds_and_queries_same_configuration(self):
        deb = self.repo / "bazel-out" / "k8-opt" / "bin" / "wheelos_core.deb"
        deb.parent.mkdir(parents=True)
        deb.write_text("package", encoding="utf-8")
        self._install_fake_bazel("bazel-out/k8-opt/bin/wheelos_core.deb\n")
        self._install_fake_dpkg()
        result = subprocess.run(
            [
                "/bin/bash",
                str(self._script("validate_runtime_bundle.sh")),
                "--config",
                "ci",
                "--workdir",
                str(self.repo / "validation"),
            ],
            cwd=self.repo,
            env=self._env(),
            capture_output=True,
            text=True,
        )
        self.assertEqual(0, result.returncode, result.stderr)
        calls = self.call_log.read_text(encoding="utf-8")
        self.assertEqual(1, calls.count("bazel build"))
        self.assertEqual(1, calls.count("bazel cquery"))
        self.assertIn("bazel build --config=ci", calls)
        self.assertIn("bazel cquery --config=ci", calls)


if __name__ == "__main__":
    unittest.main()
