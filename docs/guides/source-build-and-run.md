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
Build and activate the CPU example runtime:

```bash
bazel build //:robot
source bazel-bin/robot/bin/setup.bash
cyber_launch start launch/robot/robot.launch
```

The example launch starts the timer component. To debug a single DAG instead:

```bash
mainboard -d dag/timer_component_example/timer.dag
```

Each shell needs the selected runtime setup. A new development-container shell
automatically sources `bazel-bin/robot/bin/setup.bash` if it already exists;
the shell in which the first build just finished still needs the explicit
`source` above. Ordinary Linux users source the setup themselves.

For the message-triggered common component, see the
[common example](../../examples/common_component_example/README.md): it needs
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

Python examples share packaged launchers under `bin/`. With the runtime active,
run `example listener` and `example talker` in separate terminals.

See [common](../../examples/common_component_example/README.md) and
[timer](../../examples/timer_component_example/README.md) for standalone runs.
