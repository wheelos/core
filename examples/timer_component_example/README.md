# Timer component example

This package defines its own `runtime_module` (`:timer_component_example`) and
a minimal standalone `runtime_product` (`:runtime`) with `default_dag` set to
`dag/timer_component_example/timer.dag`. Business modules normally export
`runtime_module` only and let a product package assemble `runtime_product`;
`//examples:runtime` also composes this module.

Inside the Core container, activate the standalone runtime once and start via
`mainboard` or `cyber_launch`:

```bash
use-runtime //examples/timer_component_example:runtime
mainboard -d dag/timer_component_example/timer.dag
# Or: cyber_launch start launch/timer_component_example/timer.launch
```

For a one-shot Bazel run without shell activation:

```bash
bazel run --config=ci //examples/timer_component_example:runtime_run
```

The component publishes a `Driver` on `/carstatus/channel` every 10 ms and
logs each message. Stop it with Ctrl+C.
