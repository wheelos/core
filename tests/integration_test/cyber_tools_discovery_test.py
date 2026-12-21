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
import pty
import re
import select
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time
import unittest

from cyber.proto.unit_test_pb2 import ChatterBenchmark
from pycyber import cyber


def _tool_path(package, name):
    return os.path.join(
        os.environ["TEST_SRCDIR"],
        os.environ["TEST_WORKSPACE"],
        "cyber",
        "tools",
        package,
        name,
    )


def _write_rtps_config():
    root = tempfile.mkdtemp(
        prefix="cyber_tools_rtps_",
        dir=os.environ.get("TEST_TMPDIR"),
    )
    config_dir = os.path.join(root, "cyber", "conf")
    os.makedirs(config_dir)
    _write_fake_mainboard(os.path.join(root, "cyber", "bin", "mainboard"), "fixture")
    with open(os.path.join(config_dir, "cyber.pb.conf"), "w") as config:
        config.write("""transport_conf {
  shm_conf { notifier_type: "multicast" }
  communication_mode {
    same_proc: INTRA
    diff_proc: RTPS
    diff_host: RTPS
  }
  slow_consumer_policy: DROP
}
run_mode_conf {
  run_mode: MODE_REALITY
  clock_mode: MODE_CYBER
}
scheduler_conf {
  routine_num: 100
  default_proc_num: 16
}
""")
    return os.path.join(root, "cyber"), root


def _publisher(node_name, channel_name, service_name):
    cyber.init("cyber_tools_discovery_publisher")
    node = cyber.Node(node_name)
    writer = node.create_writer(channel_name, ChatterBenchmark, 8)
    node.create_service(
        service_name,
        ChatterBenchmark,
        ChatterBenchmark,
        lambda request: ChatterBenchmark(seq=request.seq, content="service-response"),
    )
    message = ChatterBenchmark(content="cross-process-tool-message")
    print("READY", flush=True)
    sequence = 0
    try:
        while cyber.ok():
            message.seq = sequence
            writer.write(message)
            sequence += 1
            time.sleep(0.1)
    finally:
        cyber.shutdown()


def _wait_for_output(command, expected, timeout=10):
    process = subprocess.Popen(
        command,
        env={**os.environ, "PYTHONUNBUFFERED": "1"},
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
    )
    output = ""
    try:
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            ready, _, _ = select.select([process.stdout], [], [], 0.2)
            if ready:
                line = process.stdout.readline()
                if not line and process.poll() is not None:
                    break
                output += line
                if expected in output:
                    return output
        stderr = process.stderr.read() if process.poll() is not None else ""
        raise AssertionError(
            "expected {!r} in output {!r}; stderr={!r}".format(expected, output, stderr)
        )
    finally:
        process.terminate()
        process.wait(timeout=5)
        process.stdout.close()
        process.stderr.close()


def _stop_with_sigint(process, timeout):
    if process.poll() is None:
        try:
            process.send_signal(signal.SIGINT)
        except ProcessLookupError:
            pass
    try:
        return process.communicate(timeout=timeout)
    except subprocess.TimeoutExpired:
        try:
            process.kill()
        except ProcessLookupError:
            pass
        stdout, stderr = process.communicate()
        raise AssertionError(
            "process {} did not exit within {} seconds after SIGINT; "
            "killed exact PID and drained output; stdout={!r}, stderr={!r}".format(
                process.pid, timeout, stdout, stderr
            )
        )


def _terminate_process(process, timeout=5):
    if process.poll() is None:
        process.terminate()
    try:
        process.wait(timeout=timeout)
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait()
    if process.stdout is not None:
        process.stdout.close()
    if process.stderr is not None:
        process.stderr.close()


def _run_until_contains(command, expected, timeout=30):
    deadline = time.monotonic() + timeout
    last_result = None
    while time.monotonic() < deadline:
        last_result = subprocess.run(
            command,
            capture_output=True,
            text=True,
            timeout=10,
        )
        if expected in last_result.stdout:
            return last_result.stdout
        time.sleep(0.2)
    raise AssertionError(
        "expected {!r} in output {!r}; returncode={!r}; stderr={!r}".format(
            expected,
            last_result.stdout,
            last_result.returncode,
            last_result.stderr,
        )
    )


def _run_until_missing(command, unexpected, timeout=15):
    deadline = time.monotonic() + timeout
    last_result = None
    while time.monotonic() < deadline:
        last_result = subprocess.run(
            command,
            capture_output=True,
            text=True,
            timeout=10,
        )
        if unexpected not in last_result.stdout:
            return last_result.stdout
        time.sleep(0.2)
    raise AssertionError(
        "unexpected {!r} remained in output {!r}; returncode={!r}; "
        "stderr={!r}".format(
            unexpected,
            last_result.stdout,
            last_result.returncode,
            last_result.stderr,
        )
    )


def _assert_output_missing(command, unexpected, duration=2):
    deadline = time.monotonic() + duration
    while time.monotonic() < deadline:
        result = subprocess.run(
            command,
            capture_output=True,
            text=True,
            timeout=10,
        )
        if unexpected in result.stdout:
            raise AssertionError(
                "unexpected {!r} found in output {!r}; stderr={!r}".format(
                    unexpected, result.stdout, result.stderr
                )
            )
        time.sleep(0.2)


