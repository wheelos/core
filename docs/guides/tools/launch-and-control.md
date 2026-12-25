# Launch and control processes

Use `mainboard` for one DAG and `cyber_launch` to supervise one or more
processes described by a Launch file.

## Activate a runtime

```bash
bazel build //:core
source bazel-bin/core/bin/setup.bash
```

## Start one DAG with mainboard

The timer example starts without an external publisher:

```bash
mainboard -d dag/timer_component_example/timer.dag
```

The process stays in the foreground. Look for repeated lines containing:

```text
timer_component_example: Write drivermsg
```

Stop it with `Ctrl+C`.

## Start a Launch file

`cyber_launch start` starts the processes declared by the XML file:

```bash
cyber_launch start launch/timer_component_example/timer.launch
```

Use the same Launch file to request a graceful stop from another terminal
running the same runtime:

```bash
cyber_launch stop launch/timer_component_example/timer.launch
```

The Launch file identifies the process set, so use the same path for `start`
and `stop`.

## Verify startup

While the timer sample is running, inspect the runtime in another terminal:

```bash
source bazel-bin/core/bin/setup.bash
cyber_channel list
cyber_node list
```

The output should contain the timer component's node and publishing activity.
See [Inspect the runtime](inspect-runtime.md) for message-level checks.

## Choose the right entry point

| Need | Command |
| --- | --- |
| Run the timer component directly | `mainboard -d dag/timer_component_example/timer.dag` |
| Start the timer process group | `cyber_launch start launch/timer_component_example/timer.launch` |
| Stop the timer process group | `cyber_launch stop launch/timer_component_example/timer.launch` |

Both commands resolve runtime-relative DAG and Launch files from
`WHEELOS_RUNTIME_ROOT`. See the
[runtime layout](../../reference/runtime-layout.md) for path rules.
