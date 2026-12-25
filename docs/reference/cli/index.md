# Command-line tools

WheelOS Core installs native commands and Python-backed inspection commands
under the runtime's `bin/` directory. Activate one runtime before using them:

```bash
source /opt/wheelos/core/bin/setup.bash
```

For a source build, source `bazel-bin/core/bin/setup.bash` instead.

## Command index

| Command | Purpose | Reference |
| --- | --- | --- |
| `mainboard` | Load one or more component DAGs in one process | [Launch and process control](launch.md#mainboard) |
| `cyber_launch` | Start or stop processes declared by a Launch XML file | [Launch and process control](launch.md#cyber_launch) |
| `cyber_channel` | Inspect channel metadata, type, traffic, and messages | [Inspect topology](inspect.md#cyber_channel) |
| `cyber_node` | List nodes and inspect their channel roles | [Inspect topology](inspect.md#cyber_node) |
| `cyber_service` | List services and inspect service providers | [Inspect topology](inspect.md#cyber_service) |
| `cyber_monitor` | Explore topology and messages in an interactive terminal UI | [Inspect topology](inspect.md#cyber_monitor) |
| `cyber_recorder` | Record, inspect, replay, split, and recover record files | [Record files](recorder.md) |
| `cyber_diag` | Check host, IPC, network, disk, and optional discovery health | [Diagnostics](diagnostics.md) |

## General behavior

- Commands resolve runtime-relative files through `WHEELOS_RUNTIME_ROOT`.
- `cyber_channel`, `cyber_node`, `cyber_service`, and `cyber_diag` initialize
  Cyber in their own process.
- Discovery commands wait for topology discovery before printing results.
- `--help` is available in the installed version. Keep this reference and
  installed help synchronized when changing flags.

For task-based examples, start with [Runtime tools](../../guides/tools/index.md).
