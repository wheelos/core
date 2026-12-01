#!/usr/bin/env python3
# ****************************************************************************
# Copyright 2018 The Apollo Authors. All Rights Reserved.

# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
#  You may obtain a copy of the License at
#
# http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
# ****************************************************************************

import argparse
import atexit
import hashlib
import json
import logging
import os
import os.path
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time
import traceback
import xml.etree.ElementTree as ET

g_pwd = os.getcwd()
g_script_name = os.path.basename(sys.argv[0]).split(".")[0]
g_process_pid = os.getpid()
g_process_name = g_script_name + "_" + str(g_process_pid)

runtime_root_env = os.getenv("WHEELOS_RUNTIME_ROOT") or os.getenv("CYBER_PATH")
_config_roots = None
GRACEFUL_SHUTDOWN_TIMEOUT = 5.0
TERMINATE_SHUTDOWN_TIMEOUT = 2.0


def _apply_explicit_environment(environment, overrides):
    """Keep launch-specified values explicit when switching runtime wrappers."""
    state_key = "WHEELOS_RUNTIME_ENV_DEFAULTS"
    try:
        state = json.loads(environment.get(state_key, "{}"))
        values = state.get("values", {})
        if isinstance(values, dict):
            for key in overrides:
                values.pop(key, None)
            if state_key in environment:
                environment[state_key] = json.dumps(state, separators=(",", ":"))
    except (ValueError, TypeError, AttributeError):
        pass
    environment.update(overrides)


def launch_pid_file(launch_file):
    identifier = hashlib.sha256(
        os.path.abspath(launch_file).encode("utf-8")
    ).hexdigest()
    return os.path.join(tempfile.gettempdir(), "cyber_launch_" + identifier + ".pid")


def _process_start_time(pid):
    try:
        with open("/proc/{}/stat".format(pid)) as stat_file:
            _, _, fields = stat_file.read().rpartition(")")
        return fields.split()[19]
    except (IndexError, OSError):
        return None


def _write_launch_pid_file(pid_file):
    pid = os.getpid()
    start_time = _process_start_time(pid)
    if start_time is None:
        raise RuntimeError("Cannot determine launch process start time.")
    flags = os.O_WRONLY | os.O_CREAT | os.O_TRUNC | os.O_NOFOLLOW
    fd = os.open(pid_file, flags, 0o600)
    with os.fdopen(fd, "w") as pid_output:
        pid_output.write("{} {}\n".format(pid, start_time))
    return pid, start_time


def _read_launch_pid_file(pid_file):
    try:
        with open(pid_file) as pid_input:
            pid, start_time = pid_input.read().split()
        return int(pid), start_time
    except (OSError, ValueError):
        return None, None


def _remove_launch_pid_file(pid_file, pid, start_time):
    current_pid, current_start_time = _read_launch_pid_file(pid_file)
    if current_pid == pid and current_start_time == start_time:
        try:
            os.remove(pid_file)
        except FileNotFoundError:
            pass


def resolve_mainboard_binary():
    """Resolve mainboard from the runtime, PATH, or this target's runfiles."""
    if runtime_root_env:
        deployed_mainboard = os.path.join(
            runtime_root_env, "bin", "commands", "mainboard"
        )
        runtime_config = os.path.join(runtime_root_env, "conf", "runtime.json")
        if os.path.isfile(runtime_config) or os.path.lexists(deployed_mainboard):
            if not os.path.isfile(deployed_mainboard) or not os.access(
                deployed_mainboard, os.X_OK
            ):
                raise RuntimeError(
                    "WHEELOS_RUNTIME_ROOT mainboard is not an executable file: "
                    + deployed_mainboard
                )
            return os.path.abspath(deployed_mainboard)

    installed_mainboard = shutil.which("mainboard")
    if installed_mainboard:
        return installed_mainboard

    runfiles_dir = os.getenv("RUNFILES_DIR", sys.argv[0] + ".runfiles")
    if not os.path.isdir(runfiles_dir):
        return "mainboard"

    for workspace in os.listdir(runfiles_dir):
        candidate = os.path.join(
            runfiles_dir, workspace, "cyber", "mainboard", "mainboard"
        )
        if os.path.isfile(candidate) and os.access(candidate, os.X_OK):
            return candidate
    return "mainboard"


