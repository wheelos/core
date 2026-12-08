"""Verify the assembled monitor works without inherited terminal settings."""

import errno
import os
import pty
import select
import shutil
import subprocess
import time
import unittest
import uuid
from pathlib import Path


class RuntimeMonitorTest(unittest.TestCase):
    def test_monitor_with_unset_term_and_terminfo(self):
        temporary = Path(".runtime-monitor-" + uuid.uuid4().hex).resolve()
        temporary.mkdir()
        self.addCleanup(shutil.rmtree, temporary)
        root = temporary / "core"
        shutil.copytree(Path(__file__).parent.parent / "core", root)
        for path, _, _ in os.walk(root):
            Path(path).chmod(0o755)
        commands = (
            [
                "bash",
                "-c",
                'source "$1/bin/setup.bash" && cyber_monitor',
                "test",
                str(root),
            ],
        )
        for command in commands:
            with self.subTest(command=command):
                master, slave = pty.openpty()
                process = subprocess.Popen(
                    command,
                    stdin=slave,
                    stdout=slave,
                    stderr=slave,
                    env={
                        "PATH": os.environ["PATH"],
                        "CYBER_DOMAIN_ID": str(100 + os.getpid() % 100),
                    },
                )
                os.close(slave)
                output = b""
                try:
                    deadline = time.monotonic() + 15
                    while time.monotonic() < deadline and process.poll() is None:
                        ready, _, _ = select.select([master], [], [], 0.2)
                        if ready:
                            try:
                                output += os.read(master, 8192)
                            except OSError as error:
                                if error.errno != errno.EIO:
                                    raise
                                break
                        if b"\x1b[?1049h" in output:
                            break
                    self.assertIn(b"\x1b[?1049h", output, repr(output[-2000:]))
                    os.write(master, b"q")
                    self.assertEqual(process.wait(timeout=10), 0)
                finally:
                    if process.poll() is None:
                        process.terminate()
                        process.wait(timeout=10)
                    os.close(master)


if __name__ == "__main__":
    unittest.main()
