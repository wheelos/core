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

import cyber_node
from cyber.proto.role_attributes_pb2 import RoleAttributes


class CyberNodeTest(unittest.TestCase):
    def test_print_node_info_missing_node_returns_false(self):
        buf = io.StringIO()
        with (
            mock.patch.object(cyber_node, "_wait_for_discovery", return_value=b""),
            redirect_stdout(buf),
        ):
            ok = cyber_node.print_node_info("missing_node")
        self.assertFalse(ok)
        self.assertIn("not found", buf.getvalue())

    def test_node_cmd_info_exits_nonzero_when_missing(self):
        with (
            mock.patch.object(cyber_node, "print_node_info", return_value=False),
            self.assertRaises(SystemExit) as ctx,
        ):
            cyber_node._node_cmd_info(["cyber_node", "info", "missing_node"])
        self.assertEqual(ctx.exception.code, 1)

    def test_print_node_info_displays_readers_and_writers(self):
        attr = RoleAttributes()
        attr.node_name = "demo_node"
        attr.process_id = 4242
        attr.host_name = "vehicle-01"
        buf = io.StringIO()
        with (
            mock.patch.object(
                cyber_node.cyber.NodeUtils,
                "get_node_attr",
                return_value=attr.SerializeToString(),
            ),
            mock.patch.object(
                cyber_node.cyber.NodeUtils,
                "get_readersofnode",
                return_value=["/sub/b", "/sub/a"],
            ),
            mock.patch.object(
                cyber_node.cyber.NodeUtils,
                "get_writersofnode",
                return_value=["/pub/x"],
            ),
            redirect_stdout(buf),
        ):
            ok = cyber_node.print_node_info("demo_node", sleep_s=0)
        self.assertTrue(ok)
        out = buf.getvalue()
        self.assertIn("demo_node", out)
        self.assertIn("4242", out)
        self.assertLess(out.index("/sub/a"), out.index("/sub/b"))
        self.assertIn("/pub/x", out)

    def test_print_node_info_handles_corrupt_payload(self):
        buf = io.StringIO()
        with (
            mock.patch.object(
                cyber_node.cyber.NodeUtils,
                "get_node_attr",
                return_value=b"\xff\xff\xff",
            ),
            redirect_stdout(buf),
        ):
            ok = cyber_node.print_node_info("demo_node", sleep_s=0)
        self.assertFalse(ok)


if __name__ == "__main__":
    unittest.main()