def _path_is_within(root, path):
    try:
        return os.path.commonpath([root, path]) == root
    except ValueError:
        return False


def _is_readable_file(path):
    if not os.path.isfile(path) or not os.access(path, os.R_OK):
        return False
    try:
        with open(path, "rb"):
            return True
    except OSError:
        return False


def _get_config_roots():
    global _config_roots
    if _config_roots is None:
        _config_roots = (
            os.getenv("WHEELOS_RUNTIME_ROOT")
            or os.getenv("APOLLO_ROOT_DIR")
            or "/apollo",
            os.getenv("WHEELOS_CONFIG_ROOT"),
        )
    return _config_roots


def resolve_config_path(default_path):
    """Resolve a config key through whole-file override then software default."""
    if (
        os.path.isabs(default_path)
        or default_path.startswith("./")
        or default_path.startswith("../")
    ):
        resolved = os.path.realpath(default_path)
        if not _is_readable_file(resolved):
            raise ValueError("Explicit config is not a readable file: " + default_path)
        return resolved, "explicit"
    if ".." in default_path.split(os.sep):
        raise ValueError(
            "Config path must not contain parent traversal: " + default_path
        )
    configured_software_root, config_root_value = _get_config_roots()
    if not os.path.isabs(configured_software_root):
        raise ValueError(
            "Software root must be an absolute path: " + configured_software_root
        )

    software_root = os.path.realpath(configured_software_root)
    key = default_path
    key_parts = key.split(os.sep)
    if (
        not key
        or os.path.isabs(key)
        or any(part in ("", ".", "..") for part in key_parts)
    ):
        raise ValueError("Config key must be a safe relative path: " + key)
    if not os.path.isdir(software_root):
        raise ValueError(
            "Software root is not an accessible directory: " + configured_software_root
        )

    roots = [] if config_root_value is None else config_root_value.split(os.pathsep)
    if any(
        not root
        or not os.path.isabs(root)
        or not os.path.isdir(root)
        or not os.access(root, os.R_OK | os.X_OK)
        for root in roots
    ):
        raise ValueError(
            "WHEELOS_CONFIG_ROOT must contain accessible absolute " "directories."
        )
    roots = [os.path.realpath(root) for root in roots]
    roots.append(software_root)
    for root in roots:
        current_path = root
        missing = False
        for index, part in enumerate(key_parts):
            current_path = os.path.join(current_path, part)
            if not os.path.lexists(current_path):
                missing = True
                break
            resolved_prefix = os.path.realpath(current_path)
            if not os.path.exists(current_path) or not _path_is_within(
                root, resolved_prefix
            ):
                raise ValueError(
                    "Config contains a broken or escaping " "symlink: " + current_path
                )
            if index < len(key_parts) - 1 and not os.path.isdir(resolved_prefix):
                raise ValueError("Config parent is not a directory: " + current_path)
        if missing:
            continue
        resolved = os.path.realpath(current_path)
        if not _is_readable_file(resolved):
            raise ValueError("Config is not a readable regular file: " + current_path)
        return resolved, "default" if root == software_root else "override"
    raise ValueError("No readable config exists for " + key)


g_binary_name = resolve_mainboard_binary()

"""
colorful logging
"""
BLACK, RED, GREEN, YELLOW, BLUE, MAGENTA, CYAN, WHITE = list(range(8))
RESET_SEQ = "\033[0m"
COLOR_SEQ = "\033[1;%dm"
BOLD_SEQ = "\033[1m"

COLORS = {
    "INFO": GREEN,
    "WARNING": YELLOW,
    "DEBUG": BLUE,
    "ERROR": RED,
    "CRITICAL": YELLOW,
}


class ColoredFormatter(logging.Formatter):

    def __init__(self, msg):
        logging.Formatter.__init__(self, msg)

    def format(self, record):
        levelname = record.levelname
        if levelname in COLORS:
            if levelname == "DEBUG":
                record.levelname = (
                    COLOR_SEQ % (30 + COLORS[levelname])
                    + record.msg.split("#")[0]
                    + RESET_SEQ
                )
                record.msg = (
                    COLOR_SEQ % (30 + COLORS[levelname])
                    + record.msg.split("#")[-1]
                    + RESET_SEQ
                )
            else:
                record.levelname = (
                    COLOR_SEQ % (30 + COLORS[levelname]) + g_process_name + RESET_SEQ
                )
                record.msg = (
                    COLOR_SEQ % (30 + COLORS[levelname])
                    + levelname
                    + " "
                    + record.msg.split("#")[-1]
                    + RESET_SEQ
                )
        return logging.Formatter.format(self, record)


