#!/usr/bin/env python3
# Copyright 2026 WheelOS All Rights Reserved.
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

"""Lightweight runtime diagnostics CLI for WheelOS Cyber RT."""

import argparse
from dataclasses import asdict, dataclass
import ipaddress
import json
import os
import platform
import shutil
import sys
import time
from typing import Dict, List, Mapping, Optional

PASS = "PASS"
WARN = "WARN"
FAIL = "FAIL"

_VALID_CHECKS = ("env", "ipc", "net", "disk")
_GIB = 1024 ** 3


@dataclass(frozen=True)
class CheckResult:
    name: str
    status: str
    detail: str
    hint: str = ""


def _read_text(path: str) -> Optional[str]:
    try:
        with open(path, "r", encoding="utf-8") as handle:
            return handle.read()
    except OSError:
        return None


def _parse_int(raw: str) -> Optional[int]:
    try:
        return int(raw.strip(), 10)
    except ValueError:
        return None


def _is_valid_ipv4(value: str) -> bool:
    try:
        ipaddress.IPv4Address(value)
        return True
    except ipaddress.AddressValueError:
        return False


def check_env(env: Optional[Mapping[str, str]] = None) -> List[CheckResult]:
    environ = os.environ if env is None else env
    results: List[CheckResult] = []

    runtime_root = environ.get("WHEELOS_RUNTIME_ROOT")
    if runtime_root is None:
        results.append(
            CheckResult(
                "env.runtime_root",
                PASS,
                "WHEELOS_RUNTIME_ROOT unset (non-packaged mode)",
            )
        )
    else:
        mainboard = os.path.join(runtime_root, "bin", "mainboard")
        if os.path.isfile(mainboard) and os.access(mainboard, os.X_OK):
            results.append(CheckResult("env.runtime_root", PASS, runtime_root))
        else:
            results.append(
                CheckResult(
                    "env.runtime_root",
                    FAIL,
                    f"invalid runtime root: {runtime_root}",
                    "source a valid runtime bin/setup.bash",
                )
            )

    domain_raw = environ.get("CYBER_DOMAIN_ID")
    if domain_raw is None:
        results.append(CheckResult("env.domain_id", PASS, "default"))
    else:
        domain = _parse_int(domain_raw)
        if domain is not None and 0 <= domain <= 232:
            results.append(CheckResult("env.domain_id", PASS, str(domain)))
        else:
            results.append(
                CheckResult(
                    "env.domain_id",
                    FAIL,
                    f"invalid CYBER_DOMAIN_ID: {domain_raw!r}",
                    "use an integer in [0, 232]",
                )
            )

    if "CYBER_IP" in environ:
        cyber_ip = environ["CYBER_IP"].strip()
        if cyber_ip and _is_valid_ipv4(cyber_ip):
            results.append(CheckResult("env.cyber_ip", PASS, cyber_ip))
        else:
            results.append(
                CheckResult(
                    "env.cyber_ip",
                    FAIL,
                    f"invalid CYBER_IP: {environ['CYBER_IP']!r}",
                    "set CYBER_IP to a valid IPv4 address or unset it",
                )
            )

    if "CYBER_RTPS_PEERS" in environ:
        tokens = [t.strip() for t in environ["CYBER_RTPS_PEERS"].split(",") if t.strip()]
        bad = [t for t in tokens if not _is_valid_ipv4(t)]
        if bad:
            results.append(
                CheckResult(
                    "env.rtps_peers",
                    FAIL,
                    f"invalid IPv4 entries in CYBER_RTPS_PEERS: {', '.join(bad)}",
                    "use comma-separated IPv4 addresses",
                )
            )
        else:
            results.append(
                CheckResult(
                    "env.rtps_peers",
                    PASS,
                    f"{len(tokens)} peer(s)",
                )
            )

    buf_raw = environ.get("CYBER_RTPS_SOCKET_BUFFER_BYTES")
    if buf_raw is not None:
        buf_bytes = _parse_int(buf_raw)
        if buf_bytes is not None and buf_bytes >= 0:
            results.append(
                CheckResult("env.rtps_socket_buffer", PASS, f"{buf_bytes} B")
            )
        else:
            results.append(
                CheckResult(
                    "env.rtps_socket_buffer",
                    FAIL,
                    f"invalid CYBER_RTPS_SOCKET_BUFFER_BYTES: {buf_raw!r}",
                    "use a non-negative integer",
                )
            )

    chunk_size_raw = environ.get("CYBER_ICEORYX_MEMPOOL_CHUNK_SIZE")
    chunk_count_raw = environ.get("CYBER_ICEORYX_MEMPOOL_CHUNK_COUNT")
    if chunk_size_raw is not None or chunk_count_raw is not None:
        cs = _parse_int(chunk_size_raw) if chunk_size_raw is not None else 1
        cc = _parse_int(chunk_count_raw) if chunk_count_raw is not None else 1
        if cs is not None and cs > 0 and cc is not None and cc > 0:
            results.append(
                CheckResult(
                    "env.iceoryx_mempool",
                    PASS,
                    f"chunk_size={chunk_size_raw or 'default'} count={chunk_count_raw or 'default'}",
                )
            )
        else:
            results.append(
                CheckResult(
                    "env.iceoryx_mempool",
                    FAIL,
                    f"invalid mempool config: size={chunk_size_raw!r} count={chunk_count_raw!r}",
                    "use positive integers",
                )
            )

    return results


