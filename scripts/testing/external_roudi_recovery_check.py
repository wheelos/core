#!/usr/bin/env python3
"""Verify external RouDi SIGKILL recovery with fresh Iceoryx clients.

Iceoryx 2.95.4 PoshRuntime is a process-lifetime singleton without in-process
reconnect; the supported HA model is an externally supervised RouDi daemon
(CYBER_ICEORYX_START_ROUDI=0) and restarted client processes.
"""

import argparse
import json
import os
from pathlib import Path
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import uuid


def parse_kv(path: Path) -> dict[str, str]:
    data: dict[str, str] = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        if "=" in line:
            k, v = line.split("=", 1)
            data[k.strip()] = v.strip()
    return data


def wait_for(path: Path, timeout_s: float) -> bool:
    deadline = time.monotonic() + timeout_s
    while time.monotonic() < deadline:
        if path.exists() and path.stat().st_size > 0:
            return True
        time.sleep(0.05)
    return False


def run_pod_round(
    pub_bin: Path,
    sub_bin: Path,
    tmpdir: Path,
    env: dict[str, str],
    tag: str,
) -> dict[str, object]:
    sub_ready = tmpdir / f"{tag}_sub.ready"
    sub_warm = tmpdir / f"{tag}_sub.warm"
    pub_ready = tmpdir / f"{tag}_pub.ready"
    meas_start = tmpdir / f"{tag}_start.kv"
    sub_kv = tmpdir / f"{tag}_sub.kv"
    pub_kv = tmpdir / f"{tag}_pub.kv"
    sub_lat = tmpdir / f"{tag}_sub.lat"
    channel = f"ext_roudi_{tag}"

    sub = subprocess.Popen(
        [
            str(sub_bin),
            "--worker_mode=benchmark",
            "--coverage=inter_process",
            "--message_type=pod",
            "--transport_mode=iceoryx",
            f"--channel={channel}",
            f"--node_name=sub_{tag}",
            "--publishers=1",
            "--subscriber_index=0",
            "--duration_s=1",
            "--readiness_timeout_s=15",
            f"--endpoint_ready_path={sub_ready}",
            f"--warmup_ready_path={sub_warm}",
            f"--measurement_start_path={meas_start}",
            "--cooldown_wait_ms=200",
            f"--result_path={sub_kv}",
            f"--latency_dump_path={sub_lat}",
            "--cpu=0",
        ],
        env=env,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    pub = subprocess.Popen(
        [
            str(pub_bin),
            "--worker_mode=benchmark",
            "--coverage=inter_process",
            "--message_type=pod",
            "--transport_mode=iceoryx",
            f"--channel={channel}",
            f"--node_name=pub_{tag}",
            "--publisher_index=0",
            "--frequency_hz=100",
            "--payload_bytes=65536",
            "--duration_s=1",
            "--readiness_timeout_s=15",
            f"--endpoint_ready_path={pub_ready}",
            f"--measurement_start_path={meas_start}",
            "--cooldown_wait_ms=200",
            "--message_pool_depth=16",
            "--publisher_history_capacity=1",
            f"--result_path={pub_kv}",
            "--cpu=0",
        ],
        env=env,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    try:
        if not (wait_for(sub_ready, 15) and wait_for(pub_ready, 15)):
            raise RuntimeError(f"{tag}: endpoint readiness timed out")
        if not wait_for(sub_warm, 15):
            raise RuntimeError(f"{tag}: warmup timed out")
        start_ns = time.clock_gettime_ns(time.CLOCK_MONOTONIC_RAW) + 300_000_000
        meas_start.write_text(f"measurement_start_ns={start_ns}\n", encoding="utf-8")
        if pub.wait(timeout=20) != 0 or sub.wait(timeout=20) != 0:
            raise RuntimeError(f"{tag}: client exited non-zero ({pub.returncode}/{sub.returncode})")
        pr = parse_kv(pub_kv)
        sr = parse_kv(sub_kv)
        sent = int(pr.get("measured_sent_messages", "0"))
        recv = int(sr.get("measured_received_messages", "0"))
        borrowed = int(sr.get("zero_copy_borrowed_messages", "0"))
        copies = int(sr.get("zero_copy_copy_count", "-1"))
        ok = (
            sent > 0
            and recv == sent
            and borrowed >= recv
            and copies == 0
            and pr.get("transport_mode") == "iceoryx"
            and sr.get("transport_mode") == "iceoryx"
        )
        return {
            "round": tag,
            "success": ok,
            "sent": sent,
            "received": recv,
            "borrowed": borrowed,
            "copies": copies,
        }
    finally:
        for proc in (pub, sub):
            if proc.poll() is None:
                proc.kill()
                proc.wait(timeout=5)


def start_roudi(roudi_bin: Path, tmpdir: Path, tag: str) -> subprocess.Popen[bytes]:
    ready = tmpdir / f"roudi_{tag}.ready"
    result = tmpdir / f"roudi_{tag}.result"
    proc = subprocess.Popen(
        [
            str(roudi_bin),
            f"--ready_path={ready}",
            f"--result_path={result}",
            "--chunk_size=8388608",
            "--chunk_count=12",
        ],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    if not wait_for(ready, 15):
        proc.kill()
        raise RuntimeError(f"roudi_{tag} did not become ready")
    return proc


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output-json", default="")
    args = parser.parse_args()

    repo_root = Path(__file__).resolve().parents[2]
    roudi_bin = repo_root / "bazel-bin/tests/perf_test/benchmark_roudi"
    pub_bin = repo_root / "bazel-bin/tests/perf_test/benchmark_pub"
    sub_bin = repo_root / "bazel-bin/tests/perf_test/benchmark_sub"
    for p in (roudi_bin, pub_bin, sub_bin):
        if not p.exists():
            print(f"Missing binary: {p}", file=sys.stderr)
            return 2

    tmpdir = Path(tempfile.mkdtemp(prefix="ext_roudi_"))
    env = {
        **os.environ,
        "WHEELOS_RUNTIME_ROOT": str(repo_root / "cyber"),
        "CYBER_ICEORYX_START_ROUDI": "0",
        "GLOG_log_dir": str(tmpdir),
    }
    roudi = None
    try:
        tag = uuid.uuid4().hex[:6]
        roudi = start_roudi(roudi_bin, tmpdir, f"before_{tag}")
        before = run_pod_round(pub_bin, sub_bin, tmpdir, env, f"before_{tag}")

        # Simulate external RouDi crash via SIGKILL.
        roudi_pid = roudi.pid
        os.kill(roudi_pid, signal.SIGKILL)
        roudi.wait(timeout=10)
        roudi = None
        time.sleep(0.2)

        # Restart fresh external RouDi and fresh clients.
        roudi = start_roudi(roudi_bin, tmpdir, f"after_{tag}")
        after = run_pod_round(pub_bin, sub_bin, tmpdir, env, f"after_{tag}")

        roudi.terminate()
        roudi.wait(timeout=10)
        roudi = None

        ok = bool(before["success"] and after["success"])
        report = {
            "success": ok,
            "killed_roudi_pid": roudi_pid,
            "before_sigkill": before,
            "after_restart": after,
        }
        out = json.dumps(report, indent=2)
        print(out)
        if args.output_json:
            Path(args.output_json).write_text(out + "\n", encoding="utf-8")
        return 0 if ok else 1
    finally:
        if roudi is not None and roudi.poll() is None:
            roudi.kill()
            roudi.wait(timeout=5)
        shutil.rmtree(tmpdir, ignore_errors=True)


if __name__ == "__main__":
    raise SystemExit(main())