color_formatter = ColoredFormatter("[%(levelname)-18s] %(message)s")
console = logging.StreamHandler()
console.setFormatter(color_formatter)
logger = logging.Logger(__name__)
logger.addHandler(console)


def exit_handler():
    pmon = ProcessMonitor()
    if pmon.procs:
        pmon.stop(signal.SIGINT)
    os.chdir(g_pwd)
    logger.info("cyber_launch exit.")


atexit.register(exit_handler)


def singleton(cls):
    instances = {}

    def getinstance(*args, **kwargs):
        if cls not in instances:
            instances[cls] = cls(*args, **kwargs)
        return instances[cls]

    return getinstance


def module_monitor(mod):
    while True:
        line = mod.popen.stdout.readline()
        if line:
            logger.debug("%s# %s" % (mod.name, line.decode("utf8").strip("\n")))
            continue
        if mod.popen.poll() is not None:
            break
        time.sleep(0.01)


class ProcessWrapper(object):

    def __init__(
        self,
        binary_path,
        dag_num,
        dag_list,
        process_name,
        process_type,
        sched_name,
        exception_handler="",
        working_directory=None,
        environment=None,
        extra_args=None,
        explicit_executable=False,
    ):
        self.time_of_death = None
        self.started = False
        self.binary_path = binary_path
        self.dag_num = dag_num
        self.dag_list = dag_list
        self.name = process_name
        self.sched_name = sched_name
        self.process_type = process_type
        self.popen = None
        self.exit_code = None
        self.args = []
        self.pid = -1
        self.exception_handler = exception_handler
        self.working_directory = working_directory
        self.environment = environment
        self.extra_args = extra_args or []
        self.explicit_executable = explicit_executable

    def wait(self, timeout=None):
        if self.started:
            return self.popen.wait(timeout=timeout)

    def start(self):
        """
        Start a manager in process name
        """
        if self.process_type == "binary":
            args_list = (
                [self.binary_path] if self.explicit_executable else self.name.split()
            )
        else:
            args_list = [self.binary_path]
            for i in self.dag_list:
                args_list.append("-d")
                args_list.append(i)
            if len(self.name) != 0:
                args_list.append("-p")
                args_list.append(self.name)
            if len(self.sched_name) != 0:
                args_list.append("-s")
                args_list.append(self.sched_name)

        args_list.extend(self.extra_args)
        self.args = args_list

        try:
            child_env = os.environ.copy()
            wrapper_root = _mainboard_wrapper_root(
                self.binary_path, self.working_directory
            )
            parent_root = (
                child_env.get("WHEELOS_RUNTIME_ROOT")
                or child_env.get("CYBER_PATH")
                or child_env.get("APOLLO_ROOT_DIR")
            )
            if wrapper_root and (
                not parent_root or os.path.realpath(parent_root) != wrapper_root
            ):
                for key in (
                    "WHEELOS_CONFIG_ROOT",
                    "WHEELOS_ASSET_ROOT",
                    "WHEELOS_RUNTIME_LIBRARY_PATH",
                ):
                    child_env.pop(key, None)
            _apply_explicit_environment(child_env, self.environment or {})
            self.popen = subprocess.Popen(
                args_list,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                cwd=self.working_directory,
                env=child_env,
            )
        except Exception as err:
            logger.error("Subprocess Popen exception: " + str(err))
            return 2
        else:
            if self.popen.pid == 0 or self.popen.returncode is not None:
                logger.error("Start process [%s] failed." % self.name)
                return 2

        th = threading.Thread(target=module_monitor, args=(self,))
        th.setDaemon(True)
        th.start()
        self.started = True
        self.pid = self.popen.pid
        logger.info(
            "Start process [%s] successfully. pid: %d" % (self.name, self.popen.pid)
        )
        logger.info("-" * 120)
        return 0

    def is_alive(self):
        """
        Check the process if is still running
        @return: True if process is still running
        @rtype: bool
        """
        if not self.started:
            return False

        if self.popen is None:
            if self.time_of_death is None:
                self.time_of_death = time.time()
            return False

        self.exit_code = self.popen.poll()
        if self.exit_code is not None:
            if self.time_of_death is None:
                self.time_of_death = time.time()
            return False
        return True

    def get_exit_state(self):
        """
        @return: description of exit state
        @rtype: str
        """
        if self.popen.returncode is None:
            pass
        elif self.popen.returncode != 0:
            output = "Process [%s] has died [pid %s, exit code %s, cmd %s]." % (
                self.name,
                self.pid,
                self.exit_code,
                " ".join(self.args),
            )
            logger.error(output)
        else:
            output = "Process [%s] has finished. [pid %s, cmd %s]." % (
                self.name,
                self.pid,
                " ".join(self.args),
            )
            logger.error(output)