def _check_kernel_io_uring(release: str) -> CheckResult:
    parts = release.split(".")
    try:
        major = int(parts[0])
        minor = int(parts[1].split("-")[0])
    except (IndexError, ValueError):
        return CheckResult("ipc.io_uring", WARN, f"unknown kernel release: {release}")
    if (major, minor) >= (5, 1):
        return CheckResult("ipc.io_uring", PASS, f"kernel {release}")
    return CheckResult(
        "ipc.io_uring",
        WARN,
        f"kernel {release} < 5.1",
        "RecordFileReader will fall back to synchronous pread",
    )


def check_ipc(
    env: Optional[Mapping[str, str]] = None, shm_path: str = "/dev/shm"
) -> List[CheckResult]:
    environ = os.environ if env is None else env
    results: List[CheckResult] = []

    if not os.path.isdir(shm_path):
        results.append(
            CheckResult(
                "ipc.shm",
                FAIL,
                f"{shm_path} does not exist",
                "mount tmpfs on /dev/shm for SHM/Iceoryx transport",
            )
        )
    elif not os.access(shm_path, os.W_OK | os.X_OK):
        results.append(
            CheckResult(
                "ipc.shm",
                FAIL,
                f"{shm_path} is not writable",
                "check directory permissions and container shm mount",
            )
        )
    else:
        usage = shutil.disk_usage(shm_path)
        pct = (usage.used * 100.0 / usage.total) if usage.total > 0 else 0.0
        free_mb = usage.free / (1024 * 1024)
        detail = f"{pct:.1f}% used ({free_mb:.0f} MiB free)"
        if pct >= 95.0:
            results.append(
                CheckResult(
                    "ipc.shm",
                    FAIL,
                    detail,
                    "free /dev/shm or increase container --shm-size",
                )
            )
        elif pct >= 80.0:
            results.append(
                CheckResult(
                    "ipc.shm",
                    WARN,
                    detail,
                    "consider increasing --shm-size before large sensor runs",
                )
            )
        else:
            results.append(CheckResult("ipc.shm", PASS, detail))

    lock_path = environ.get("CYBER_ICEORYX_ROUDI_LOCK")
    if lock_path:
        parent = os.path.dirname(lock_path) or "."
        if os.path.isdir(parent) and os.access(parent, os.W_OK):
            results.append(CheckResult("ipc.roudi_lock", PASS, lock_path))
        else:
            results.append(
                CheckResult(
                    "ipc.roudi_lock",
                    FAIL,
                    f"lock parent not writable: {parent}",
                    "set CYBER_ICEORYX_ROUDI_LOCK to a writable path",
                )
            )

    results.append(_check_kernel_io_uring(platform.release()))
    return results


def check_net(env: Optional[Mapping[str, str]] = None) -> List[CheckResult]:
    environ = os.environ if env is None else env
    results: List[CheckResult] = []

    dev_text = _read_text("/proc/net/dev")
    if dev_text is None:
        results.append(
            CheckResult("net.loopback", WARN, "cannot read /proc/net/dev")
        )
    else:
        ifaces = []
        for line in dev_text.splitlines()[2:]:
            if ":" in line:
                ifaces.append(line.split(":", 1)[0].strip())
        if "lo" in ifaces:
            results.append(
                CheckResult("net.loopback", PASS, f"lo present ({len(ifaces)} ifaces)")
            )
        else:
            results.append(
                CheckResult(
                    "net.loopback",
                    FAIL,
                    "loopback interface 'lo' not found",
                    "ensure loopback interface is up for local RTPS/SHM discovery",
                )
            )

    requested_raw = environ.get("CYBER_RTPS_SOCKET_BUFFER_BYTES")
    requested = _parse_int(requested_raw) if requested_raw is not None else None
    for key, sysctl_path in (
        ("net.rmem_max", "/proc/sys/net/core/rmem_max"),
        ("net.wmem_max", "/proc/sys/net/core/wmem_max"),
    ):
        raw = _read_text(sysctl_path)
        actual = _parse_int(raw) if raw is not None else None
        if actual is None:
            results.append(CheckResult(key, WARN, f"cannot read {sysctl_path}"))
        elif requested is not None and requested > actual:
            results.append(
                CheckResult(
                    key,
                    WARN,
                    f"kernel max {actual} B < requested {requested} B",
                    f"raise via sysctl -w {key}={requested}",
                )
            )
        else:
            results.append(CheckResult(key, PASS, f"{actual} B"))

    return results


