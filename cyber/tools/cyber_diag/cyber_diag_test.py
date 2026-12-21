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

import io
import json
import os
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from types import SimpleNamespace
from unittest import mock

import cyber_diag


def _by_name(results):
    return {r.name: r for r in results}


class CyberDiagEnvTest(unittest.TestCase):
    def test_valid_env_passes(self):
        with tempfile.TemporaryDirectory() as tmp:
            bin_dir = os.path.join(tmp, "bin")
            os.makedirs(bin_dir)
            mb = os.path.join(bin_dir, "mainboard")
            with open(mb, "w") as f:
                f.write("#!/bin/sh\n")
            os.chmod(mb, 0o755)
            env = {
                "WHEELOS_RUNTIME_ROOT": tmp,
                "CYBER_DOMAIN_ID": "42",
                "CYBER_IP": "127.0.0.1",
                "CYBER_RTPS_PEERS": "127.0.0.1, 10.0.0.2",
                "CYBER_RTPS_MULTICAST": "0",
                "CYBER_RTPS_SOCKET_BUFFER_BYTES": "1048576",
            }
            checks = _by_name(cyber_diag.check_env(env))
            for name in (
                "env.runtime_root",
                "env.domain_id",
                "env.cyber_ip",
                "env.rtps_peers",
                "env.rtps_socket_buffer",
            ):
                self.assertEqual(checks[name].status, cyber_diag.PASS, checks[name])

    def test_invalid_env_values_fail(self):
        env = {
            "WHEELOS_RUNTIME_ROOT": "/nonexistent/wheelos/root",
            "CYBER_DOMAIN_ID": "999",
            "CYBER_IP": "",
            "CYBER_RTPS_PEERS": "127.0.0.1, not_an_ip",
            "CYBER_RTPS_SOCKET_BUFFER_BYTES": "-5",
        }
        checks = _by_name(cyber_diag.check_env(env))
        self.assertEqual(checks["env.runtime_root"].status, cyber_diag.FAIL)
        self.assertEqual(checks["env.domain_id"].status, cyber_diag.FAIL)
        self.assertEqual(checks["env.cyber_ip"].status, cyber_diag.FAIL)
        self.assertEqual(checks["env.rtps_peers"].status, cyber_diag.FAIL)
        self.assertEqual(checks["env.rtps_socket_buffer"].status, cyber_diag.FAIL)

    def test_non_integer_domain_id_and_iceoryx_sizes_fail(self):
        env = {
            "CYBER_DOMAIN_ID": "abc",
            "CYBER_ICEORYX_MEMPOOL_CHUNK_SIZE": "0",
            "CYBER_ICEORYX_MEMPOOL_CHUNK_COUNT": "xyz",
        }
        checks = _by_name(cyber_diag.check_env(env))
        self.assertEqual(checks["env.domain_id"].status, cyber_diag.FAIL)
        self.assertEqual(checks["env.iceoryx_mempool"].status, cyber_diag.FAIL)


