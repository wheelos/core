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
import unittest
from contextlib import redirect_stdout
from unittest import mock

import cyber_service
from cyber.proto.role_attributes_pb2 import RoleAttributes


class CyberServiceTest(unittest.TestCase):
    def test_print_service_info_missing_returns_false(self):
        buf = io.StringIO()
        with (
            mock.patch.object(cyber_service, "_wait_for_discovery", return_value=b""),
            redirect_stdout(buf),
        ):
            ok = cyber_service.print_service_info("missing_svc")
        self.assertFalse(ok)
        self.assertIn("not found", buf.getvalue())

    def test_service_cmd_info_exits_nonzero_when_missing(self):
        with (
            mock.patch.object(cyber_service, "print_service_info", return_value=False),
            self.assertRaises(SystemExit) as ctx,
        ):
            cyber_service._service_cmd_info(["cyber_service", "info", "missing_svc"])
        self.assertEqual(ctx.exception.code, 1)

    def test_print_service_info_displays_metadata(self):
        attr = RoleAttributes()
        attr.service_name = "planning_svc"
        attr.node_name = "planner"
        attr.process_id = 777
        attr.host_name = "vehicle-02"
        buf = io.StringIO()
        with (
            mock.patch.object(
                cyber_service.cyber.ServiceUtils,
                "get_service_attr",
                return_value=attr.SerializeToString(),
            ),
            redirect_stdout(buf),
        ):
            ok = cyber_service.print_service_info("planning_svc", sleep_s=0)
        self.assertTrue(ok)
        out = buf.getvalue()
        self.assertIn("planning_svc", out)
        self.assertIn("planner", out)
        self.assertIn("777", out)


if __name__ == "__main__":
    unittest.main()