@singleton
class ProcessMonitor(object):

    def __init__(self):
        self.procs = []
        self.dead_cnt = 0
        self.done = False
        self.is_shutdown = False

    def register(self, p):
        """
        Register process with L{ProcessMonitor}
        @param p: Process
        @type  p: L{Process}
        """
        if self.has_process(p.name):
            logger.error('Cannot add process due to duplicate name "%s".' % p.name)
        elif self.is_shutdown:
            logger.error(
                "Cannot add process [%s] due to monitor has been stopped." % p.name
            )
        else:
            self.procs.append(p)

    def has_process(self, name):
        """
        @return: True if process is still be monitored. If False, process
        has died or was never registered with process
        @rtype: bool
        """
        return len([p for p in self.procs if p.name == name]) > 0

    def check_cleanup(self):
        """
        Check processes are alived, cleanup processes
        """
        dead_cnt = 0
        for pw in self.procs:
            if self.is_shutdown:
                break
            try:
                if not pw.is_alive():
                    if pw.exception_handler == "respawn":
                        logger.warning(
                            "child process [%s][%d] exit, respawn!" % (pw.name, pw.pid)
                        )
                        result = pw.start()
                        if result != 0:
                            logger.error(
                                "respawn process [%s] failed, stop all!" % (pw.name)
                            )
                            stop(exit_code=1)
                        continue
                    elif pw.exception_handler == "exit":
                        logger.warning(
                            "child process [%s][%d] exit, stop all" % (pw.name, pw.pid)
                        )
                        stop(exit_code=1)
                    elif pw.exit_code not in (None, 0):
                        logger.error(
                            "child process [%s][%d] failed with exit code %s, "
                            "stop all" % (pw.name, pw.pid, pw.exit_code)
                        )
                        stop(exit_code=1)
                    dead_cnt += 1
            except Exception:
                dead_cnt += 1
                traceback.print_exc()
        if dead_cnt > 0:
            self.dead_cnt = dead_cnt
            if self.dead_cnt == len(self.procs):
                self.is_shutdown = True

    def run(self):
        """
        Run processes monitor, until all processes are died.
        """
        while not self.is_shutdown:
            self.check_cleanup()
            time.sleep(0.2)
        for p in self.procs:
            p.get_exit_state()
        if self.dead_cnt == len(self.procs):
            logger.info("All processes has died.")
            return True
        return False

    def stop(self, signal):
        """
        Stop all processes in monitor
        """
        running = [p for p in self.procs if p.is_alive()]
        for p in running:
            try:
                p.popen.send_signal(signal)
            except ProcessLookupError:
                pass

        def wait_until(deadline):
            for p in running:
                if not p.is_alive():
                    continue
                timeout = deadline - time.monotonic()
                if timeout <= 0:
                    return
                try:
                    p.wait(timeout=timeout)
                except subprocess.TimeoutExpired:
                    return

        wait_until(time.monotonic() + GRACEFUL_SHUTDOWN_TIMEOUT)
        remaining = [p for p in running if p.is_alive()]
        if remaining:
            logger.warning(
                "Graceful shutdown timed out; terminating %d process(es)."
                % len(remaining)
            )
            for p in remaining:
                try:
                    p.popen.terminate()
                except ProcessLookupError:
                    pass
            deadline = time.monotonic() + TERMINATE_SHUTDOWN_TIMEOUT
            for p in remaining:
                if not p.is_alive():
                    continue
                timeout = deadline - time.monotonic()
                if timeout <= 0:
                    break
                try:
                    p.wait(timeout=timeout)
                except subprocess.TimeoutExpired:
                    break

        remaining = [p for p in running if p.is_alive()]
        if remaining:
            logger.error(
                "Termination timed out; killing %d process(es)." % len(remaining)
            )
            for p in remaining:
                try:
                    p.popen.kill()
                except ProcessLookupError:
                    pass

        for p in running:
            p.wait()
            logger.info(
                "Process [%s] has been stopped. dag_file: %s" % (p.name, p.dag_list)
            )
        # Reset members
        self.procs = []
        self.dead_cnt = 0


