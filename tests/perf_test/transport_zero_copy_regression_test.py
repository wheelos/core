#!/usr/bin/env python3

# Copyright 2026 WheelOS. All Rights Reserved.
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

import json
import os
import signal
import subprocess
import unittest
from pathlib import Path


def _runfile(path):
    runfiles = os.environ.get("RUNFILES_DIR")
    workspace = os.environ.get("TEST_WORKSPACE")
    if runfiles and workspace:
        candidate = Path(runfiles, workspace, path)
        if candidate.exists():
            return candidate
    return Path(__file__).resolve().parents[2] / path


class TransportZeroCopyRegressionTest(unittest.TestCase):
    def test_cross_process_zero_copy_and_1mb_latency_advantage(self):
        output_dir = Path(
            os.environ.get("TEST_UNDECLARED_OUTPUTS_DIR", os.getcwd())
        )
        result_path = output_dir / "transport_zero_copy_regression.json"
        suite = _runfile("tests/perf_test/benchmark_monitor")
        env = {
            **os.environ,
            "WHEELOS_RUNTIME_ROOT": str(
                (_runfile("cyber") / "conf" / "cyber.pb.conf")
                .resolve()
                .parents[1]
            ),
            "GLOG_log_dir": str(output_dir),
        }
        command = [
            str(suite),
            f"--output_json={result_path}",
            "--quick",
            "--run_comparison_bandwidth_search=false",
            "--run_frequency_sweep=false",
            "--run_bandwidth_sweep=false",
            "--run_subscriber_scaling=false",
            "--run_publisher_scaling=false",
            "--run_cpu_interference=false",
            "--run_payload_sweep_comparison=true",
            "--payload_sweep_sizes_mb=1",
            "--payload_sweep_frequency_hz=100",
            "--payload_sweep_duration_s=2",
            "--startup_wait_ms=300",
            "--cooldown_wait_ms=200",
        ]
        # Run in a dedicated process group so benchmark_roudi and workers are
        # cleanly terminated on timeout instead of being orphaned on /dev/shm.
        proc = subprocess.Popen(
            command,
            cwd=output_dir,
            env=env,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            start_new_session=True,
        )
        stdout = ""
        stderr = ""
        try:
            stdout, stderr = proc.communicate(timeout=90)
        except subprocess.TimeoutExpired:
            try:
                os.killpg(proc.pid, signal.SIGTERM)
            except ProcessLookupError:
                pass
            try:
                stdout, stderr = proc.communicate(timeout=5)
            except subprocess.TimeoutExpired:
                try:
                    os.killpg(proc.pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
                stdout, stderr = proc.communicate()
            self.fail(
                f"benchmark_monitor timed out after 90s\nstdout:\n{stdout}\nstderr:\n{stderr}"
            )
        finally:
            if proc.poll() is None:
                try:
                    os.killpg(proc.pid, signal.SIGTERM)
                except ProcessLookupError:
                    pass
                try:
                    proc.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    try:
                        os.killpg(proc.pid, signal.SIGKILL)
                    except ProcessLookupError:
                        pass
                    proc.wait()

        self.assertEqual(
            proc.returncode,
            0,
            msg=f"stdout:\n{stdout}\nstderr:\n{stderr}",
        )

        report = json.loads(result_path.read_text(encoding="utf-8"))
        self.assertTrue(report["iceoryx_roudi"]["started"])
        self.assertTrue(report["iceoryx_roudi"]["clean_shutdown"])
        self.assertEqual(report["iceoryx_roudi"]["exit_code"], 0)

        results = report["results"]
        probe = [r for r in results if r["scenario"] == "shm_zero_copy_probe"]
        self.assertEqual(len(probe), 1)
        self.assertTrue(probe[0]["success"], msg=probe[0]["error_message"])
        self.assertIn("zero_copy_verified=true", probe[0]["notes"])
        self.assertGreater(
            probe[0]["throughput"]["zero_copy_borrowed_messages"], 0
        )
        self.assertEqual(probe[0]["throughput"]["zero_copy_copy_count"], 0)
        self.assertEqual(
            probe[0]["throughput"]["fallback_transmit_attempts"], 0
        )

        pod_1khz = [
            r
            for r in results
            if r["scenario"] == "zero_copy_vs_protobuf"
            and r["message_type"] == "pod"
            and r["payload_bytes"] == 1024
        ]
        self.assertEqual(len(pod_1khz), 1)
        self.assertTrue(
            pod_1khz[0]["success"], msg=pod_1khz[0]["error_message"]
        )
        self.assertEqual(pod_1khz[0]["reliability"]["total_loss"], 0)
        self.assertEqual(pod_1khz[0]["throughput"]["send_failures"], 0)
        self.assertEqual(
            pod_1khz[0]["throughput"]["fallback_transmit_attempts"], 0
        )
        self.assertEqual(pod_1khz[0]["throughput"]["zero_copy_copy_count"], 0)

        sweep = {
            r["message_type"]: r
            for r in results
            if r["scenario"] == "payload_sweep"
            and r["payload_bytes"] == 1024 * 1024
        }
        self.assertEqual(set(sweep), {"protobuf", "pod"})
        for message_type, item in sweep.items():
            self.assertTrue(
                item["success"], msg=f"{message_type}: {item['error_message']}"
            )
            self.assertEqual(item["reliability"]["total_loss"], 0)
            self.assertEqual(item["throughput"]["send_failures"], 0)
        self.assertEqual(
            sweep["pod"]["throughput"]["fallback_transmit_attempts"], 0
        )
        self.assertEqual(sweep["pod"]["throughput"]["zero_copy_copy_count"], 0)
        # At 1 MiB across ~200 samples, Iceoryx POD zero-copy must maintain
        # lower p50 and p95 latency than Protobuf SHM serialization on the same
        # host (avoiding single-outlier p99 noise on shared runners).
        self.assertLess(
            sweep["pod"]["latency"]["p50_ns"],
            sweep["protobuf"]["latency"]["p50_ns"],
        )
        self.assertLess(
            sweep["pod"]["latency"]["p95_ns"],
            sweep["protobuf"]["latency"]["p95_ns"],
        )


if __name__ == "__main__":
    unittest.main()
