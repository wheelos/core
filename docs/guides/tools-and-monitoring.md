# Tools and monitoring

## Before you begin

The repository provides native tools for starting, monitoring, and recording Cyber runtime processes.

## Common commands

From the installed bundle or an active checkout runtime environment:

```bash
cyber_launch --help
mainboard --help
cyber_monitor --help
cyber_recorder play --help
```

## Steps

### 1. Load the runtime environment

Inside the Core Ubuntu container, build and source a runtime:

```bash
bazel build //:robot
source bazel-bin/robot/bin/setup.bash
```

Installed bundle (already on `PATH` in new login shells, or load full env with):

```bash
source /opt/wheelos/core/bin/setup.bash
```

### 2. Start an example

```bash
cyber_launch start launch/common_component_example/common.launch
```

### 3. Inspect runtime behavior

```bash
cyber_monitor --help
cyber_recorder play --help
```

## Verify

Use `cyber_monitor` and `cyber_recorder` to inspect runtime state and recorded data while debugging a running example.

## Next

- [Deployment options](build-and-run.md)
- [Installation guide](../getting-started/installation.md)
- [Quick start](../getting-started/quickstart.md)