def _mainboard_wrapper_root(executable, working_directory):
    if not executable:
        return None
    executable = os.path.realpath(
        os.path.join(working_directory or os.getcwd(), executable)
    )
    if not executable.endswith("/bin/commands/mainboard"):
        return None
    return os.path.dirname(os.path.dirname(os.path.dirname(executable)))


def _process_options(module):
    executable = module.findtext("executable")
    working_directory = module.findtext("working_directory")
    executable = executable.strip() if executable else None
    working_directory = working_directory.strip() if working_directory else None
    process_type = (module.findtext("type") or "library").strip()
    if executable and process_type == "library":
        if not os.path.isabs(executable):
            raise ValueError("Library executable must be an absolute path")
        if executable.endswith("/bin/mainboard"):
            wrapper = os.path.join(os.path.dirname(executable), "commands", "mainboard")
            if not os.path.isfile(wrapper):
                raise ValueError("Runtime mainboard wrapper is missing: " + wrapper)
            executable = wrapper
    environment = {}
    for env in module.findall("environment"):
        for var in env:
            if var.tag in environment:
                raise ValueError("Duplicate environment variable: " + var.tag)
            environment[var.tag] = var.text or ""
    runtime_root = environment.get("WHEELOS_RUNTIME_ROOT")
    wrapper_root = _mainboard_wrapper_root(
        executable or (g_binary_name if process_type == "library" else None),
        working_directory,
    )
    if runtime_root is not None and wrapper_root:
        if (
            not os.path.isabs(runtime_root)
            or os.path.realpath(runtime_root) != wrapper_root
        ):
            raise ValueError("WHEELOS_RUNTIME_ROOT does not match mainboard wrapper")
    return {
        "executable": executable,
        "working_directory": working_directory,
        "environment": environment,
        "extra_args": [arg.text or "" for arg in module.findall("arg")],
        "process_type": process_type,
        "sched_name": (module.findtext("sched_name") or "CYBER_DEFAULT").strip(),
        "exception_handler": (module.findtext("exception_handler") or "").strip(),
    }


def _validate_process_options(root):
    processes = {}
    for module in root.findall("module"):
        process_name = (
            module.findtext("process_name") or "mainboard_default_" + str(os.getpid())
        ).strip()
        options = _process_options(module)
        if process_name in processes and processes[process_name] != options:
            raise ValueError("Conflicting process settings for " + process_name)
        processes[process_name] = options
    return processes


