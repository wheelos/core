# Common component example

This example shows a message-triggered component with two inputs. The component
calls `Proc()` only after it has received a message from both input channels.

## Before you start

Build and activate `//:core` from the Core checkout:

```bash
bazel build //:core
source bazel-bin/core/bin/setup.bash
```

Open three terminals in the same development container and source the same
runtime in each one if the interactive shell did not do so.

## Run

Terminal 1 starts the component:

```bash
cyber_launch start launch/common_component_example/common.launch
```

Terminal 2 sends messages on the first input:

```bash
"$WHEELOS_RUNTIME_ROOT/bin/common_component_example/channel_test_writer"
```

Terminal 3 sends messages on the second input:

```bash
"$WHEELOS_RUNTIME_ROOT/bin/common_component_example/channel_prediction_writer"
```

The writers use the same runtime as the component. They do not need to share a
working directory.

## Verify

After both writers start, Terminal 1 logs:

```text
Start common component Proc
```

The log also includes the two incoming message IDs. `Proc()` does not run if
only one writer is active.

Stop each process with `Ctrl+C`.

## What it demonstrates

- A component can subscribe to multiple typed inputs.
- A message-triggered component is driven by its readers, not by a timer.
- Separate processes discover and communicate through named channels.

## Source

- [Component implementation](https://github.com/wheelos/core/blob/main/examples/components/common_component_example/common_component_example.cc)
- [Input writers](https://github.com/wheelos/core/tree/main/examples/components/common_component_example)
- [Example launch file](https://github.com/wheelos/core/blob/main/examples/components/common_component_example/common.launch)

## Next

Use [cyber_monitor](../guides/tools/inspect-runtime.md) to inspect the live
channels while the example runs, or continue to
[record and replay](record-play.md).