class CyberDiagIpcNetDiskTest(unittest.TestCase):
    def test_shm_thresholds(self):
        with tempfile.TemporaryDirectory() as shm:
            usage_ok = SimpleNamespace(total=1000, used=500, free=500)
            with mock.patch.object(cyber_diag.shutil, "disk_usage", return_value=usage_ok):
                res = _by_name(cyber_diag.check_ipc({}, shm_path=shm))
            self.assertEqual(res["ipc.shm"].status, cyber_diag.PASS)

            usage_warn = SimpleNamespace(total=1000, used=850, free=150)
            with mock.patch.object(cyber_diag.shutil, "disk_usage", return_value=usage_warn):
                res = _by_name(cyber_diag.check_ipc({}, shm_path=shm))
            self.assertEqual(res["ipc.shm"].status, cyber_diag.WARN)

            usage_fail = SimpleNamespace(total=1000, used=970, free=30)
            with mock.patch.object(cyber_diag.shutil, "disk_usage", return_value=usage_fail):
                res = _by_name(cyber_diag.check_ipc({}, shm_path=shm))
            self.assertEqual(res["ipc.shm"].status, cyber_diag.FAIL)

    def test_missing_shm_fails(self):
        res = _by_name(cyber_diag.check_ipc({}, shm_path="/nonexistent_shm_dir"))
        self.assertEqual(res["ipc.shm"].status, cyber_diag.FAIL)

    def test_io_uring_kernel_version_check(self):
        self.assertEqual(
            cyber_diag._check_kernel_io_uring("5.15.0-generic").status,
            cyber_diag.PASS,
        )
        self.assertEqual(
            cyber_diag._check_kernel_io_uring("4.19.0-lts").status,
            cyber_diag.WARN,
        )

    def test_net_socket_buffer_warns_when_kernel_max_lower(self):
        env = {"CYBER_RTPS_SOCKET_BUFFER_BYTES": "8388608"}
        proc_net_dev = (
            "Inter-| Receive\n"
            " face |bytes\n"
            "    lo: 123 0\n"
            "  eth0: 456 0\n"
        )
        with (
            mock.patch.object(cyber_diag, "_read_text", side_effect=lambda p: {
                "/proc/net/dev": proc_net_dev,
                "/proc/sys/net/core/rmem_max": "212992\n",
                "/proc/sys/net/core/wmem_max": "212992\n",
            }.get(p)),
        ):
            checks = _by_name(cyber_diag.check_net(env))
        self.assertEqual(checks["net.loopback"].status, cyber_diag.PASS)
        self.assertEqual(checks["net.rmem_max"].status, cyber_diag.WARN)
        self.assertEqual(checks["net.wmem_max"].status, cyber_diag.WARN)

    def test_net_missing_loopback_fails(self):
        with mock.patch.object(
            cyber_diag,
            "_read_text",
            side_effect=lambda p: "Inter-|\n face |\n  eth0: 1\n"
            if p == "/proc/net/dev"
            else "4194304\n",
        ):
            checks = _by_name(cyber_diag.check_net({}))
        self.assertEqual(checks["net.loopback"].status, cyber_diag.FAIL)

    def test_disk_thresholds(self):
        gib = 1024 ** 3
        with tempfile.TemporaryDirectory() as rec_dir:
            with mock.patch.object(
                cyber_diag.shutil,
                "disk_usage",
                return_value=SimpleNamespace(total=100 * gib, used=80 * gib, free=20 * gib),
            ):
                self.assertEqual(
                    _by_name(cyber_diag.check_disk(rec_dir))["disk.record_dir"].status,
                    cyber_diag.PASS,
                )
            with mock.patch.object(
                cyber_diag.shutil,
                "disk_usage",
                return_value=SimpleNamespace(total=100 * gib, used=97 * gib, free=3 * gib),
            ):
                self.assertEqual(
                    _by_name(cyber_diag.check_disk(rec_dir))["disk.record_dir"].status,
                    cyber_diag.WARN,
                )
            with mock.patch.object(
                cyber_diag.shutil,
                "disk_usage",
                return_value=SimpleNamespace(total=100 * gib, used=99.5 * gib, free=0.5 * gib),
            ):
                self.assertEqual(
                    _by_name(cyber_diag.check_disk(rec_dir))["disk.record_dir"].status,
                    cyber_diag.FAIL,
                )


class CyberDiagCliTest(unittest.TestCase):
    def test_json_output_and_strict_exit_code(self):
        warn_check = [cyber_diag.CheckResult("ipc.shm", cyber_diag.WARN, "85% used", "free space")]
        buf = io.StringIO()
        with (
            mock.patch.object(cyber_diag, "check_ipc", return_value=warn_check),
            redirect_stdout(buf),
        ):
            rc = cyber_diag.main(["--check", "ipc", "--json"])
        self.assertEqual(rc, 0)
        payload = json.loads(buf.getvalue())
        self.assertEqual(payload["status"], "warn")
        self.assertEqual(payload["summary"]["warn"], 1)
        self.assertEqual(payload["checks"][0]["name"], "ipc.shm")

        buf_strict = io.StringIO()
        with (
            mock.patch.object(cyber_diag, "check_ipc", return_value=warn_check),
            redirect_stdout(buf_strict),
        ):
            rc_strict = cyber_diag.main(["--check", "ipc", "--strict"])
        self.assertEqual(rc_strict, 1)

    def test_fail_returns_exit_code_1(self):
        fail_check = [cyber_diag.CheckResult("env.domain_id", cyber_diag.FAIL, "bad")]
        with (
            mock.patch.object(cyber_diag, "check_env", return_value=fail_check),
            redirect_stdout(io.StringIO()),
        ):
            rc = cyber_diag.main(["--check", "env"])
        self.assertEqual(rc, 1)

    def test_unknown_check_name_returns_exit_code_2(self):
        with redirect_stderr(io.StringIO()):
            rc = cyber_diag.main(["--check", "bogus"])
        self.assertEqual(rc, 2)

    def test_topology_check_is_opt_in_only(self):
        with (
            mock.patch.object(cyber_diag, "check_topology") as mock_topo,
            mock.patch.object(cyber_diag, "check_env", return_value=[]),
            mock.patch.object(cyber_diag, "check_ipc", return_value=[]),
            mock.patch.object(cyber_diag, "check_net", return_value=[]),
            mock.patch.object(cyber_diag, "check_disk", return_value=[]),
            redirect_stdout(io.StringIO()),
        ):
            self.assertEqual(cyber_diag.main([]), 0)
            mock_topo.assert_not_called()

            mock_topo.return_value = [
                cyber_diag.CheckResult("topology.discovery", cyber_diag.PASS, "2 nodes, 3 channels")
            ]
            self.assertEqual(cyber_diag.main(["--topology"]), 0)
            mock_topo.assert_called_once()


if __name__ == "__main__":
    unittest.main()