def start(launch_file=""):
    """
    Start all modules in xml config
    """
    if not os.getenv("WHEELOS_RUNTIME_ROOT"):
        logger.error(
            "WHEELOS_RUNTIME_ROOT is required; source bin/setup.bash "
            "or use the runtime command wrapper."
        )
        sys.exit(1)
    launch_file = launch_file or "cyber.launch"
    pmon = ProcessMonitor()
    # Find launch file
    if os.path.isabs(launch_file):
        launch_file = launch_file
    elif launch_file == os.path.basename(launch_file):
        launch_file = os.path.join("launch", launch_file)
    try:
        launch_file, launch_source = resolve_config_path(launch_file)
    except ValueError as error:
        logger.error("Cannot resolve launch file %s: %s", launch_file, error)
        sys.exit(1)
    logger.info("Launch file [%s] source: %s" % (launch_file, launch_source))
    logger.info("=" * 120)

    if not os.path.isfile(launch_file):
        logger.error("Launch xml file %s does not exist" % launch_file)
        sys.exit(1)

    try:
        tree = ET.parse(launch_file)
    except Exception:
        logger.error("Parse xml failed. illegal xml!")
        sys.exit(1)

    root = tree.getroot()
    try:
        for env in root.findall("environment"):
            for var in env:
                if var.tag == "WHEELOS_RUNTIME_ROOT":
                    runtime = var.text or ""
                    if not os.path.isabs(runtime) or os.path.realpath(
                        runtime
                    ) != os.path.realpath(os.environ["WHEELOS_RUNTIME_ROOT"]):
                        raise ValueError(
                            "Launch environment cannot change the runtime root"
                        )
        process_options = _validate_process_options(root)
    except ValueError as error:
        logger.error("Invalid launch process settings: %s", error)
        sys.exit(1)
    for env in root.findall("environment"):
        _apply_explicit_environment(os.environ, {var.tag: str(var.text) for var in env})

    pid_file = launch_pid_file(launch_file)
    try:
        pid, start_time = _write_launch_pid_file(pid_file)
    except (OSError, RuntimeError) as error:
        logger.error("Cannot create launch pid file %s: %s", pid_file, error)
        sys.exit(1)
    atexit.register(_remove_launch_pid_file, pid_file, pid, start_time)
    total_dag_num = 0
    dictionary = {}
    dag_dict = {}
    root1 = tree.getroot()
    for module in root1.findall("module"):
        process_name = module.find("process_name").text
        process_type = module.find("type")
        if process_type is None:
            process_type = "library"
        else:
            process_type = process_type.text
            if process_type is None:
                process_type = "library"
            process_type = process_type.strip()
        if process_type != "binary":
            dag_list = []
            for dag_conf in module.findall("dag_conf"):
                if dag_conf.text is None:
                    continue
                dag = dag_conf.text.strip()
                if len(dag) > 0:
                    dag_list.append(dag)
            if len(dag_list) == 0:
                logger.error("Library dag conf is null")
                continue
            else:
                total_dag_num += len(dag_list)

            if process_name is None:
                process_name = "mainboard_default_" + str(os.getpid())
            process_name = process_name.strip()
            if str(process_name) in dictionary:
                dictionary[str(process_name)] += 1
            else:
                dictionary[str(process_name)] = 1
            if str(process_name) not in dag_dict:
                dag_dict[str(process_name)] = dag_list
            else:
                dag_dict[str(process_name)].extend(dag_list)

    process_list = []
    for module in root.findall("module"):
        module_name = module.find("name").text
        process_name = module.find("process_name").text
        sched_name = module.find("sched_name")
        process_type = module.find("type")
        exception_handler = module.find("exception_handler")
        if process_type is None:
            process_type = "library"
        else:
            process_type = process_type.text
            if process_type is None:
                process_type = "library"
            process_type = process_type.strip()

        if sched_name is None:
            sched_name = "CYBER_DEFAULT"
        else:
            sched_name = sched_name.text

        if process_name is None:
            process_name = "mainboard_default_" + str(os.getpid())
        dag_list = []
        for dag_conf in module.findall("dag_conf"):
            if dag_conf.text is None:
                continue
            dag = dag_conf.text.strip()
            if len(dag) > 0:
                dag_list.append(dag)
        if module_name is None:
            module_name = ""
        if exception_handler is None:
            exception_handler = ""
        else:
            exception_handler = exception_handler.text
        module_name = module_name.strip()
        process_name = process_name.strip()
        sched_name = sched_name.strip()
        exception_handler = exception_handler.strip()

        logger.info(
            "Load module [%s] %s: [%s] [%s] conf: [%s] exception_handler: [%s]"
            % (
                module_name,
                process_type,
                process_name,
                sched_name,
                ", ".join(dag_list),
                exception_handler,
            )
        )

        if process_name not in process_list:
            options = process_options[process_name]
            if process_type == "binary":
                if len(process_name) == 0:
                    logger.error("Start binary failed. Binary process_name is null.")
                    continue
                pw = ProcessWrapper(
                    options["executable"] or process_name.split()[0],
                    0,
                    [""],
                    process_name,
                    process_type,
                    sched_name,
                    exception_handler,
                    working_directory=options["working_directory"],
                    environment=options["environment"],
                    extra_args=options["extra_args"],
                    explicit_executable=bool(options["executable"]),
                )
            # Default is library
            else:
                pw = ProcessWrapper(
                    options["executable"] or g_binary_name,
                    0,
                    dag_dict[str(process_name)],
                    process_name,
                    process_type,
                    sched_name,
                    exception_handler,
                    working_directory=options["working_directory"],
                    environment=options["environment"],
                    extra_args=options["extra_args"],
                )
            result = pw.start()
            if result != 0:
                logger.error("Start manager [%s] failed. Stop all!" % process_name)
                stop(exit_code=1)
            pmon.register(pw)
            process_list.append(process_name)

    # No module in xml
    if not process_list:
        logger.error("No module was found in xml config.")
        return
    all_died = pmon.run()
    if not all_died:
        logger.info("Stop all processes...")
        stop()
    _remove_launch_pid_file(pid_file, pid, start_time)
    logger.info("Cyber exit.")


