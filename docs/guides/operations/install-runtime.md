# Install and verify the runtime package

Use this path for a tools-only runtime on an Ubuntu 22.04 target. Build the
package inside the Core development container, then install the resulting
`.deb` on the target.

## Build the package

Inside the container:

```bash
bazel build --config=release //:core_deb
DEB="$(bazel cquery --config=release //:core_deb --output=files | grep '\.deb$')"
```

The development container runs without root and has no `sudo`. Copy the
resulting package to the target and install it there.

## Install and activate

On the target Ubuntu 22.04 machine:

```bash
sudo apt install ./wheelos-core_*.deb
source /opt/wheelos/core/bin/setup.bash
```

The package places the relocatable runtime under `/opt/wheelos/core`. It does
not modify shell startup files and does not start any process.

## Verify the tools

Run commands from the same shell after sourcing `setup.bash`:

```bash
cyber_launch --help
cyber_recorder --help
cyber_diag
```

Successful help commands exit normally and list commands or options.
`cyber_diag` prints one result per host/runtime check and a summary. Review any
warnings or failures before starting an application.

## What the package contains

`//:core_deb` is assembled from the tools-only runtime. It contains Core tools
and runtime libraries, not example modules. Do not run repository example
commands against an installed package unless an application product has added
those modules.

Application repositories build and package their own runtime target using the
same layout described in
[runtime packaging](../../development/runtime-packaging.md).
Release qualification is separate and follows the
[release qualification gate](../../validation/release-qualification.md).

## Next

- [Run runtime tools](../tools/index.md)
- [Understand the runtime layout](../../reference/runtime-layout.md)
- [Package an application runtime](../../development/runtime-packaging.md)
