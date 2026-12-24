#!/usr/bin/env python3
"""Run real multi-container isolated-network RTPS pub/sub scenarios."""

import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time
import uuid


def parse_kv(path: Path) -> dict[str, str]:
    data: dict[str, str] = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        if "=" in line:
            key, val = line.split("=", 1)
            data[key.strip()] = val.strip()
    return data


def read_sysctl(path: str) -> str:
    try:
        return Path(path).read_text(encoding="utf-8").strip()
    except OSError:
        return "unknown"


def parse_udp_snmp(path: Path) -> dict[str, int]:
    if not path.exists():
        return {}
    lines = [ln.strip() for ln in path.read_text(encoding="utf-8").splitlines()]
    for i, line in enumerate(lines):
        if line.startswith("Udp:") and i + 1 < len(lines) and lines[i + 1].startswith("Udp:"):
            keys = line.split()[1:]
            vals = lines[i + 1].split()[1:]
            return {k: int(v) for k, v in zip(keys, vals) if v.isdigit()}
    return {}


def snmp_delta(before: Path, after: Path) -> dict[str, int]:
    b = parse_udp_snmp(before)
    a = parse_udp_snmp(after)
    return {
        k: a.get(k, 0) - b.get(k, 0)
        for k in ("InErrors", "RcvbufErrors", "SndbufErrors")
        if k in a or k in b
    }


def run(cmd: list[str], check: bool = True) -> subprocess.CompletedProcess[str]:
    return subprocess.run(cmd, text=True, capture_output=True, check=check)


