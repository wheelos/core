# Common component example

This package defines its own `runtime_module` (`:common_component_example`)
for the component library, writers, DAG, and launch file, plus a standalone
`runtime_product` (`:runtime`) so it can run without building the rest of
`//examples`. Business modules normally export `runtime_module` only and let a
product package assemble `runtime_product`; `//examples:runtime` demonstrates
composing this module alongside the other example modules.

Inside the Core container, activate `//examples/common_component_example:runtime`
once (persisted across container terminals):

```bash
use-runtime //examples/common_component_example:runtime
```

In Terminal 1, start the component with Launch or `mainboard`:

```bash
cyber_launch start launch/common_component_example/common.launch
# Or: mainboard -d dag/common_component_example/common.dag
```

In two additional terminals entering the container (`bash docker/enter_container.sh`),
the active runtime is already loaded—run `channel_test_writer` and
`channel_prediction_writer` directly. The component logs
`Start common component Proc` after receiving both streams. Stop with Ctrl+C.
