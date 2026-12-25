# Launch and process control

Use `mainboard` for one process with one or more component DAGs. Use
`cyber_launch` to supervise processes and their restart policy from a Launch
XML file.

## `mainboard`

### Synopsis

```text
mainboard -d DAG_FILE [-d DAG_FILE ...] [-p PROCESS_NAME] [-s SCHED_NAME]
```

`-d` may be repeated. A bare filename is resolved under the runtime's `dag/`
directory; other runtime-relative paths are resolved under the runtime root.
An absolute path identifies an external DAG.

| Option | Meaning | Default |
| --- | --- | --- |
| `-d`, `--dag_conf FILE` | DAG file to load; repeatable | None |
| `-p`, `--process_name NAME` | Scheduler process group used by the module controller | `mainboard_default` |
| `-s`, `--sched_name NAME` | Scheduler configuration name from the active Cyber configuration | `CYBER_DEFAULT` |
| `-h`, `--help` | Print usage | N/A |

Components in all selected DAGs run in the same `mainboard` process.

### Example

```bash
bazel build //:core
source bazel-bin/core/bin/setup.bash
mainboard -d dag/timer_component_example/timer.dag
```

## `cyber_launch`

### Synopsis

```text
cyber_launch start [LAUNCH_FILE]
cyber_launch stop LAUNCH_FILE
```

`start` defaults to `launch/cyber.launch` when the runtime contains that file.
A bare Launch filename is resolved under `launch/`; other relative paths are
resolved under the runtime root.

`stop` requires the Launch file used by `start`. It locates the recorded
launcher process identity and sends `SIGINT`. A stale PID file is rejected.

### Examples

```bash
cyber_launch start launch/timer_component_example/timer.launch
cyber_launch stop launch/timer_component_example/timer.launch
```

Launch XML fields, substitution rules, validation, and restart policy are
defined in the [Launch file reference](../launch-file.md).

## Related pages

- [Launch and control processes](../../guides/tools/launch-and-control.md)
- [Runtime layout](../runtime-layout.md)