def stop(sig=signal.SIGINT, exit_code=0):
    """
    stop all modules
    """
    pmon = ProcessMonitor()
    if len(pmon.procs) == 0:
        if exit_code:
            sys.exit(exit_code)
        return
    pmon.stop(sig)

    logger.info("All processes have been stopped.")
    sys.exit(exit_code)


def stop_launch(launch_file):
    """
    Stop the launch file
    """
    if not launch_file:
        logger.error("Launch file is required for stop.")
        sys.exit(1)

    if not os.path.isabs(launch_file) and launch_file == os.path.basename(launch_file):
        launch_file = os.path.join("launch", launch_file)
    try:
        launch_file, _ = resolve_config_path(launch_file)
    except ValueError as error:
        logger.error("Cannot resolve launch file %s: %s", launch_file, error)
        sys.exit(1)
    pid_file = launch_pid_file(launch_file)
    pid, expected_start_time = _read_launch_pid_file(pid_file)
    if pid is None:
        logger.error("No active launch instance found for %s." % launch_file)
        sys.exit(1)

    if _process_start_time(pid) != expected_start_time:
        logger.error("Launch pid file for %s is stale." % launch_file)
        try:
            os.remove(pid_file)
        except FileNotFoundError:
            pass
        sys.exit(1)

    try:
        os.kill(pid, signal.SIGINT)
    except ProcessLookupError:
        logger.error("Launch process %d is no longer running." % pid)
        _remove_launch_pid_file(pid_file, pid, expected_start_time)
        sys.exit(1)
    for _ in range(30):
        if _process_start_time(pid) != expected_start_time:
            break
        time.sleep(0.1)
    _remove_launch_pid_file(pid_file, pid, expected_start_time)
    logger.info("Stop cyber launch finished.")
    sys.exit(0)


def signal_handler(sig, frame):
    logger.info("Shutdown signal received. Stop all processes.")
    stop(signal.SIGINT)
    sys.exit(0)


def main():
    """
    Main function
    """
    parser = argparse.ArgumentParser(description="cyber launcher")
    subparsers = parser.add_subparsers(help="sub-command help")

    start_parser = subparsers.add_parser("start", help="launch/benchmark.launch")
    start_parser.add_argument(
        "file", nargs="?", action="store", help="launch file, default is cyber.launch"
    )

    stop_parser = subparsers.add_parser(
        "stop", help="stop all the module in launch file"
    )
    stop_parser.add_argument(
        "file",
        nargs="?",
        action="store",
        help="launch file, default stop all the launcher",
    )

    # restart_parser = subparsers.add_parser('restart', help='restart the module')
    # restart_parser.add_argument('file', nargs='?', action='store', help='launch file,
    #                            default is cyber.launch')

    params = parser.parse_args(sys.argv[1:])

    if len(sys.argv) == 1:
        parser.print_help()
        return

    command = sys.argv[1]
    if command == "start":
        start(params.file)
    elif command == "stop":
        stop_launch(params.file)
    # elif command == 'restart':
    #    restart(params.file)
    else:
        logger.error("Invalid command %s" % command)
        sys.exit(1)


if __name__ == "__main__":
    signal.signal(signal.SIGINT, signal_handler)
    signal.signal(signal.SIGTERM, signal_handler)
    main()
