#!/usr/bin/env python3

from __future__ import annotations

import os
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path


def repo_root() -> Path:
    test_srcdir = os.environ.get("TEST_SRCDIR")
    test_workspace = os.environ.get("TEST_WORKSPACE")
    if test_srcdir and test_workspace:
        return Path(test_srcdir) / test_workspace
    return Path(__file__).resolve().parents[2]


def example_env(root: Path, log_dir: Path, domain_id: int) -> dict[str, str]:
    env = os.environ.copy()
    path_entries = [str(root), *sys.path]
    existing_pythonpath = env.get("PYTHONPATH")
    if existing_pythonpath:
        path_entries.append(existing_pythonpath)
    env["PYTHONPATH"] = os.pathsep.join(path_entries)
    env.pop("WHEELOS_RUNTIME_ROOT", None)
    env.pop("CYBER_PATH", None)
    env.pop("APOLLO_ROOT_DIR", None)
    env["CYBER_DOMAIN_ID"] = str(domain_id)
    env["CYBER_IP"] = "127.0.0.1"
    env["GLOG_log_dir"] = str(log_dir)
    env["GLOG_alsologtostderr"] = "0"
    env["GLOG_colorlogtostderr"] = "1"
    env["GLOG_minloglevel"] = "0"
    env["TERMINFO"] = "/lib/terminfo/"
    env["sysmo_start"] = "0"
    env["PYTHONUNBUFFERED"] = "1"
    return env


def run_ok(
    root: Path,
    relative_script: str,
    log_dir: Path,
    domain_id: int,
    *args: str,
    timeout_s: int = 30,
    expected: tuple[str, ...] = (),
) -> str:
    script = root / relative_script
    result = subprocess.run(
        [sys.executable, str(script), *args],
        cwd=root,
        env=example_env(root, log_dir, domain_id),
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
    output = result.stdout + result.stderr
    for marker in expected:
        if marker not in output:
            raise AssertionError(
                f"{relative_script} missing expected text {marker!r}\n"
                f"stdout:\n{result.stdout}\n"
                f"stderr:\n{result.stderr}"
            )
    return output


def run_pair_and_assert(
    root: Path,
    first_script: str,
    second_script: str,
    log_dir: Path,
    domain_id: int,
    expected: str,
    check_second: bool = True,
    timeout_s: int = 25,
) -> None:
    env = example_env(root, log_dir, domain_id)
    procs: list[tuple[str, subprocess.Popen[str], tempfile.TemporaryFile[str]]] = []
    try:
        for rel in (first_script, second_script):
            log = tempfile.TemporaryFile(mode="w+")
            proc = subprocess.Popen(
                [sys.executable, str(root / rel)],
                cwd=root,
                env=env,
                stdout=log,
                stderr=subprocess.STDOUT,
            )
            procs.append((rel, proc, log))
        target_name, target_proc, target_log = procs[1 if check_second else 0]
        deadline = time.monotonic() + timeout_s
        while time.monotonic() < deadline:
            target_log.seek(0)
            output = target_log.read()
            if expected in output:
                return
            if any(p.poll() is not None for _, p, _ in procs):
                break
            time.sleep(0.1)
        details = []
        for name, proc, log in procs:
            log.seek(0)
            details.append(f"--- {name} exit={proc.poll()} ---\n{log.read()}")
        raise AssertionError(
            f"Missing {expected!r} in {target_name} output\n" + "\n".join(details)
        )
    finally:
        for _, proc, _ in reversed(procs):
            if proc.poll() is None:
                proc.send_signal(signal.SIGINT)
        failures = []
        for name, proc, log in reversed(procs):
            try:
                rc = proc.wait(timeout=15)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()
                rc = "timeout"
            if rc != 0:
                log.seek(0)
                failures.append(f"{name} exit={rc}:\n{log.read()}")
        for _, _, log in procs:
            log.close()
        if failures:
            raise AssertionError("\n".join(failures))


def main() -> None:
    root = repo_root()
    base_domain = 40 + os.getpid() % 160
    with tempfile.TemporaryDirectory(
        prefix="pycyber-examples-log-",
        dir=os.environ.get("TEST_TMPDIR"),
    ) as log_dir_name:
        log_dir = Path(log_dir_name)
        src_record = log_dir / "source.record"
        dst_record = log_dir / "translated.record"

        run_ok(
            root,
            "examples/pycyber/time.py",
            log_dir,
            base_domain,
            expected=("test time", "test duration", "test rate"),
        )
        run_ok(
            root, "examples/pycyber/record.py", log_dir, base_domain, str(src_record)
        )
        run_ok(
            root,
            "examples/pycyber/record_trans.py",
            log_dir,
            base_domain,
            str(src_record),
            str(dst_record),
            expected=("Message count: 4", "Channel count: 2"),
        )
        if not dst_record.is_file():
            raise AssertionError(f"Missing translated record: {dst_record}")
        run_ok(
            root,
            "examples/pycyber/record_channel_info.py",
            log_dir,
            base_domain,
            str(dst_record),
            expected=(
                "record message_number: 4",
                "channel count: 2",
                "Channel: simplemsg_channel, count: 2",
                "Channel: chatter_a, count: 2",
            ),
        )
        run_ok(
            root,
            "examples/pycyber/timer.py",
            log_dir,
            base_domain,
            expected=("cb fun is called: 0", "test set_option"),
        )
        run_ok(
            root,
            "examples/pycyber/parameter.py",
            log_dir,
            base_domain,
            expected=("clt param lst len is  3", "srv param lst len is  3"),
        )

        run_pair_and_assert(
            root,
            "examples/pycyber/listener.py",
            "examples/pycyber/talker.py",
            log_dir,
            base_domain + 1,
            "I am python talker.",
            check_second=False,
        )
        run_pair_and_assert(
            root,
            "examples/pycyber/service.py",
            "examples/pycyber/client.py",
            log_dir,
            base_domain + 2,
            "svr: Hello client!",
            check_second=True,
        )


if __name__ == "__main__":
    main()