def wait_for_files(paths: list[Path], timeout_s: float) -> bool:
    deadline = time.monotonic() + timeout_s
    while time.monotonic() < deadline:
        if all(p.exists() and p.stat().st_size > 0 for p in paths):
            return True
        time.sleep(0.1)
    return False


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--image",
        default="registry.cn-hangzhou.aliyuncs.com/wheelos/core:test-x86_64-22.04-cpu",
    )
    parser.add_argument("--scenario", default="custom")
    parser.add_argument("--message-type", choices=["protobuf", "pod"], default="protobuf")
    parser.add_argument("--publishers", type=int, default=1)
    parser.add_argument("--subscribers", type=int, default=1)
    parser.add_argument("--payload-bytes", type=int, default=1024)
    parser.add_argument("--frequency-hz", type=int, default=100)
    parser.add_argument("--duration-s", type=int, default=2)
    parser.add_argument("--readiness-timeout-s", type=int, default=20)
    parser.add_argument("--domain-id", type=int, default=181)
    parser.add_argument("--max-loss-rate", type=float, default=0.01)
    parser.add_argument("--min-rate-ratio", type=float, default=0.95)
    parser.add_argument("--omit-peers", action="store_true")
    parser.add_argument("--multicast", action="store_true")
    parser.add_argument("--async-publish", action="store_true")
    parser.add_argument("--socket-buffer-bytes", type=int, default=0)
    parser.add_argument("--sequence-capacity", type=int, default=0)
    parser.add_argument("--disconnect-s", type=float, default=0.0)
    parser.add_argument("--netem", default="")
    parser.add_argument("--rtt", action="store_true")
    parser.add_argument("--rtt-samples", type=int, default=50)
    parser.add_argument("--expect-discovery-fail", action="store_true")
    parser.add_argument("--output-json", default="")
    args = parser.parse_args()
    seq_capacity = args.sequence_capacity or (250000 if args.frequency_hz == 0 else 50000)

    repo_root = Path(__file__).resolve().parents[2]
    pub_bin = repo_root / "bazel-bin/tests/perf_test/benchmark_pub"
    sub_bin = repo_root / "bazel-bin/tests/perf_test/benchmark_sub"
    if not pub_bin.exists() or not sub_bin.exists():
        print("Missing prebuilt benchmark_pub/benchmark_sub", file=sys.stderr)
        return 2

    bazel_cache = Path.home() / ".cache/bazel"
    tag = uuid.uuid4().hex[:8]
    network = f"wheelos_rtps_{tag}"
    tmpdir = Path(tempfile.mkdtemp(prefix=f"wheelos_rtps_{tag}_"))
    os.chmod(tmpdir, 0o777)

    uid_gid = f"{os.getuid()}:{os.getgid()}"
    base_mounts = [
        "-v", "/etc/passwd:/etc/passwd:ro",
        "-v", "/etc/group:/etc/group:ro",
        "-v", f"{repo_root}:{repo_root}:ro",
        "-v", f"{bazel_cache}:{bazel_cache}:ro",
        "-v", f"{tmpdir}:{tmpdir}",
        "-w", str(repo_root),
        "-e", f"HOME={os.environ.get('HOME', '/tmp')}",
        "-e", f"USER={os.environ.get('USER', 'tester')}",
        "-e", f"WHEELOS_RUNTIME_ROOT={repo_root}/cyber",
        "-e", f"CYBER_DOMAIN_ID={args.domain_id}",
        "-e", f"GLOG_log_dir={tmpdir}",
    ]

    octet = 100 + (int(tag[:2], 16) % 100)
    subnet = f"172.30.{octet}.0/24"
    sub_ips = [f"172.30.{octet}.{10 + i}" for i in range(args.subscribers)]
    pub_ips = [f"172.30.{octet}.{30 + i}" for i in range(args.publishers)]
    peers = ",".join(sub_ips + pub_ips)
    container_names: list[str] = []
    channel = f"cross_host_rtps_{tag}"
    rmem_max = read_sysctl("/proc/sys/net/core/rmem_max")
    wmem_max = read_sysctl("/proc/sys/net/core/wmem_max")

    try:
        run([
            "docker", "network", "create", "--driver", "bridge",
            f"--subnet={subnet}", network,
        ])

        if args.rtt:
            port = 23456
            sub_name = f"wheelos_rtt_srv_{tag}"
            pub_name = f"wheelos_rtt_cli_{tag}"
            container_names.extend([sub_name, pub_name])
            srv_code = (
                "import socket; s=socket.socket(socket.AF_INET,socket.SOCK_DGRAM); "
                f"s.bind(('0.0.0.0',{port})); "
                "[(s.sendto(d,a)) for d,a in iter(lambda: s.recvfrom(65536), None)]"
            )
            cli_code = (
                "import json,socket,time; "
                "s=socket.socket(socket.AF_INET,socket.SOCK_DGRAM); s.settimeout(2.0); "
                f"payload=b'p'*{args.payload_bytes}; addr=('{sub_ips[0]}',{port}); vals=[]; "
                f"\nfor _ in range({args.rtt_samples}):\n"
                " t0=time.clock_gettime_ns(time.CLOCK_MONOTONIC_RAW); s.sendto(payload,addr); "
                " d,_=s.recvfrom(65536); assert len(d)==len(payload); "
                " vals.append((time.clock_gettime_ns(time.CLOCK_MONOTONIC_RAW)-t0)/1e6)\n"
                "vals.sort(); n=len(vals); "
                "print(json.dumps({'samples':n,'min_ms':round(vals[0],3),"
                "'p50_ms':round(vals[n//2],3),'p95_ms':round(vals[int(n*0.95)],3),"
                "'p99_ms':round(vals[min(n-1,int(n*0.99))],3),'max_ms':round(vals[-1],3),"
                "'one_way_est_p50_ms':round(vals[n//2]/2,3),'one_way_est_p99_ms':round(vals[min(n-1,int(n*0.99))]/2,3)}))"
            )
            run([
                "docker", "run", "-d", "--rm", "--name", sub_name,
                "--user", uid_gid, "--network", network, "--ip", sub_ips[0],
                args.image, "python3", "-c", srv_code,
            ])
            time.sleep(0.3)
            res = run([
                "docker", "run", "--rm", "--name", pub_name,
                "--user", uid_gid, "--network", network, "--ip", pub_ips[0],
                args.image, "python3", "-c", cli_code,
            ])
            rtt_data = json.loads(res.stdout.strip())
            report = {
                "scenario": args.scenario,
                "mode": "udp_echo_rtt",
                "success": rtt_data["samples"] == args.rtt_samples,
                "environment": {
                    "network": network,
                    "pub_ip": pub_ips[0],
                    "sub_ip": sub_ips[0],
                    "rmem_max": rmem_max,
                    "wmem_max": wmem_max,
                },
                "payload_bytes": args.payload_bytes,
                "rtt": rtt_data,
            }
            out = json.dumps(report, indent=2)
            print(out)
            if args.output_json:
                Path(args.output_json).write_text(out + "\n", encoding="utf-8")
            return 0 if report["success"] else 1

        netem_status = "disabled"
        if args.netem:
            tc_check = run(["docker", "run", "--rm", "--user", uid_gid, args.image, "sh", "-c", "command -v tc"], check=False)
            netem_status = "requested" if tc_check.returncode == 0 else "skipped_tc_unavailable"

        meas_start = tmpdir / "measurement_start.kv"
        sub_ready_files: list[Path] = []
        sub_warm_files: list[Path] = []
        sub_kv_files: list[Path] = []
        sub_snmp_before_files: list[Path] = []
        sub_snmp_after_files: list[Path] = []
        pub_ready_files: list[Path] = []
        pub_kv_files: list[Path] = []

        for i, ip in enumerate(sub_ips):
            name = f"wheelos_rtps_sub_{tag}_{i}"
            container_names.append(name)
            ready = tmpdir / f"sub_{i}.endpoint_ready"
            warm = tmpdir / f"sub_{i}.warmup_ready"
            kv = tmpdir / f"sub_{i}.kv"
            lat = tmpdir / f"sub_{i}.lat"
            snmp_b = tmpdir / f"sub_{i}.snmp_before"
            snmp_a = tmpdir / f"sub_{i}.snmp_after"
            sub_ready_files.append(ready)
            sub_warm_files.append(warm)
            sub_kv_files.append(kv)
            sub_snmp_before_files.append(snmp_b)
            sub_snmp_after_files.append(snmp_a)

            env_args = ["-e", f"CYBER_IP={ip}"]
            if args.multicast:
                env_args += ["-e", "CYBER_RTPS_MULTICAST=1"]
            elif not args.omit_peers:
                env_args += ["-e", f"CYBER_RTPS_PEERS={peers}"]
            if args.socket_buffer_bytes > 0:
                env_args += ["-e", f"CYBER_RTPS_SOCKET_BUFFER_BYTES={args.socket_buffer_bytes}"]

            run([
                "docker", "run", "-d", "--rm", "--name", name,
                "--user", uid_gid, "--network", network, "--ip", ip,
                "--ipc", "private", *env_args, *base_mounts,
                args.image,
                "sh", "-c",
                f"cat /proc/net/snmp > {snmp_b}; \"$@\"; rc=$?; cat /proc/net/snmp > {snmp_a}; exit $rc",
                "--",
                str(sub_bin),
                "--worker_mode=benchmark",
                "--coverage=inter_host",
                f"--message_type={args.message_type}",
                "--transport_mode=rtps",
                f"--channel={channel}",
                f"--node_name=cross_host_sub_{i}",
                f"--host_ip={ip}",
                f"--publishers={args.publishers}",
                f"--subscriber_index={i}",
                f"--duration_s={args.duration_s}",
                f"--readiness_timeout_s={args.readiness_timeout_s}",
                f"--endpoint_ready_path={ready}",
                f"--warmup_ready_path={warm}",
                f"--measurement_start_path={meas_start}",
                "--cpu_interference_percent=0",
                "--cooldown_wait_ms=500",
                "--latency_sample_cap=200000",
                f"--sequence_capacity={seq_capacity}",
                f"--result_path={kv}",
                f"--latency_dump_path={lat}",
                "--cpu=0",
            ])

        pool_depth = 16 if args.payload_bytes >= 4 * 1024 * 1024 else 32
        for i, ip in enumerate(pub_ips):
            name = f"wheelos_rtps_pub_{tag}_{i}"
            container_names.append(name)
            ready = tmpdir / f"pub_{i}.endpoint_ready"
            kv = tmpdir / f"pub_{i}.kv"
            pub_ready_files.append(ready)
            pub_kv_files.append(kv)

            env_args = ["-e", f"CYBER_IP={ip}"]
            if args.multicast:
                env_args += ["-e", "CYBER_RTPS_MULTICAST=1"]
            elif not args.omit_peers:
                env_args += ["-e", f"CYBER_RTPS_PEERS={peers}"]
            if args.async_publish:
                env_args += ["-e", "CYBER_RTPS_ASYNC_PUBLISH=1"]
            if args.socket_buffer_bytes > 0:
                env_args += ["-e", f"CYBER_RTPS_SOCKET_BUFFER_BYTES={args.socket_buffer_bytes}"]

            run([
                "docker", "run", "-d", "--rm", "--name", name,
                "--user", uid_gid, "--network", network, "--ip", ip,
                "--ipc", "private", *env_args, *base_mounts,
                args.image, str(pub_bin),
                "--worker_mode=benchmark",
                "--coverage=inter_host",
                f"--message_type={args.message_type}",
                "--transport_mode=rtps",
                f"--channel={channel}",
                f"--node_name=cross_host_pub_{i}",
                f"--host_ip={ip}",
                f"--publisher_index={i}",
                f"--frequency_hz={args.frequency_hz}",
                f"--payload_bytes={args.payload_bytes}",
                f"--duration_s={args.duration_s}",
                f"--readiness_timeout_s={args.readiness_timeout_s}",
                f"--endpoint_ready_path={ready}",
                f"--measurement_start_path={meas_start}",
                "--cpu_interference_percent=0",
                "--cooldown_wait_ms=500",
                f"--message_pool_depth={pool_depth}",
                "--publisher_history_capacity=1",
                f"--result_path={kv}",
                "--cpu=0",
            ])

        if not wait_for_files(sub_ready_files + pub_ready_files, args.readiness_timeout_s):
            raise RuntimeError("endpoint readiness timed out")

        warmup_ok = wait_for_files(sub_warm_files, args.readiness_timeout_s)
        if args.expect_discovery_fail:
            report = {
                "scenario": args.scenario,
                "success": not warmup_ok,
                "expected_discovery_fail": True,
                "warmup_confirmed": warmup_ok,
                "omit_peers": args.omit_peers,
                "pub_ips": pub_ips,
                "sub_ips": sub_ips,
                "rmem_max": rmem_max,
                "wmem_max": wmem_max,
            }
            print(json.dumps(report, indent=2))
            if args.output_json:
                Path(args.output_json).write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
            return 0 if report["success"] else 1

        if not warmup_ok:
            raise RuntimeError("subscriber warmup confirmation timed out")

        start_ns = time.clock_gettime_ns(time.CLOCK_MONOTONIC_RAW) + 1_000_000_000
        meas_start.write_text(f"measurement_start_ns={start_ns}\n", encoding="utf-8")

        disconnect_event = None
        if args.disconnect_s > 0:
            pub_target = container_names[args.subscribers]
            pub_target_ip = pub_ips[0]
            time.sleep(1.0 + min(0.5, args.duration_s * 0.2))
            run(["docker", "network", "disconnect", network, pub_target])
            time.sleep(args.disconnect_s)
            run(["docker", "network", "connect", "--ip", pub_target_ip, network, pub_target])
            disconnect_event = {
                "target": pub_target,
                "disconnect_s": args.disconnect_s,
                "reconnected": True,
            }

        wait_timeout = args.duration_s + args.readiness_timeout_s + 15
        if not wait_for_files(pub_kv_files + sub_kv_files, wait_timeout):
            raise RuntimeError("worker result files timed out")

        pub_results = [parse_kv(p) for p in pub_kv_files]
        sub_results = [parse_kv(p) for p in sub_kv_files]

        total_sent = sum(int(r.get("measured_sent_messages", r.get("sent_messages", "0"))) for r in pub_results)
        total_send_fail = sum(int(r.get("measured_send_failures", r.get("send_failures", "0"))) for r in pub_results)
        expected_total_recv = total_sent * args.subscribers
        total_recv = sum(int(r.get("measured_received_messages", "0")) for r in sub_results)
        total_final_recv = sum(int(r.get("final_received_messages", "0")) for r in sub_results)
        total_cooldown_recv = sum(int(r.get("cooldown_received_messages", "0")) for r in sub_results)
        total_recv_bytes = sum(int(r.get("measured_received_bytes", "0")) for r in sub_results)
        total_loss = max(0, expected_total_recv - total_recv)
        loss_rate = (total_loss / expected_total_recv) if expected_total_recv > 0 else 1.0

        duplicates = 0
        reordered = 0
        gaps = 0
        out_of_window = 0
        max_consec_loss = 0
        for r in sub_results:
            for pi in range(args.publishers):
                duplicates += int(r.get(f"tracker_{pi}_duplicates", "0"))
                reordered += int(r.get(f"tracker_{pi}_reordered", "0"))
                gaps += int(r.get(f"tracker_{pi}_gaps_observed", "0"))
                out_of_window += int(r.get(f"tracker_{pi}_out_of_window", "0"))
                max_consec_loss = max(max_consec_loss, int(r.get(f"tracker_{pi}_max_consecutive_loss", "0")))

        pub_modes = sorted({r.get("transport_mode", "") for r in pub_results})
        sub_modes = sorted({r.get("transport_mode", "") for r in sub_results})
        pub_cpu_s = sum(float(r.get("cpu_delta_s", "0")) for r in pub_results)
        sub_cpu_s = sum(float(r.get("cpu_delta_s", "0")) for r in sub_results)
        pub_rss_kb = max((int(r.get("rss_kb_end", "0")) for r in pub_results), default=0)
        sub_rss_kb = max((int(r.get("rss_kb_end", "0")) for r in sub_results), default=0)
        ctx_vol = sum(int(r.get("voluntary_ctx_switches", "0")) for r in sub_results)
        ctx_invol = sum(int(r.get("involuntary_ctx_switches", "0")) for r in sub_results)

        msg_per_s = total_recv / args.duration_s
        mib_per_s = (total_recv_bytes / (1024 * 1024)) / args.duration_s
        target_send = args.frequency_hz * args.duration_s * args.publishers if args.frequency_hz > 0 else 0
        target_recv = target_send * args.subscribers
        achieved_send_ratio = (total_sent / target_send) if target_send > 0 else 1.0
        achieved_recv_ratio = (total_recv / target_recv) if target_recv > 0 else 1.0

        lat_p50_ms = max(int(r.get("latency_p50_ns", "0")) for r in sub_results) / 1e6
        lat_p95_ms = max(int(r.get("latency_p95_ns", "0")) for r in sub_results) / 1e6
        lat_p99_ms = max(int(r.get("latency_p99_ns", "0")) for r in sub_results) / 1e6
        lat_p999_ms = max(int(r.get("latency_p999_ns", "0")) for r in sub_results) / 1e6
        lat_max_ms = max(int(r.get("latency_max_ns", "0")) for r in sub_results) / 1e6
        sample_count = sum(int(r.get("sample_count", "0")) for r in sub_results)
        dropped_samples = sum(int(r.get("dropped_samples", "0")) for r in sub_results)

        rate_ok = True if (args.frequency_hz == 0 or args.disconnect_s > 0) else (
            achieved_send_ratio >= args.min_rate_ratio
            and achieved_recv_ratio >= args.min_rate_ratio
        )
        loss_ok = (loss_rate <= args.max_loss_rate) if args.disconnect_s == 0 else (
            total_cooldown_recv > 0 or total_recv > 0
        )
        ok = (
            all(r.get("status") == "ok" for r in pub_results + sub_results)
            and total_sent > 0
            and total_recv > 0
            and total_send_fail == 0
            and loss_ok
            and duplicates == 0
            and reordered == 0
            and rate_ok
            and pub_modes == ["rtps"]
            and sub_modes == ["rtps"]
        )

        wait_for_files(sub_snmp_after_files, 5.0)
        udp_errors = {"InErrors": 0, "RcvbufErrors": 0, "SndbufErrors": 0}
        for sb, sa in zip(sub_snmp_before_files, sub_snmp_after_files):
            delta = snmp_delta(sb, sa)
            for k in udp_errors:
                udp_errors[k] += delta.get(k, 0)

        report = {
            "scenario": args.scenario,
            "success": ok,
            "environment": {
                "network": network,
                "pub_ips": pub_ips,
                "sub_ips": sub_ips,
                "rmem_max": rmem_max,
                "wmem_max": wmem_max,
                "sub_udp_snmp_delta": udp_errors,
                "netem_status": netem_status,
                "disconnect_event": disconnect_event,
            },
            "config": {
                "message_type": args.message_type,
                "publishers": args.publishers,
                "subscribers": args.subscribers,
                "payload_bytes": args.payload_bytes,
                "frequency_hz": args.frequency_hz,
                "duration_s": args.duration_s,
            },
            "transport": {
                "pub_modes": pub_modes,
                "sub_modes": sub_modes,
                "warmup_confirmed": warmup_ok,
            },
            "throughput": {
                "sent_messages": total_sent,
                "send_failures": total_send_fail,
                "measured_received_messages": total_recv,
                "final_received_messages": total_final_recv,
                "cooldown_received_messages": total_cooldown_recv,
                "messages_per_s": round(msg_per_s, 1),
                "mib_per_s": round(mib_per_s, 3),
                "achieved_send_ratio": round(achieved_send_ratio, 4),
                "achieved_receive_ratio": round(achieved_recv_ratio, 4),
            },
            "reliability": {
                "total_loss": total_loss,
                "loss_rate": round(loss_rate, 6),
                "max_consecutive_loss": max_consec_loss,
                "gaps_observed": gaps,
                "duplicates": duplicates,
                "reordered": reordered,
                "out_of_window": out_of_window,
            },
            "latency_ms": {
                "p50": round(lat_p50_ms, 3),
                "p95": round(lat_p95_ms, 3),
                "p99": round(lat_p99_ms, 3),
                "p999": round(lat_p999_ms, 3),
                "max": round(lat_max_ms, 3),
                "sample_count": sample_count,
                "dropped_samples": dropped_samples,
            },
            "resource": {
                "pub_cpu_delta_s": round(pub_cpu_s, 4),
                "sub_cpu_delta_s": round(sub_cpu_s, 4),
                "pub_rss_mib": round(pub_rss_kb / 1024, 1),
                "sub_rss_mib": round(sub_rss_kb / 1024, 1),
                "sub_voluntary_ctx_switches": ctx_vol,
                "sub_involuntary_ctx_switches": ctx_invol,
            },
        }
        output = json.dumps(report, indent=2)
        print(output)
        if args.output_json:
            Path(args.output_json).write_text(output + "\n", encoding="utf-8")
        return 0 if ok else 1
    except Exception as exc:
        print(f"cross_host_rtps_check[{args.scenario}] failed: {exc}", file=sys.stderr)
        return 1
    finally:
        for name in container_names:
            run(["docker", "rm", "-f", name], check=False)
        run(["docker", "network", "rm", network], check=False)
        shutil.rmtree(tmpdir, ignore_errors=True)


if __name__ == "__main__":
    raise SystemExit(main())
