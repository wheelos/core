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

import collections
import io
import unittest
from contextlib import redirect_stdout
from unittest import mock

import cyber_channel


class CyberChannelTest(unittest.TestCase):
    def test_bw_uses_deque_and_evicts_by_window_size(self):
        bw = cyber_channel.CyberChannelBw(window_size=3)
        self.assertIsInstance(bw.sizes, collections.deque)
        self.assertIsInstance(bw.times, collections.deque)

        with mock.patch.object(
            cyber_channel.time, "monotonic", side_effect=[1.0, 2.0, 3.0, 4.0, 5.0]
        ):
            bw.callback_bw(b"a" * 100)
            bw.callback_bw(b"b" * 200)
            bw.callback_bw(b"c" * 300)
            bw.callback_bw(b"d" * 400)
            self.assertEqual(list(bw.sizes), [200, 300, 400])
            buf = io.StringIO()
            with redirect_stdout(buf):
                bw.print_bw()
            self.assertIn("average: 300.00B/s", buf.getvalue())

    def test_hz_uses_deque_and_computes_rate(self):
        hz = cyber_channel.CyberChannelHz(window_size=4)
        self.assertIsInstance(hz.times, collections.deque)
        fake_times = [10.0, 10.1, 10.2, 10.3, 10.4]

        class _FakeTime:
            def __init__(self, t):
                self._t = t

            def to_sec(self):
                return self._t

        with mock.patch.object(
            cyber_channel.cyber_time.Time,
            "now",
            side_effect=[_FakeTime(t) for t in fake_times],
        ):
            for _ in fake_times:
                hz.callback_hz(b"payload")
        self.assertEqual(len(hz.times), 3)
        buf = io.StringIO()
        with redirect_stdout(buf):
            hz.print_hz()
        self.assertIn("average rate: 10.000", buf.getvalue())

    def test_echo_caches_msgtype_and_respects_count(self):
        echo = cyber_channel.CyberChannelecho("/ch/test", max_count=2)
        with (
            mock.patch.object(
                cyber_channel.cyber.ChannelUtils,
                "get_msgtype",
                return_value="apollo.test.Msg",
            ) as mock_get_type,
            mock.patch.object(
                cyber_channel.cyber.ChannelUtils,
                "get_debugstring_rawmsgdata",
                return_value="field: 1",
            ),
            redirect_stdout(io.StringIO()),
        ):
            echo.callback(b"\x01")
            echo.callback(b"\x02")
            echo.callback(b"\x03")
        self.assertEqual(mock_get_type.call_count, 1)
        self.assertTrue(echo.done_event.is_set())
        self.assertEqual(echo.received_count, 2)

    def test_channel_info_missing_channel_does_not_raise_key_error(self):
        buf = io.StringIO()
        with (
            mock.patch.object(
                cyber_channel,
                "_wait_for_discovery",
                return_value={"/other": []},
            ),
            redirect_stdout(buf),
        ):
            found = cyber_channel.channel_info("/missing")
        self.assertFalse(found)
        self.assertIn("/missing", buf.getvalue())

    def test_echo_rate_limit_throttles_prints(self):
        echo = cyber_channel.CyberChannelecho("/ch/rate", max_rate_hz=2.0)
        with (
            mock.patch.object(
                cyber_channel.cyber.ChannelUtils,
                "get_msgtype",
                return_value="apollo.test.Msg",
            ),
            mock.patch.object(
                cyber_channel.cyber.ChannelUtils,
                "get_debugstring_rawmsgdata",
                return_value="field: 1",
            ),
            mock.patch.object(
                cyber_channel.time,
                "monotonic",
                side_effect=[10.0, 10.1, 10.6],
            ),
            redirect_stdout(io.StringIO()),
        ):
            echo.callback(b"\x01")
            echo.callback(b"\x02")  # throttled (0.1s < 0.5s)
            echo.callback(b"\x03")  # printed (0.6s >= 0.5s)
        self.assertEqual(echo.received_count, 2)

    def test_channel_cmd_info_exits_nonzero_when_missing(self):
        with (
            mock.patch.object(cyber_channel, "channel_info", return_value=False),
            self.assertRaises(SystemExit) as ctx,
        ):
            cyber_channel._channel_cmd_info(["cyber_channel", "info", "/nope"])
        self.assertEqual(ctx.exception.code, 1)

    def test_find_channels_by_type_and_missing_exits_nonzero(self):
        from cyber.proto.role_attributes_pb2 import RoleAttributes

        a = RoleAttributes(channel_name="/ch/a", message_type="apollo.test.Foo")
        b = RoleAttributes(channel_name="/ch/b", message_type="apollo.test.Bar")
        c = RoleAttributes(channel_name="/ch/c", message_type="apollo.test.Foo")
        snapshot = {
            "/ch/a": [a.SerializeToString()],
            "/ch/b": [b.SerializeToString()],
            "/ch/c": [c.SerializeToString()],
        }
        with mock.patch.object(
            cyber_channel, "_wait_for_discovery", return_value=snapshot
        ):
            self.assertEqual(
                cyber_channel.find_channels_by_type("apollo.test.Foo"),
                ["/ch/a", "/ch/c"],
            )
            with (
                redirect_stdout(io.StringIO()),
                self.assertRaises(SystemExit) as ctx,
            ):
                cyber_channel._channel_cmd_find(
                    ["cyber_channel", "find", "apollo.test.Nope"]
                )
            self.assertEqual(ctx.exception.code, 1)


if __name__ == "__main__":
    unittest.main()
