# Inspect the runtime

Use the Core inspection tools to confirm that a node is running, channels are
discovered, and messages are flowing. Run the publisher or component in one
terminal and the inspection commands in another.

## Activate both terminals

```bash
bazel build //:core
source bazel-bin/core/bin/setup.bash
```

For channel checks, start a publisher. The timer example provides traffic on
`/carstatus/channel` without another process:

```bash
cyber_launch start launch/timer_component_example/timer.launch
```

## Inspect channels

List the channels currently discovered by the runtime:

```bash
cyber_channel list
```

Inspect one channel:

```bash
cyber_channel info /carstatus/channel
cyber_channel type /carstatus/channel
cyber_channel hz /carstatus/channel
cyber_channel bw /carstatus/channel
```

Read messages and stop after one sample:

```bash
cyber_channel echo --once /carstatus/channel
```

`info` shows registered publishers and subscribers. `hz` and `bw` report live
rates. If `list` shows the channel but `echo` does not produce messages, check
the publisher before investigating message decoding.

## Inspect nodes

List active nodes:

```bash
cyber_node list
```

Print details for one node:

```bash
cyber_node info timer
```

The node information shows its readers, writers, and service roles. Use the
exact node name returned by `cyber_node list`.

## Inspect services

When a service application is running, list and inspect it:

```bash
cyber_service list
cyber_service info server_01
```

For example, the Python service example registers `server_01`. Start the
service before inspecting it:

```bash
"$WHEELOS_RUNTIME_ROOT/bin/python_examples/example" service
```

## Use interactive monitoring

Start `cyber_monitor` when you need an interactive view of the same topology:

```bash
cyber_monitor
```

Use interactive monitoring for exploration. Use `cyber_channel`, `cyber_node`,
and `cyber_service` in scripts or when you need stable text output.

## Troubleshoot discovery

If an expected object is missing:

1. Confirm both processes source the same runtime.
2. Confirm both processes are still running.
3. Check that domain and network environment settings match.
4. Retry the list command after discovery has completed.
5. Run `cyber_diag` as described in [Diagnose the runtime](diagnosis.md).

See the [C++ API guide](../../doxy-docs/source/cpp-api.md) and
[Python API guide](../../doxy-docs/source/python-api.md) for programmatic
topology queries.
