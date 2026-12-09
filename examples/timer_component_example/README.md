# Timer component example

This package exports a `runtime_module` contribution for the timer component.

Inside the Core container, build and source the standalone runtime, then start
via `mainboard` or `cyber_launch`:

```bash
bazel build //examples/timer_component_example:robot
source bazel-bin/examples/timer_component_example/robot/bin/setup.bash
mainboard -d dag/timer_component_example/timer.dag
# Or: cyber_launch start launch/timer_component_example/timer.launch
```

The component publishes a `Driver` on `/carstatus/channel` every 10 ms and
logs each message. Stop it with Ctrl+C.