def check_disk(record_dir: Optional[str] = None) -> List[CheckResult]:
    target = record_dir or os.getcwd()
    if not os.path.isdir(target):
        return [
            CheckResult(
                "disk.record_dir",
                FAIL,
                f"directory does not exist: {target}",
                "create the directory or pass an existing --record-dir",
            )
        ]
    usage = shutil.disk_usage(target)
    free_gib = usage.free / _GIB
    detail = f"{free_gib:.2f} GiB free at {target}"
    if free_gib < 1.0:
        return [
            CheckResult(
                "disk.record_dir",
                FAIL,
                detail,
                "free disk space before recording",
            )
        ]
    if free_gib < 5.0:
        return [
            CheckResult(
                "disk.record_dir",
                WARN,
                detail,
                "low disk headroom for sustained high-rate recording",
            )
        ]
    return [CheckResult("disk.record_dir", PASS, detail)]


def check_topology(timeout_sec: float = 2.0, settle_sec: float = 0.3) -> List[CheckResult]:
    # Lazy import so default offline diagnostics never touch DDS or pycyber.
    from pycyber import cyber

    cyber.init()
    try:
        deadline = time.monotonic() + timeout_sec
        last_snapshot = ((), (), ())
        last_change = time.monotonic()
        while time.monotonic() < deadline:
            nodes = tuple(sorted(cyber.NodeUtils.get_nodes(0)))
            channels = tuple(sorted(cyber.ChannelUtils.get_channels(0)))
            services = tuple(sorted(cyber.ServiceUtils.get_services(0)))
            snapshot = (nodes, channels, services)
            now = time.monotonic()
            if snapshot != last_snapshot:
                last_snapshot = snapshot
                last_change = now
            elif any(snapshot) and (now - last_change) >= settle_sec:
                break
            time.sleep(0.05)
        nodes, channels, services = last_snapshot
        results = [
            CheckResult(
                "topology.discovery",
                PASS,
                f"{len(nodes)} nodes, {len(channels)} channels, {len(services)} services",
            )
        ]
        dupes = sorted({n for n in nodes if nodes.count(n) > 1})
        if dupes:
            results.append(
                CheckResult(
                    "topology.duplicate_nodes",
                    WARN,
                    f"duplicate node names: {', '.join(dupes)}",
                    "node names must be unique across the domain",
                )
            )
        return results
    finally:
        cyber.shutdown()


def _summarize(results: List[CheckResult]) -> Dict[str, int]:
    summary = {"pass": 0, "warn": 0, "fail": 0}
    for r in results:
        summary[r.status.lower()] += 1
    return summary


def _overall_status(summary: Dict[str, int]) -> str:
    if summary["fail"] > 0:
        return "fail"
    if summary["warn"] > 0:
        return "warn"
    return "ok"


def _render_text(results: List[CheckResult], summary: Dict[str, int]) -> str:
    lines = []
    for r in results:
        line = f"[{r.status}] {r.name}: {r.detail}"
        if r.hint and r.status != PASS:
            line += f" (hint: {r.hint})"
        lines.append(line)
    lines.append(
        f"Summary: {summary['pass']} passed, {summary['warn']} warnings, {summary['fail']} failed"
    )
    return "\n".join(lines)


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(
        prog="cyber_diag",
        description="Lightweight runtime diagnostics for WheelOS Cyber RT.",
    )
    parser.add_argument(
        "--check",
        default=",".join(_VALID_CHECKS),
        help="comma-separated checks to run (default: env,ipc,net,disk)",
    )
    parser.add_argument(
        "--record-dir",
        default=None,
        help="directory checked for recording free disk space (default: cwd)",
    )
    parser.add_argument(
        "--topology",
        action="store_true",
        help="opt-in live discovery check (starts a temporary Cyber RT node)",
    )
    parser.add_argument(
        "--json",
        action="store_true",
        help="emit machine-readable JSON output",
    )
    parser.add_argument(
        "--strict",
        action="store_true",
        help="exit non-zero on warnings as well as failures",
    )
    args = parser.parse_args(argv)

    selected = [c.strip() for c in args.check.split(",") if c.strip()]
    unknown = [c for c in selected if c not in _VALID_CHECKS]
    if unknown:
        print(
            f"cyber_diag: unknown check(s): {', '.join(unknown)} "
            f"(valid: {', '.join(_VALID_CHECKS)})",
            file=sys.stderr,
        )
        return 2

    results: List[CheckResult] = []
    if "env" in selected:
        results.extend(check_env())
    if "ipc" in selected:
        results.extend(check_ipc())
    if "net" in selected:
        results.extend(check_net())
    if "disk" in selected:
        results.extend(check_disk(args.record_dir))
    if args.topology:
        results.extend(check_topology())

    summary = _summarize(results)
    status = _overall_status(summary)
    if args.json:
        print(
            json.dumps(
                {
                    "status": status,
                    "summary": summary,
                    "checks": [asdict(r) for r in results],
                },
                indent=2,
            )
        )
    else:
        print(_render_text(results, summary))

    if summary["fail"] > 0 or (args.strict and summary["warn"] > 0):
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
