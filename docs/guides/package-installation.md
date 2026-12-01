# Package installation and run

Build the Core tools-only runtime inside the Core Ubuntu container:

```bash
bazel build --config=ci //:core_deb
DEB="$(bazel cquery --config=ci //:core_deb --output=files | grep '\.deb$')"
```

Install the resulting Debian package using your deployment procedure. It
places the relocatable runtime in `/opt/wheelos/core` and exposes its command
wrappers on `PATH` through `/etc/profile.d/wheelos-core.sh`; installation does
not start devices or processes. In a new login shell run:

```bash
cyber_launch --help
```

To load the full runtime environment into an existing shell (including Python
paths and `WHEELOS_RUNTIME_ROOT`), run:

```bash
source /opt/wheelos/core/bin/setup.bash
```

This package contains Core tools, not example modules. To deliver and run
examples, assemble `//examples:runtime_package` or
`//examples:runtime_install` as described in
[source build and run](source-build-and-run.md).
