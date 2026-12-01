#!/usr/bin/env python3

from __future__ import annotations

import os
import subprocess
import sys
import tempfile
from pathlib import Path


def repo_root() -> Path:
    test_srcdir = os.environ.get("TEST_SRCDIR")
    test_workspace = os.environ.get("TEST_WORKSPACE")
    if test_srcdir and test_workspace:
        return Path(test_srcdir) / test_workspace
    return Path(__file__).resolve().parents[5]


def example_env(root: Path, log_dir: Path) -> dict[str, str]:
    env = os.environ.copy()
    path_entries = [str(root), *sys.path]
    existing_pythonpath = env.get("PYTHONPATH")
    if existing_pythonpath:
        path_entries.append(existing_pythonpath)
    env["PYTHONPATH"] = os.pathsep.join(path_entries)
    env.pop("WHEELOS_RUNTIME_ROOT", None)
    env.pop("CYBER_PATH", None)
    env.pop("APOLLO_ROOT_DIR", None)
    env["CYBER_DOMAIN_ID"] = "80"
    env["CYBER_IP"] = "127.0.0.1"
    env["GLOG_log_dir"] = str(log_dir)
    env["GLOG_alsologtostderr"] = "0"
    env["GLOG_colorlogtostderr"] = "1"
    env["GLOG_minloglevel"] = "0"
    env["TERMINFO"] = "/lib/terminfo/"
    env["sysmo_start"] = "0"
    return env


def run_ok(root: Path, relative_script: str, log_dir: Path, timeout_s: int = 30) -> None:
    script = root / relative_script
    result = subprocess.run(
        [sys.executable, str(script)],
        cwd=root,
        env=example_env(root, log_dir),
        text=True,
        capture_output=True,
        timeout=timeout_s,
        check=False,
    )
    if result.returncode != 0:
        raise AssertionError(
            f"{relative_script} failed with exit code {result.returncode}\n"
            f"stdout:\n{result.stdout}\n"
            f"stderr:\n{result.stderr}"
        )


def run_until_timeout(
    root: Path, relative_script: str, log_dir: Path, timeout_s: int = 5
) -> None:
    script = root / relative_script
    try:
        result = subprocess.run(
            [sys.executable, str(script)],
            cwd=root,
            env=example_env(root, log_dir),
            text=True,
            capture_output=True,
            timeout=timeout_s,
            check=False,
        )
    except subprocess.TimeoutExpired:
        return
    raise AssertionError(
        f"{relative_script} exited early with code {result.returncode}\n"
        f"stdout:\n{result.stdout}\n"
        f"stderr:\n{result.stderr}"
    )


def main() -> None:
    root = repo_root()
    with tempfile.TemporaryDirectory(
        prefix="pycyber-examples-log-",
        dir=os.environ.get("TEST_TMPDIR"),
    ) as log_dir_name:
        log_dir = Path(log_dir_name)
        for script in [
            "cyber/python/cyber_py3/examples/time.py",
            "cyber/python/cyber_py3/examples/record.py",
            "cyber/python/cyber_py3/examples/timer.py",
            "cyber/python/cyber_py3/examples/parameter.py",
        ]:
            run_ok(root, script, log_dir)

        for script in [
            "cyber/python/cyber_py3/examples/talker.py",
            "cyber/python/cyber_py3/examples/listener.py",
            "cyber/python/cyber_py3/examples/service.py",
            "cyber/python/cyber_py3/examples/client.py",
        ]:
            run_until_timeout(root, script, log_dir)


if __name__ == "__main__":
    main()
