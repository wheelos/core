# Runtime tools

Core ships command-line tools for starting processes and inspecting a running
Cyber RT system. Choose a tool by the question you need to answer.

## Choose a tool

| Question | Start with | Guide |
| --- | --- | --- |
| Start one DAG | `mainboard` | [Launch and control](launch-and-control.md) |
| Start or stop several processes | `cyber_launch` | [Launch and control](launch-and-control.md) |
| Which channels, nodes, or services are present? | `cyber_channel`, `cyber_node`, `cyber_service` | [Inspect the runtime](inspect-runtime.md) |
| Is a channel receiving messages, and at what rate? | `cyber_channel echo`, `hz`, `bw` | [Inspect the runtime](inspect-runtime.md) |
| Explore topology interactively | `cyber_monitor` | [Inspect the runtime](inspect-runtime.md) |
| Record messages and replay them later | `cyber_recorder` | [Record and replay](record-and-replay.md) |
| Check host, IPC, network, disk, or topology health | `cyber_diag` | [Diagnose the runtime](diagnosis.md) |

Use the task guides for commands and expected results. For example, run
`cyber_channel --help` for the installed version's complete option list.
The [CLI reference](../../reference/cli/index.md) summarizes command roles and
key options; `--help` remains authoritative for an installed binary.

## Before you begin

Activate one runtime in every terminal. Examples below assume the development
runtime built by `bazel build //:core`:

```bash
source bazel-bin/core/bin/setup.bash
```

For an installed package, source `/opt/wheelos/core/bin/setup.bash` instead.
The runtime root is resolved from `setup.bash`; commands do not depend on the
current working directory.

## General inspection order

For an unfamiliar process, collect evidence in this order:

1. Check that the runtime environment is active.
2. List channels, nodes, and services.
3. Confirm the expected channel has traffic.
4. Inspect message contents or rate.
5. Record a short interval if the problem cannot be reproduced reliably.

This order distinguishes a launch failure from discovery, transport, and
message-content problems without changing behavior.
