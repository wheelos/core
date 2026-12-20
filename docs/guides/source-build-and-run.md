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
Build and activate the single Core development runtime (includes CPU examples):

```bash
bazel build //:core
source bazel-bin/core/bin/setup.bash   # automatic in dev container interactive shells
cyber_launch start launch/timer_component_example/timer.launch
```

The example launch starts the timer component. To debug a single DAG instead:

```bash
mainboard -d dag/timer_component_example/timer.dag
```

Interactive `dev` container shells automatically source
`/workspace/bazel-bin/core/bin/setup.bash` once it exists; after rebuilding
`//:core` you do not need to re-source. Outside the container (or for another
product directory), source that runtime's `bin/setup.bash` explicitly.

For the message-triggered common component, see the
[common example](../../examples/components/common_component_example/README.md): it needs
both example writers before `Proc()` runs.

The runtime is relocatable. The same application directory can be left under
`bazel-bin/`, copied to another path, extracted from a tarball, or installed
by a Debian package:

```text
<runtime>/
├── bin/
├── lib/
├── conf/
├── dag/
├── launch/
└── assets/
```

Every location uses the same commands after sourcing `bin/setup.bash`.
Installation does not start processes. See
[package installation](package-installation.md) for Core and application
delivery, and [runtime modules and applications](../reference/runtime-composition.md)
for declarations and resource lookup.

Python examples use the launcher under `bin/python_examples/`. With the runtime
active, run `"$WHEELOS_RUNTIME_ROOT/bin/python_examples/example" listener` and
`"$WHEELOS_RUNTIME_ROOT/bin/python_examples/example" talker` in separate
terminals.

See [common](../../examples/components/common_component_example/README.md) and
[timer](../../examples/components/timer_component_example/README.md) for standalone runs.
