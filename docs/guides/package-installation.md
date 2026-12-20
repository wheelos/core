# Package installation and run

Build the Core tools-only runtime inside the Core Ubuntu container:

```bash
bazel build --config=release //:core_deb
DEB="$(bazel cquery --config=release //:core_deb --output=files | grep '\.deb$')"
```

Install the resulting Debian package on the host or target Ubuntu 22.04
machine (the `dev` container runs non-root without `sudo`). It
places the relocatable runtime in `/opt/wheelos/core` without modifying shell
startup files or starting processes. In each shell, run:

```bash
source /opt/wheelos/core/bin/setup.bash
cyber_launch --help
```

Release and validation scripts under `scripts/release/` require `git`; run them
in the test container (`CORE_MODE=test bash docker/enter_container.sh`).

This package contains Core tools, not example modules (`//:core_deb` builds from
a private tools-only runtime sharing the same C++ cache as `//:core`).
Application repositories build and package their own runtime target using the
same layout described in [source build and run](source-build-and-run.md).
Build and qualification are separate: the mandatory release gates are
documented in [release and verification](release-and-verification.md).
