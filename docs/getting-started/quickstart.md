# Quick start

From the Core checkout, enter the Ubuntu container:

```bash
bash docker/enter_container.sh
```

Activate the standalone timer component example once, then start it with
`mainboard` or `cyber_launch`:

```bash
use-runtime //examples/timer_component_example:runtime
mainboard -d dag/timer_component_example/timer.dag
# Or: cyber_launch start launch/timer_component_example/timer.launch
```

Look for `timer_component_example: Write drivermsg` and stop with Ctrl+C.
The active runtime stays remembered across container terminals until you run
`use-runtime` on another target or `use-runtime --clear`.

To create your own component, follow
[component development](../guides/component-development.md). For the combined
CPU example product (`//examples:runtime`), multi-process common example, and
other commands, see [source build and run](../guides/source-build-and-run.md).
For installed Core tools see [package installation](../guides/package-installation.md).
