# Source build and run

Pull and enter Core's x86_64 Ubuntu 22.04 CPU build container from the Core
checkout:

```bash
docker pull registry.cn-hangzhou.aliyuncs.com/wheelos/core:dev-x86_64-22.04-cpu
bash docker/enter_container.sh
```

The persistent container uses the invoking UID/GID, private IPC and reusable
caches; entering it again opens another shell in the same IPC namespace.
The image must be available locally. See [container images](../../docker/README.md)
for GPU and test selection, image updates and local builds.
Activate the CPU example product once inside the container:

```bash
use-runtime //examples:runtime
```

Every interactive shell in the container remembers the active runtime
automatically (`use-runtime --clear` disables it, and Bazel invocations stay
isolated from runtime environment variables).

In the first terminal run:

```bash
cyber_launch start launch/common_component_example/common.launch
# Or directly: mainboard -d dag/common_component_example/common.dag
```

In two other terminals entering the container (`bash docker/enter_container.sh`),
the environment is already active—run `channel_test_writer` and
`channel_prediction_writer` directly. The component logs
`Start common component Proc` when it receives both streams. Stop each process
with Ctrl+C.

The runtime is relocatable: `//examples:runtime_package` produces a tarball,
and `bazel run --config=ci //examples:runtime_install -- --destdir=/path/to/runtime`
installs the identical layout (load it with `source /path/to/runtime/bin/setup.bash`
or activate it inside the container via `use-runtime --path /path/to/runtime`).
Both provide `bin/setup.bash`, `bin/run`, `bin/commands/`,
`bin/modules/<module>/`, and the same DAG/launch paths. Installation does not
start processes. Single-component examples under `examples/common_component_example`
and `examples/timer_component_example` also define their own `:runtime` product
targets for isolated builds.

Python examples share one packaged launcher. With the runtime active, run
`example listener` and `example talker` in separate terminals (or directly via
`"$WHEELOS_RUNTIME_ROOT/bin/modules/python_examples/example"`).

See [common](../../examples/common_component_example/README.md) and
[timer](../../examples/timer_component_example/README.md) for standalone runs.
