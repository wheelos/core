# Common component example

This package exports a `runtime_module` contribution containing the component
library, writers, DAG, and launch file.

Inside the Core container, build and source the unified dev runtime:

```bash
bazel build //:core
source bazel-bin/core/bin/setup.bash
```

In Terminal 1, start the component with Launch or `mainboard`:

```bash
cyber_launch start launch/common_component_example/common.launch
# Or: mainboard -d dag/common_component_example/common.dag
```

In two additional terminals entering the container (`bash docker/enter_container.sh`),
source the same runtime setup, then run
`"$WHEELOS_RUNTIME_ROOT/bin/common_component_example/channel_test_writer"` and
`"$WHEELOS_RUNTIME_ROOT/bin/common_component_example/channel_prediction_writer"`.
The component logs
`Start common component Proc` after receiving both streams. Stop with Ctrl+C.
