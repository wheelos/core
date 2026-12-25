# Launch file reference

`cyber_launch` is the process supervisor for runtime applications. It reads an
XML Launch file, starts one or more grouped processes, monitors child exits,
and stops the process group on a signal or configured failure policy.

Use [Launch and control processes](../guides/tools/launch-and-control.md) for
the basic start, verify, and stop workflow. This page defines the file format.

## Minimal file

The root element is `<cyber>`. Each `<module>` describes one logical process
group:

```xml
<cyber>
  <module>
    <name>timer</name>
    <process_name>timer</process_name>
    <dag_conf>dag/timer_component_example/timer.dag</dag_conf>
  </module>
</cyber>
```

`<type>` defaults to `library`, so this entry starts the runtime's `mainboard`
and passes the DAG to it.

## Module fields

| Element | Required | Behavior |
| --- | --- | --- |
| `<name>` | Yes | Module name used in launch log output |
| `<process_name>` | Yes | Process identifier and grouping key |
| `<type>` | No | `library` (default) or `binary` |
| `<dag_conf>` | Yes for `library` | One or more DAG files passed to `mainboard` with `-d` |
| `<executable>` | No for `library`; recommended for `binary` | Library mainboard or binary executable |
| `<arg>` | No, repeatable | Literal extra argument appended to the command |
| `<environment>` | No, repeatable | Child-only environment variables |
| `<working_directory>` | No | Working directory for the child process |
| `<sched_name>` | No | Scheduler name passed to `mainboard`; default `CYBER_DEFAULT` |
| `<exception_handler>` | No | Failure policy: empty, `respawn`, or `exit` |

The parser is strict about unsafe paths and conflicting process options. It
rejects a Launch file before starting any process when validation fails.

## Library process

A library entry starts `mainboard`. The resulting command has this shape:

```text
mainboard -d DAG_1 [-d DAG_2 ...] -p PROCESS_NAME -s SCHED_NAME EXTRA_ARGS...
```

Without `<executable>`, the binary is resolved from the active runtime. If
`<executable>` is supplied for a library entry, it must be an absolute path
and its `bin/mainboard` root must match the selected runtime.

Example with two DAGs and extra arguments:

```xml
<cyber>
  <module>
    <name>perception</name>
    <type>library</type>
    <process_name>perception</process_name>
    <dag_conf>dag/perception/camera.dag</dag_conf>
    <dag_conf>dag/perception/lidar.dag</dag_conf>
    <arg>--logtostderr</arg>
    <sched_name>CYBER_DEFAULT</sched_name>
    <exception_handler>exit</exception_handler>
    <environment>
      <CYBER_DOMAIN_ID>80</CYBER_DOMAIN_ID>
      <GLOG_minloglevel>0</GLOG_minloglevel>
    </environment>
  </module>
</cyber>
```

The extra `<arg>` values are appended after the DAG, process, and scheduler
arguments. Each argument element is one literal argument, including embedded
spaces.

## Binary process

Set `<type>binary</type>` for a process that is not launched by `mainboard`.

```xml
<cyber>
  <module>
    <name>diagnostics</name>
    <type>binary</type>
    <process_name>diagnostics</process_name>
    <executable>bin/operations/diagnose</executable>
    <working_directory>/tmp</working_directory>
    <arg>--check</arg>
    <arg>env,ipc,net</arg>
    <exception_handler>exit</exception_handler>
  </module>
</cyber>
```

For a binary:

- prefer an absolute `<executable>` path;
- an `<executable>` beginning with `bin/` is resolved below the selected
  runtime root and must remain inside `<runtime>/bin`;
- `<dag_conf>` and `<sched_name>` do not change a binary command;
- `<arg>` values become the binary arguments.

Do not rely on a bare command as `process_name` unless the deployment owns
that shell-resolution behavior. Declaring `<executable>` is explicit and
portable.

## Environment

A root-level `<environment>` is applied to the launch process before child
processes are created:

```xml
<cyber>
  <environment>
    <GLOG_minloglevel>0</GLOG_minloglevel>
  </environment>
  <module>
    <name>timer</name>
    <process_name>timer</process_name>
    <dag_conf>dag/timer_component_example/timer.dag</dag_conf>
  </module>
</cyber>
```

A module-level `<environment>` applies only to that child. It does not modify
the launch process or sibling modules. Mismatched working directories,
arguments, or environments between modules that share a process are rejected
before startup.

Duplicate variable names inside one module environment are invalid. Every
variable value is text. `WHEELOS_RUNTIME_ROOT` is special:

- it cannot replace the runtime selected before `cyber_launch start`;
- it cannot point a module at a different runtime;
- an explicit `mainboard` executable must belong to the selected runtime.

Use Launches to set process-local messaging settings such as
`CYBER_DOMAIN_ID` or `CYBER_RTPS_PEERS`. Product-wide defaults remain in the
runtime configuration.

## Process grouping and duplication

Modules with the same `<process_name>` are treated as one process group.

For library modules:

- multiple entries with the same process name combine their DAG files;
- the process name, executable, working directory, scheduler, exception
  handler, arguments, and environment must otherwise match;
- conflicting settings fail validation before any process starts.

This lets one mainboard host several DAGs while preserving one process control
record. Do not use the same process name for unrelated processes.

## Exit and respawn policy

`exception_handler` controls what happens after a child exits:

| Value | Behavior |
| --- | --- |
| Empty | A non-zero child exit stops the launch group; zero exits are recorded while other processes continue |
| `exit` | Stop the whole launch group when the child exits |
| `respawn` | Restart the child; repeated restart failure stops the entire launch group |

The default is a safe fail-fast choice: an unexpected non-zero process exit
terminates the Launch. Use `respawn` only when the child is idempotent,
reusable on the same runtime resources, and its restart loop is bounded by its
own failure behavior.

## Launch path resolution

`cyber_launch start [file]` resolves files as follows:

- no file: `launch/cyber.launch` under the selected runtime;
- a bare filename: relative to `<runtime>/launch/`;
- a relative path with directories: relative to the runtime root;
- an absolute path: an explicit external file.

The runtime-relative key cannot contain parent traversal. A symlink cannot
escape the selected runtime. Source the runtime before starting:

```bash
source /path/to/runtime/bin/setup.bash
cyber_launch start launch/control/control.launch
```

## Stop behavior

Pass the same Launch file to stop it:

```bash
cyber_launch stop launch/control/control.launch
```

`stop` locates the supervisor PID from a per-launch temporary PID file,
validates the process start time, and sends `SIGINT` to the supervisor.

Normal shutdown is ordered:

1. send `SIGINT` to child processes;
2. wait up to 5 seconds for graceful exit;
3. send termination to remaining children and wait up to 2 additional seconds;
4. kill processes that still remain.

The PID file records process start time to prevent signalling a recycled PID.
Removing or editing the temporary PID file manually can make `stop` unable to
find an active Launch.

## Validation checklist

Before deploying a Launch file:

- source the intended `bin/setup.bash`;
- start in a shell where the runtime root is correct;
- confirm every `process_name` is unique per logical process;
- confirm DAG paths exist under the runtime;
- confirm nested environment variables have no duplicates;
- confirm the graph contains the expected nodes and channels:

```bash
cyber_node list
cyber_channel list
```

- stop with the same Launch file and verify all children exit.

## Related references

- [Launch and control processes](../guides/tools/launch-and-control.md)
- [Runtime tools](../guides/tools/index.md)
- [Runtime layout](runtime-layout.md)
- [Runtime configuration](configuration.md)
- [Environment variables](environment-variables.md)
