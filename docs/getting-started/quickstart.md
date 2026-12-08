# Quick start

From the Core checkout, enter the Ubuntu container:

```bash
bash docker/enter_container.sh
```

Build the standalone timer component runtime:

```bash
bazel build //examples/timer_component_example:robot
source bazel-bin/examples/timer_component_example/robot/bin/setup.bash
```

Start it with `mainboard` or `cyber_launch`:

```bash
mainboard -d dag/timer_component_example/timer.dag
# Or: cyber_launch start launch/timer_component_example/timer.launch
```

Look for `timer_component_example: Write drivermsg` and stop with Ctrl+C.
The development container may source the runtime setup automatically.

To create your own component, follow
[component development](../guides/component-development.md). For the combined
CPU example runtime (`//examples:robot`), multi-process common example, and
other commands, see [source build and run](../guides/source-build-and-run.md).
For installed Core tools see [package installation](../guides/package-installation.md).