def _drain_pty(master_fd):
    while True:
        try:
            ready, _, _ = select.select([master_fd], [], [], 0.2)
            if ready and not os.read(master_fd, 4096):
                return
        except OSError:
            return


def _write_fake_mainboard(path, label):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    script = """#!/usr/bin/env python3
import os
import signal
import sys
import time

label = "__LABEL__"
mode = os.environ.get("CYBER_LAUNCH_TEST_MODE", "run")
log_path = os.environ["CYBER_LAUNCH_TEST_LOG"]

def record(message):
    with open(log_path, "a") as output:
        output.write(message + "\\n")

record("start {} pid={} args={}".format(
    label, os.getpid(), " ".join(sys.argv[1:])))

if mode in ("fail", "success"):
    time.sleep(0.2)
    sys.exit(23 if mode == "fail" else 0)

if mode == "respawn":
    counter_path = os.environ["CYBER_LAUNCH_TEST_COUNTER"]
    with open(counter_path, "a+") as counter:
        counter.seek(0)
        count = int(counter.read() or "0") + 1
        counter.seek(0)
        counter.truncate()
        counter.write(str(count))
    if count == 1:
        sys.exit(23)

def handle_signal(signum, frame):
    record("signal {} {}".format(label, signal.Signals(signum).name))
    if mode != "ignore":
        sys.exit(0)

signal.signal(signal.SIGINT, handle_signal)
signal.signal(signal.SIGTERM, handle_signal)
while True:
    time.sleep(0.05)
""".replace("__LABEL__", label)
    with open(path, "w") as output:
        output.write(script)
    os.chmod(path, 0o755)


def _write_mainboard_launch(path, exception_handler=None, binary=None):
    handler = ""
    if exception_handler:
        handler = "<exception_handler>{}</exception_handler>".format(exception_handler)
    with open(path, "w") as launch:
        launch.write(
            """<launch>
  <module>
    <name>fixture-mainboard</name>
    <dag_conf>fixture.dag</dag_conf>
    <process_name>{}</process_name>
    {}
    {}
  </module>
</launch>
""".format(
                binary or "fixture-mainboard",
                "<type>binary</type>" if binary else "",
                handler,
            )
        )


def _wait_for_file_text(path, expected, timeout=5):
    deadline = time.monotonic() + timeout
    content = ""
    while time.monotonic() < deadline:
        try:
            with open(path) as output:
                content = output.read()
        except FileNotFoundError:
            pass
        if expected in content:
            return content
        time.sleep(0.02)
    raise AssertionError(
        "expected {!r} in file {!r}; content={!r}".format(expected, path, content)
    )


