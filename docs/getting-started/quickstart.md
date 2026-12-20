# Quick start

From the Core checkout, enter the Ubuntu container:

```bash
bash docker/enter_container.sh
```

Build the Core development runtime (includes CPU examples):

```bash
bazel build //:core
source bazel-bin/core/bin/setup.bash   # automatic in dev container interactive shells
```

Start the timer component with `mainboard` or `cyber_launch`:

```bash
mainboard -d dag/timer_component_example/timer.dag
# Or: cyber_launch start launch/timer_component_example/timer.launch
```

Look for `timer_component_example: Write drivermsg` and stop with Ctrl+C.
Interactive `dev` container shells auto-source
`/workspace/bazel-bin/core/bin/setup.bash` when entering the container once it
exists. After the very first `bazel build //:core`, run `source` once in that
current terminal (or open a new container terminal); subsequent rebuilds do not
need re-sourcing.

To create your own component, follow
[component development](../guides/component-development.md). For the multi-process
common example and other commands, see
[source build and run](../guides/source-build-and-run.md).
For installed Core tools see [package installation](../guides/package-installation.md).
