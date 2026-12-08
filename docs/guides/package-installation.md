# Package installation and run

Build the Core tools-only runtime inside the Core Ubuntu container:

```bash
bazel build --config=ci //:core_deb
DEB="$(bazel cquery --config=ci //:core_deb --output=files | grep '\.deb$')"
```

Install the resulting Debian package using your deployment procedure. It
places the relocatable runtime in `/opt/wheelos/core` without modifying shell
startup files or starting processes. In each shell, run:

```bash
source /opt/wheelos/core/bin/setup.bash
cyber_launch --help
```

This package contains Core tools, not example modules. Application repositories
build and package their own runtime target using the same layout described in
[source build and run](source-build-and-run.md).

## Application runtime

The Core checkout provides a complete example application. A developer or
release builder can create either delivery format:

```bash
bazel build //:robot_tar //:robot_deb
```

Deliver the resulting archive or Debian package to the target machine. After
installing the example `robot` DEB, the user runs:

```bash
source /opt/wheelos/robot/bin/setup.bash
cyber_launch start launch/robot/robot.launch
# Single DAG:
mainboard -d dag/timer_component_example/timer.dag
```

Alternatively, extract the tar archive into a chosen runtime directory and
source that directory's `bin/setup.bash`; the launch and DAG commands are
identical. A deployed runtime user needs neither the checkout nor Bazel.
Build and qualification are separate: the mandatory release gates are
documented in [release and verification](release-and-verification.md).
