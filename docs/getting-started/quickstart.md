# Quick start

This guide builds the `//:core` development runtime and runs a timer component
that needs no external publisher or hardware.

## Before you begin

Complete [Prerequisites](prerequisites.md) and enter the CPU development
container from the repository root:

```bash
docker pull registry.cn-hangzhou.aliyuncs.com/wheelos/core:dev-x86_64-22.04-cpu
bash docker/enter_container.sh
```

Run the remaining commands inside the container.

## Build and activate the runtime

```bash
bazel build //:core
source bazel-bin/core/bin/setup.bash
```

`//:core` contains the Core tools and CPU examples. The `source` command
activates that runtime in the current shell and sets
`WHEELOS_RUNTIME_ROOT`, `PATH`, `LD_LIBRARY_PATH`, and `PYTHONPATH`.

## Run the timer component

```bash
cyber_launch start launch/timer_component_example/timer.launch
```

The component publishes a message every 10 ms on `/carstatus/channel`.
Success is visible as repeated `timer_component_example: Write drivermsg`
log lines.

## Stop the example

Press `Ctrl+C` in the terminal running the example.

## Verify the runtime tools

Open another container terminal and run:

```bash
bash docker/enter_container.sh
source bazel-bin/core/bin/setup.bash
cyber_recorder --help
```

Installed and source-tree runtimes use the same activation pattern: source
the product's `bin/setup.bash` before running tools.

## Next

- [Run the complete example sequence](../examples/index.md)
- [Inspect a running system](../guides/tools/inspect-runtime.md)
- [Build your own C++ application](../development/cpp-application.md)
- [Try Python](../guides/python/index.md)
