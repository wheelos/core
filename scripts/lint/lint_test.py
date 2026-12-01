#!/usr/bin/env python3

import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


class LintTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        root = Path(temporary.name)
        self.repo = root / "repo"
        self.bin = root / "bin"
        self.bin.mkdir()
        script = self.repo / "scripts/lint/lint.sh"
        script.parent.mkdir(parents=True)
        shutil.copyfile(Path(__file__).with_name("lint.sh"), script)
        self.script = script
        self.log = root / "calls"
        for name in ("dirname", "mktemp", "rm"):
            (self.bin / name).symlink_to(shutil.which(name))

    def executable(self, name, content):
        path = self.bin / name
        path.write_text(content)
        path.chmod(0o755)

    def git(self):
        self.executable(
            "git",
            """#!/bin/bash
case "$1" in
  rev-parse)
    [[ "${FAKE_GIT_MODE:-}" != bad-base ]] ;;
  ls-files|diff)
    case "${FAKE_GIT_MODE:-}" in
      fail) exit 42 ;;
      files) printf 'src/name with space.py\\0' ;;
    esac ;;
esac
""",
        )

    def run_lint(self, *args, **env):
        return subprocess.run(
            ["/bin/bash", str(self.script), *args],
            cwd=self.repo,
            env={"PATH": str(self.bin), "CALL_LOG": str(self.log), **env},
            text=True,
            capture_output=True,
            check=False,
        )

    def test_missing_git_fails_instead_of_skipping_all_files(self):
        result = self.run_lint("--all")
        self.assertNotEqual(0, result.returncode)
        self.assertIn("Required command 'git' was not found", result.stderr)
        self.assertNotIn("All selected lint checks passed", result.stdout)

    def test_failed_file_enumeration_fails_for_checkout_and_diff(self):
        self.git()
        for args in (("--py",), ("--py", "--diff", "base")):
            with self.subTest(args=args):
                result = self.run_lint(*args, FAKE_GIT_MODE="fail")
                self.assertNotEqual(0, result.returncode)
                self.assertNotIn("All selected lint checks passed", result.stdout)

    def test_not_a_git_checkout_fails(self):
        (self.bin / "git").symlink_to(shutil.which("git"))
        result = self.run_lint("--py")
        self.assertNotEqual(0, result.returncode)
        self.assertNotIn("All selected lint checks passed", result.stdout)

    def test_empty_file_list_is_a_successful_noop(self):
        self.git()
        result = self.run_lint("--all")
        self.assertEqual(0, result.returncode, result.stderr)
        self.assertIn("All selected lint checks passed", result.stdout)

    def test_nul_delimited_paths_with_spaces_reach_all_python_tools(self):
        self.git()
        source = self.repo / "src/name with space.py"
        source.parent.mkdir()
        source.write_text("pass\n")
        for name in ("black", "isort", "flake8"):
            self.executable(
                name,
                '#!/bin/bash\nprintf "%s\\n" "$*" >> "$CALL_LOG"\n',
            )
        result = self.run_lint("--py", FAKE_GIT_MODE="files")
        self.assertEqual(0, result.returncode, result.stderr)
        self.assertEqual(3, self.log.read_text().count("src/name with space.py"))


if __name__ == "__main__":
    unittest.main()