class CyberToolsDiscoveryTest(unittest.TestCase):
    def test_recorder_help_exits_successfully(self):
        result = subprocess.run(
            [_tool_path("cyber_recorder", "cyber_recorder"), "--help"],
            capture_output=True,
            text=True,
            timeout=10,
        )
        self.assertEqual(0, result.returncode, result.stderr)
        self.assertIn("usage: cyber_recorder", result.stdout)

    def test_in_process_and_cross_process_discovery(self):
        suffix = str(os.getpid())
        in_process_channel = "/tests/tools/in_process_" + suffix
        received = threading.Event()

        reader_node = cyber.Node("tools_in_process_reader_" + suffix)
        reader_node.create_reader(
            in_process_channel,
            ChatterBenchmark,
            lambda message: (
                received.set() if message.content == "in-process-tool-message" else None
            ),
        )
        writer_node = cyber.Node("tools_in_process_writer_" + suffix)
        writer = writer_node.create_writer(in_process_channel, ChatterBenchmark, 8)
        message = ChatterBenchmark(content="in-process-tool-message")
        deadline = time.monotonic() + 5
        while not received.is_set() and time.monotonic() < deadline:
            writer.write(message)
            received.wait(0.05)
        self.assertTrue(received.is_set(), "in-process message was not received")

        node_name = "tools_cross_process_writer_" + suffix
        channel_name = "/tests/tools/cross_process_" + suffix
        publisher = subprocess.Popen(
            [
                sys.executable,
                os.path.abspath(__file__),
                "--publisher",
                node_name,
                channel_name,
                "tools_service_" + suffix,
            ],
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            text=True,
        )
        try:
            ready, _, _ = select.select([publisher.stdout], [], [], 10)
            self.assertTrue(ready, "publisher did not become ready")
            self.assertEqual("READY", publisher.stdout.readline().strip())

            _run_until_contains(
                [_tool_path("cyber_node", "cyber_node"), "list"],
                node_name,
            )

            _run_until_contains(
                [_tool_path("cyber_node", "cyber_node"), "info", node_name],
                channel_name,
            )

            _run_until_contains(
                [_tool_path("cyber_channel", "cyber_channel"), "list"],
                channel_name,
            )

            _run_until_contains(
                [
                    _tool_path("cyber_channel", "cyber_channel"),
                    "info",
                    channel_name,
                ],
                node_name,
            )

            _run_until_contains(
                [
                    _tool_path("cyber_channel", "cyber_channel"),
                    "type",
                    channel_name,
                ],
                ChatterBenchmark.DESCRIPTOR.full_name,
            )

            service_name = "tools_service_" + suffix
            _run_until_contains(
                [_tool_path("cyber_service", "cyber_service"), "list"],
                service_name,
            )

            _run_until_contains(
                [
                    _tool_path("cyber_service", "cyber_service"),
                    "info",
                    service_name,
                ],
                node_name,
            )

            _wait_for_output(
                [
                    _tool_path("cyber_channel", "cyber_channel"),
                    "echo",
                    channel_name,
                ],
                "cross-process-tool-message",
            )

            _wait_for_output(
                [
                    _tool_path("cyber_channel", "cyber_channel"),
                    "hz",
                    "-w",
                    "10",
                    channel_name,
                ],
                "average rate:",
            )
            _wait_for_output(
                [
                    _tool_path("cyber_channel", "cyber_channel"),
                    "bw",
                    "-w",
                    "10",
                    channel_name,
                ],
                "average:",
            )
        finally:
            _terminate_process(publisher)

    def test_recorder_records_and_replays_across_processes(self):
        suffix = str(os.getpid())
        node_name = "tools_recorder_writer_" + suffix
        channel_name = "/tests/tools/recorder_" + suffix
        service_name = "tools_recorder_service_" + suffix
        output_dir = tempfile.mkdtemp(prefix="cyber_recorder_e2e_")
        record_path = os.path.join(output_dir, "capture.record")
        publisher = subprocess.Popen(
            [
                sys.executable,
                os.path.abspath(__file__),
                "--publisher",
                node_name,
                channel_name,
                service_name,
            ],
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            text=True,
        )
        recorder = None
        recorder_log = tempfile.TemporaryFile(mode="w+")
        publisher_running = True
        try:
            ready, _, _ = select.select([publisher.stdout], [], [], 10)
            self.assertTrue(ready, "publisher did not become ready")
            self.assertEqual("READY", publisher.stdout.readline().strip())

            recorder = subprocess.Popen(
                [
                    _tool_path("cyber_recorder", "cyber_recorder"),
                    "record",
                    "-o",
                    record_path,
                    "-c",
                    channel_name,
                ],
                stdout=recorder_log,
                stderr=subprocess.STDOUT,
                text=True,
            )
            _run_until_contains(
                [
                    _tool_path("cyber_channel", "cyber_channel"),
                    "info",
                    channel_name,
                ],
                "cyber_recorder_record_{}".format(recorder.pid),
            )
            deadline = time.monotonic() + 15.0
            recorded_output = ""
            while time.monotonic() < deadline:
                recorder_log.seek(0)
                recorded_output = recorder_log.read()
                if re.search(
                    r"Progress:\s*[1-9]\d*\s+channels,\s*[1-9]\d*\s+messages",
                    recorded_output,
                ):
                    break
                if recorder.poll() is not None:
                    break
                time.sleep(0.1)
            self.assertRegex(
                recorded_output,
                r"Progress:\s*[1-9]\d*\s+channels,\s*[1-9]\d*\s+messages",
                "cyber_recorder did not capture messages before SIGINT",
            )
            recorder.send_signal(signal.SIGINT)
            recorder.wait(timeout=15)
            recorder_log.seek(0)
            self.assertEqual(0, recorder.returncode, recorder_log.read())
            if not os.path.isfile(record_path):
                record_path += ".00000"
            self.assertTrue(os.path.isfile(record_path))
            self.assertGreater(os.path.getsize(record_path), 0)
            publisher.terminate()
            publisher.wait(timeout=5)
            publisher_running = False

            info = subprocess.run(
                [_tool_path("cyber_recorder", "cyber_recorder"), "info", record_path],
                capture_output=True,
                check=True,
                text=True,
                timeout=15,
            )
            self.assertIn(channel_name, info.stdout)

            info_json_proc = subprocess.run(
                [
                    _tool_path("cyber_recorder", "cyber_recorder"),
                    "info",
                    "--json",
                    record_path,
                ],
                capture_output=True,
                check=True,
                text=True,
                timeout=15,
            )
            rec_meta = json.loads(info_json_proc.stdout)
            self.assertTrue(rec_meta["is_complete"])
            self.assertGreater(rec_meta["message_number"], 0)
            self.assertIn(channel_name, [c["name"] for c in rec_meta["channels"]])

            split_path = os.path.join(output_dir, "split.record")
            subprocess.run(
                [
                    _tool_path("cyber_recorder", "cyber_recorder"),
                    "split",
                    "-f",
                    record_path,
                    "-o",
                    split_path,
                    "-c",
                    channel_name,
                ],
                check=True,
                timeout=15,
            )
            if not os.path.isfile(split_path):
                split_path += ".00000"
            self.assertTrue(os.path.isfile(split_path))
            split_meta = json.loads(
                subprocess.run(
                    [
                        _tool_path("cyber_recorder", "cyber_recorder"),
                        "info",
                        "--json",
                        split_path,
                    ],
                    capture_output=True,
                    check=True,
                    text=True,
                    timeout=15,
                ).stdout
            )
            self.assertTrue(split_meta["is_complete"])
            self.assertEqual(split_meta["message_number"], rec_meta["message_number"])
            self.assertIn(channel_name, [c["name"] for c in split_meta["channels"]])

            recovered_path = os.path.join(output_dir, "recovered.record")
            subprocess.run(
                [
                    _tool_path("cyber_recorder", "cyber_recorder"),
                    "recover",
                    "-f",
                    record_path,
                    "-o",
                    recovered_path,
                ],
                check=True,
                timeout=15,
            )
            self.assertTrue(os.path.isfile(recovered_path))
            recovered_meta = json.loads(
                subprocess.run(
                    [
                        _tool_path("cyber_recorder", "cyber_recorder"),
                        "info",
                        "--json",
                        recovered_path,
                    ],
                    capture_output=True,
                    check=True,
                    text=True,
                    timeout=15,
                ).stdout
            )
            self.assertTrue(recovered_meta["is_complete"])
            self.assertEqual(
                recovered_meta["message_number"], rec_meta["message_number"]
            )
            self.assertIn(
                channel_name, [c["name"] for c in recovered_meta["channels"]]
            )

            replayed = threading.Event()
            reader_node = cyber.Node("tools_replay_reader_" + suffix)
            reader_node.create_reader(
                channel_name,
                ChatterBenchmark,
                lambda message: (
                    replayed.set()
                    if message.content == "cross-process-tool-message"
                    else None
                ),
            )
            _run_until_contains(
                [
                    _tool_path("cyber_channel", "cyber_channel"),
                    "info",
                    channel_name,
                ],
                "tools_replay_reader_" + suffix,
            )
            player = subprocess.Popen(
                [
                    _tool_path("cyber_recorder", "cyber_recorder"),
                    "play",
                    "-f",
                    record_path,
                    "-l",
                    "-p",
                    "1",
                ],
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
            )
            try:
                self.assertTrue(replayed.wait(15), "record replay was not received")
                player.send_signal(signal.SIGINT)
                player.wait(timeout=20)
                self.assertEqual(0, player.returncode, player.stderr.read())
            finally:
                if player.poll() is None:
                    player.send_signal(signal.SIGINT)
                    player.wait(timeout=5)
                player.stdout.close()
                player.stderr.close()
        finally:
            if recorder is not None:
                if recorder.poll() is None:
                    recorder.send_signal(signal.SIGINT)
                    recorder.wait(timeout=5)
            recorder_log.close()
            if publisher_running:
                publisher.terminate()
                publisher.wait(timeout=5)
            if publisher.stdout is not None:
                publisher.stdout.close()
            if publisher.stderr is not None:
                publisher.stderr.close()
            shutil.rmtree(output_dir)

    def test_monitor_and_launch_lifecycle(self):
        monitor = subprocess.run(
            [_tool_path("cyber_monitor", "cyber_monitor"), "-h"],
            capture_output=True,
            check=True,
            text=True,
            timeout=10,
        )
        self.assertIn("Usage:", monitor.stdout)

        suffix = str(os.getpid())
        node_name = "tools_monitor_writer_" + suffix
        channel_name = "/tests/tools/monitor_" + suffix
        service_name = "tools_monitor_service_" + suffix
        publisher = subprocess.Popen(
            [
                sys.executable,
                os.path.abspath(__file__),
                "--publisher",
                node_name,
                channel_name,
                service_name,
            ],
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            text=True,
        )
        try:
            ready, _, _ = select.select([publisher.stdout], [], [], 10)
            self.assertTrue(ready, "publisher did not become ready")
            self.assertEqual("READY", publisher.stdout.readline().strip())

            master_fd, slave_fd = pty.openpty()
            monitor_proc = subprocess.Popen(
                [_tool_path("cyber_monitor", "cyber_monitor"), "-c", channel_name],
                env={
                    **os.environ,
                    "TERM": "xterm",
                    "TERMINFO": "/lib/terminfo/",
                },
                stdin=slave_fd,
                stdout=slave_fd,
                stderr=slave_fd,
                close_fds=True,
            )
            os.close(slave_fd)
            drain_thread = threading.Thread(
                target=_drain_pty, args=(master_fd,), daemon=True
            )
            drain_thread.start()
            monitor_reader = "MonitorReader{}".format(monitor_proc.pid)
            channel_info_command = [
                _tool_path("cyber_channel", "cyber_channel"),
                "info",
                channel_name,
            ]
            second_publisher = None
            try:
                _run_until_contains(
                    channel_info_command,
                    monitor_reader,
                )

                # Close the selected channel, then try to enter it while closed.
                os.write(master_fd, b" \n")
                _run_until_missing(
                    channel_info_command,
                    monitor_reader,
                )
                _assert_output_missing(
                    channel_info_command,
                    monitor_reader,
                    duration=15,
                )

                second_node_name = node_name + "_joined"
                second_publisher = subprocess.Popen(
                    [
                        sys.executable,
                        os.path.abspath(__file__),
                        "--publisher",
                        second_node_name,
                        channel_name,
                        service_name + "_joined",
                    ],
                    stdout=subprocess.PIPE,
                    stderr=subprocess.DEVNULL,
                    text=True,
                )
                ready, _, _ = select.select([second_publisher.stdout], [], [], 10)
                self.assertTrue(ready, "second publisher did not become ready")
                self.assertEqual("READY", second_publisher.stdout.readline().strip())
                _run_until_contains(
                    channel_info_command,
                    second_node_name,
                )
                _assert_output_missing(
                    channel_info_command,
                    monitor_reader,
                )

                # A later manual toggle must re-enable and enter the channel.
                os.write(master_fd, b" \n")
                _run_until_contains(
                    channel_info_command,
                    monitor_reader,
                )
            finally:
                try:
                    if second_publisher is not None:
                        _terminate_process(second_publisher)
                finally:
                    try:
                        _stop_with_sigint(monitor_proc, timeout=10)
                    finally:
                        os.close(master_fd)
                        drain_thread.join(timeout=1)
            self.assertEqual(
                0,
                monitor_proc.returncode,
                "cyber_monitor failed on SIGINT",
            )
        finally:
            _terminate_process(publisher)

        launch_dir = tempfile.mkdtemp(
            prefix="cyber_launch_e2e_", dir=os.environ.get("TEST_TMPDIR")
        )
        launch_file = os.path.join(launch_dir, "tools.launch")
        with open(launch_file, "w") as launch:
            launch.write("""<launch>
  <environment><TOOLS_LAUNCH_TEST>enabled</TOOLS_LAUNCH_TEST></environment>
  <module>
    <name>tools-launch-sleeper</name>
    <dag_conf>unused</dag_conf>
    <process_name>/bin/sleep 30</process_name>
    <type>binary</type>
  </module>
</launch>
""")
        launcher = subprocess.Popen(
            [_tool_path("cyber_launch", "cyber_launch"), "start", launch_file],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        try:
            time.sleep(2)
            self.assertIsNone(launcher.poll())
            stopped = subprocess.run(
                [
                    _tool_path("cyber_launch", "cyber_launch"),
                    "stop",
                    launch_file,
                ],
                capture_output=True,
                text=True,
                timeout=10,
            )
            self.assertEqual(0, stopped.returncode, stopped.stderr)
            launcher.wait(timeout=10)
            self.assertEqual(0, launcher.returncode, launcher.stderr.read())
        finally:
            if launcher.poll() is None:
                launcher.send_signal(signal.SIGINT)
                launcher.wait(timeout=5)
            launcher.stdout.close()
            launcher.stderr.close()
            shutil.rmtree(launch_dir)

    def test_cyber_launch_uses_runtime_mainboard_and_maps_sigterm(self):
        test_dir = tempfile.mkdtemp(
            prefix="cyber_launch_runtime_",
            dir=os.environ.get("TEST_TMPDIR"),
        )
        self.addCleanup(shutil.rmtree, test_dir)
        runtime_root = os.path.join(test_dir, "runtime")
        runtime_mainboard = os.path.join(runtime_root, "bin", "mainboard")
        decoy_mainboard = os.path.join(test_dir, "path", "mainboard")
        _write_fake_mainboard(runtime_mainboard, "runtime")
        _write_fake_mainboard(decoy_mainboard, "path")

        log_path = os.path.join(test_dir, "mainboard.log")
        launch_file = os.path.join(test_dir, "fixture.launch")
        _write_mainboard_launch(launch_file)
        env = {
            **os.environ,
            "WHEELOS_RUNTIME_ROOT": runtime_root,
            "CYBER_LAUNCH_TEST_LOG": log_path,
            "CYBER_LAUNCH_TEST_MODE": "run",
            "PATH": os.path.join(test_dir, "path") + os.pathsep + os.environ["PATH"],
            "TMPDIR": test_dir,
        }
        launcher = subprocess.Popen(
            [
                _tool_path("cyber_launch", "cyber_launch"),
                "start",
                launch_file,
            ],
            env=env,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        self.addCleanup(_terminate_process, launcher)
        try:
            output = _wait_for_file_text(log_path, "start runtime pid=")
            self.assertNotIn("start path pid=", output)
            launcher.send_signal(signal.SIGTERM)
            _, stderr = launcher.communicate(timeout=10)
            self.assertEqual(0, launcher.returncode, stderr)
            output = _wait_for_file_text(log_path, "signal runtime SIGINT")
            self.assertNotIn("signal runtime SIGTERM", output)
        finally:
            if launcher.poll() is None:
                launcher.send_signal(signal.SIGKILL)
                launcher.wait(timeout=5)

    def test_cyber_launch_rejects_unusable_deployed_mainboard(self):
        test_dir = tempfile.mkdtemp(
            prefix="cyber_launch_invalid_runtime_",
            dir=os.environ.get("TEST_TMPDIR"),
        )
        self.addCleanup(shutil.rmtree, test_dir)
        runtime_root = os.path.join(test_dir, "runtime")
        mainboard = os.path.join(runtime_root, "bin", "mainboard")
        os.makedirs(os.path.dirname(mainboard))
        with open(mainboard, "w") as output:
            output.write("#!/bin/sh\n")
        os.chmod(mainboard, 0o644)
        result = subprocess.run(
            [
                _tool_path("cyber_launch", "cyber_launch"),
                "--help",
            ],
            env={
                **os.environ,
                "WHEELOS_RUNTIME_ROOT": runtime_root,
            },
            capture_output=True,
            text=True,
            timeout=5,
        )
        self.assertNotEqual(0, result.returncode)
        self.assertIn(
            "WHEELOS_RUNTIME_ROOT mainboard is not an executable file",
            result.stderr,
        )

    def test_cyber_launch_missing_runtime_mainboard_never_uses_path(self):
        with tempfile.TemporaryDirectory(
            prefix="cyber_launch_missing_runtime_",
            dir=os.environ.get("TEST_TMPDIR"),
        ) as directory:
            runtime = os.path.join(directory, "runtime")
            os.makedirs(runtime)
            _write_fake_mainboard(os.path.join(directory, "mainboard"), "ambient")
            result = subprocess.run(
                [_tool_path("cyber_launch", "cyber_launch"), "--help"],
                env={
                    **os.environ,
                    "WHEELOS_RUNTIME_ROOT": runtime,
                    "PATH": directory + os.pathsep + os.environ["PATH"],
                },
                capture_output=True,
                text=True,
                timeout=5,
            )
            self.assertNotEqual(result.returncode, 0)
            self.assertIn(
                "WHEELOS_RUNTIME_ROOT mainboard is not an executable file",
                result.stderr,
            )

    def test_cyber_launch_required_child_failure_is_nonzero(self, binary=False):
        test_dir = tempfile.mkdtemp(
            prefix="cyber_launch_failure_",
            dir=os.environ.get("TEST_TMPDIR"),
        )
        self.addCleanup(shutil.rmtree, test_dir)
        runtime_root = os.path.join(test_dir, "runtime")
        _write_fake_mainboard(os.path.join(runtime_root, "bin", "mainboard"), "runtime")
        log_path = os.path.join(test_dir, "mainboard.log")
        launch_file = os.path.join(test_dir, "fixture.launch")
        _write_mainboard_launch(
            launch_file,
            binary=(os.path.join(runtime_root, "bin", "mainboard") if binary else None),
        )
        result = subprocess.run(
            [
                _tool_path("cyber_launch", "cyber_launch"),
                "start",
                launch_file,
            ],
            env={
                **os.environ,
                "WHEELOS_RUNTIME_ROOT": runtime_root,
                "CYBER_LAUNCH_TEST_LOG": log_path,
                "CYBER_LAUNCH_TEST_MODE": "fail",
                "TMPDIR": test_dir,
            },
            capture_output=True,
            text=True,
            timeout=10,
        )
        self.assertNotEqual(0, result.returncode, result.stderr)
        output = _wait_for_file_text(log_path, "start runtime")
        self.assertIn("start runtime pid=", output)

    def test_cyber_launch_clean_child_exit_has_clean_atexit(self):
        test_dir = tempfile.mkdtemp(
            prefix="cyber_launch_clean_exit_",
            dir=os.environ.get("TEST_TMPDIR"),
        )
        self.addCleanup(shutil.rmtree, test_dir)
        runtime_root = os.path.join(test_dir, "runtime")
        _write_fake_mainboard(os.path.join(runtime_root, "bin", "mainboard"), "runtime")
        log_path = os.path.join(test_dir, "mainboard.log")
        launch_file = os.path.join(test_dir, "fixture.launch")
        _write_mainboard_launch(launch_file)
        result = subprocess.run(
            [
                _tool_path("cyber_launch", "cyber_launch"),
                "start",
                launch_file,
            ],
            env={
                **os.environ,
                "WHEELOS_RUNTIME_ROOT": runtime_root,
                "CYBER_LAUNCH_TEST_LOG": log_path,
                "CYBER_LAUNCH_TEST_MODE": "success",
                "TMPDIR": test_dir,
            },
            capture_output=True,
            text=True,
            timeout=10,
        )
        self.assertEqual(0, result.returncode, result.stderr)
        self.assertNotIn("SystemExit", result.stderr)

    def test_cyber_diag_and_missing_target_exit_codes(self):
        diag_proc = subprocess.run(
            [
                _tool_path("cyber_diag", "cyber_diag"),
                "--check",
                "env,ipc,net,disk",
                "--json",
            ],
            capture_output=True,
            text=True,
            timeout=10,
        )
        self.assertEqual(0, diag_proc.returncode, diag_proc.stderr + diag_proc.stdout)
        diag_payload = json.loads(diag_proc.stdout)
        self.assertIn(diag_payload["status"], ("ok", "warn"))
        self.assertGreater(diag_payload["summary"]["pass"], 0)

        for cmd in (
            [
                _tool_path("cyber_channel", "cyber_channel"),
                "info",
                "/tests/nonexistent_channel",
            ],
            [
                _tool_path("cyber_node", "cyber_node"),
                "info",
                "tests_nonexistent_node",
            ],
            [
                _tool_path("cyber_service", "cyber_service"),
                "info",
                "tests_nonexistent_service",
            ],
        ):
            missing = subprocess.run(
                cmd, capture_output=True, text=True, timeout=15
            )
            self.assertNotEqual(0, missing.returncode, f"expected nonzero for {cmd}")

    def test_recorder_config_and_channel_find_e2e(self):
        suffix = str(os.getpid())
        keep_channel = "/tests/cfg/keep_" + suffix
        drop_channel = "/tests/cfg/drop_" + suffix
        output_dir = tempfile.mkdtemp(
            prefix="cyber_recorder_cfg_e2e_",
            dir=os.environ.get("TEST_TMPDIR"),
        )
        self.addCleanup(shutil.rmtree, output_dir, ignore_errors=True)
        cfg_path = os.path.join(output_dir, "recorder.yaml")
        with open(cfg_path, "w") as cfg:
            cfg.write(
                f"""version: 1
subscription:
  default_action: include
  selectors:
    - name: exclude_drop
      match:
        type: regex
        pattern: "^/tests/cfg/drop_.*$"
      action: exclude
policies:
  default:
    policy:
      compression: none
"""
            )
        pub_keep = subprocess.Popen(
            [
                sys.executable,
                os.path.abspath(__file__),
                "--publisher",
                "cfg_keep_pub_" + suffix,
                keep_channel,
                "cfg_keep_svc_" + suffix,
            ],
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            text=True,
        )
        pub_drop = subprocess.Popen(
            [
                sys.executable,
                os.path.abspath(__file__),
                "--publisher",
                "cfg_drop_pub_" + suffix,
                drop_channel,
                "cfg_drop_svc_" + suffix,
            ],
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            text=True,
        )
        self.addCleanup(_terminate_process, pub_keep)
        self.addCleanup(_terminate_process, pub_drop)
        for p in (pub_keep, pub_drop):
            ready, _, _ = select.select([p.stdout], [], [], 10)
            self.assertTrue(ready, "publisher did not become ready")
            self.assertEqual("READY", p.stdout.readline().strip())

        find_proc = subprocess.run(
            [
                _tool_path("cyber_channel", "cyber_channel"),
                "find",
                "apollo.cyber.proto.ChatterBenchmark",
            ],
            capture_output=True,
            text=True,
            timeout=15,
        )
        self.assertEqual(0, find_proc.returncode, find_proc.stderr + find_proc.stdout)
        self.assertIn(keep_channel, find_proc.stdout)

        find_missing = subprocess.run(
            [
                _tool_path("cyber_channel", "cyber_channel"),
                "find",
                "apollo.test.DoesNotExist",
            ],
            capture_output=True,
            text=True,
            timeout=15,
        )
        self.assertNotEqual(0, find_missing.returncode)

        rec_path = os.path.join(output_dir, "cfg.record")
        with tempfile.TemporaryFile("w+") as rec_log:
            rec = subprocess.Popen(
                [
                    _tool_path("cyber_recorder", "cyber_recorder"),
                    "record",
                    "--config",
                    cfg_path,
                    "-o",
                    rec_path,
                ],
                stdout=rec_log,
                stderr=subprocess.STDOUT,
                text=True,
            )
            try:
                deadline = time.monotonic() + 15
                while time.monotonic() < deadline:
                    rec_log.seek(0)
                    if re.search(
                        r"Progress:\s*[1-9]\d*\s+channels,\s*[1-9]\d*\s+messages",
                        rec_log.read(),
                    ):
                        break
                    time.sleep(0.1)
                rec.send_signal(signal.SIGINT)
                rec.wait(timeout=15)
                self.assertEqual(0, rec.returncode)
            finally:
                if rec.poll() is None:
                    rec.send_signal(signal.SIGINT)
                    rec.wait(timeout=5)
        if not os.path.isfile(rec_path):
            rec_path += ".00000"
        self.assertTrue(os.path.isfile(rec_path))
        meta = json.loads(
            subprocess.run(
                [
                    _tool_path("cyber_recorder", "cyber_recorder"),
                    "info",
                    "--json",
                    rec_path,
                ],
                capture_output=True,
                check=True,
                text=True,
                timeout=15,
            ).stdout
        )
        recorded_channels = [c["name"] for c in meta["channels"]]
        self.assertTrue(meta["is_complete"])
        self.assertIn(keep_channel, recorded_channels)
        self.assertNotIn(drop_channel, recorded_channels)

    def test_cyber_launch_binary_failure_is_nonzero(self):
        self.test_cyber_launch_required_child_failure_is_nonzero(binary=True)

    def test_cyber_launch_binary_respawns_configured_child(self):
        self.test_cyber_launch_respawns_configured_child(binary=True)

    def test_cyber_launch_respawns_configured_child(self, binary=False):
        test_dir = tempfile.mkdtemp(
            prefix="cyber_launch_respawn_",
            dir=os.environ.get("TEST_TMPDIR"),
        )
        self.addCleanup(shutil.rmtree, test_dir)
        runtime_root = os.path.join(test_dir, "runtime")
        _write_fake_mainboard(os.path.join(runtime_root, "bin", "mainboard"), "runtime")
        log_path = os.path.join(test_dir, "mainboard.log")
        counter_path = os.path.join(test_dir, "starts")
        launch_file = os.path.join(test_dir, "fixture.launch")
        _write_mainboard_launch(
            launch_file,
            exception_handler="respawn",
            binary=(os.path.join(runtime_root, "bin", "mainboard") if binary else None),
        )
        launcher = subprocess.Popen(
            [
                _tool_path("cyber_launch", "cyber_launch"),
                "start",
                launch_file,
            ],
            env={
                **os.environ,
                "WHEELOS_RUNTIME_ROOT": runtime_root,
                "CYBER_LAUNCH_TEST_LOG": log_path,
                "CYBER_LAUNCH_TEST_MODE": "respawn",
                "CYBER_LAUNCH_TEST_COUNTER": counter_path,
                "TMPDIR": test_dir,
            },
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        self.addCleanup(_terminate_process, launcher)
        try:
            output = _wait_for_file_text(log_path, "start runtime pid=", timeout=10)
            deadline = time.monotonic() + 10
            while time.monotonic() < deadline:
                with open(log_path) as log:
                    output = log.read()
                if output.count("start runtime pid=") >= 2:
                    break
                time.sleep(0.02)
            self.assertGreaterEqual(output.count("start runtime pid="), 2)
            time.sleep(0.6)
            self.assertIsNone(launcher.poll())
            with open(log_path) as log:
                self.assertNotIn("signal runtime", log.read())
            launcher.send_signal(signal.SIGINT)
            _, stderr = launcher.communicate(timeout=10)
            self.assertEqual(0, launcher.returncode, stderr)
            output = _wait_for_file_text(log_path, "signal runtime SIGINT")
            self.assertIn("signal runtime SIGINT", output)
        finally:
            if launcher.poll() is None:
                launcher.send_signal(signal.SIGKILL)
                launcher.wait(timeout=5)

    def test_cyber_launch_bounds_shutdown_and_reaps_child(self):
        test_dir = tempfile.mkdtemp(
            prefix="cyber_launch_shutdown_",
            dir=os.environ.get("TEST_TMPDIR"),
        )
        self.addCleanup(shutil.rmtree, test_dir)
        runtime_root = os.path.join(test_dir, "runtime")
        _write_fake_mainboard(os.path.join(runtime_root, "bin", "mainboard"), "runtime")
        log_path = os.path.join(test_dir, "mainboard.log")
        launch_file = os.path.join(test_dir, "fixture.launch")
        _write_mainboard_launch(launch_file)
        launcher = subprocess.Popen(
            [
                _tool_path("cyber_launch", "cyber_launch"),
                "start",
                launch_file,
            ],
            env={
                **os.environ,
                "WHEELOS_RUNTIME_ROOT": runtime_root,
                "CYBER_LAUNCH_TEST_LOG": log_path,
                "CYBER_LAUNCH_TEST_MODE": "ignore",
                "TMPDIR": test_dir,
            },
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        self.addCleanup(_terminate_process, launcher)
        child_pid = None
        try:
            output = _wait_for_file_text(log_path, "start runtime pid=")
            start_line = next(
                line
                for line in output.splitlines()
                if line.startswith("start runtime pid=")
            )
            child_pid = int(start_line.split("pid=", 1)[1].split()[0])
            started_at = time.monotonic()
            launcher.send_signal(signal.SIGTERM)
            _, stderr = launcher.communicate(timeout=12)
            self.assertLess(time.monotonic() - started_at, 12)
            self.assertEqual(0, launcher.returncode, stderr)
            output = _wait_for_file_text(log_path, "signal runtime SIGTERM")
            self.assertIn("signal runtime SIGINT", output)
            with self.assertRaises(ProcessLookupError):
                os.kill(child_pid, 0)
        finally:
            if launcher.poll() is None:
                if child_pid is not None:
                    try:
                        os.kill(child_pid, signal.SIGKILL)
                    except ProcessLookupError:
                        pass
                launcher.send_signal(signal.SIGKILL)
                launcher.wait(timeout=5)


if __name__ == "__main__":
    if len(sys.argv) == 5 and sys.argv[1] == "--publisher":
        _publisher(sys.argv[2], sys.argv[3], sys.argv[4])
    else:
        os.environ["PYTHONPATH"] = os.pathsep.join(
            [*sys.path, os.environ.get("PYTHONPATH", "")]
        )
        os.environ.setdefault("CYBER_IP", "127.0.0.1")
        os.environ.setdefault("CYBER_DOMAIN_ID", str(100 + os.getpid() % 100))
        cyber_path, temp_root = _write_rtps_config()
        os.environ["WHEELOS_RUNTIME_ROOT"] = cyber_path
        os.environ["TMPDIR"] = temp_root
        tempfile.tempdir = temp_root
        cyber.init("cyber_tools_discovery_test")
        try:
            unittest.main()
        finally:
            cyber.shutdown()
            shutil.rmtree(temp_root)
