# Installation and setup

Choose the deployment mode that matches your goal.

## Choose a deployment path

### Source build and run

Use this path when you are working from a repository checkout and want to build and run examples directly from the source tree.

- [Source build and run](../guides/source-build-and-run.md)

### Package installation and run

Use this path when you want the installed runtime bundle and a system-level entry point.

- [Package installation and run](../guides/package-installation.md)

## Build prerequisites

For source builds, use the Core Ubuntu container described in
[source build and run](../guides/source-build-and-run.md); it supplies the build
tools without installing them on the host. An already-built runtime package
does not require the source build toolchain to run.

Source builds use Bzlmod and the configured Bazel registries. Provide registry
access or use the repository's vendor/offline build flow.

## Decision guide

- Use the source build path when you are developing from the repository checkout.
- Use the package installation path when you want the installed runtime bundle.
- Use [Secondary development and integration](../guides/secondary-development.md) when you are writing a downstream Bazel project that depends on `wheelos_core`.

## Next

- [Quick start](quickstart.md)
- [Deployment options](../guides/build-and-run.md)
- [Secondary development and integration](../guides/secondary-development.md)
- [Common component example](../../examples/components/common_component_example/README.md)
