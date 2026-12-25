# Choose your path

Select the mode that matches what you need to do. The main distinction is
whether you are building or running a runtime product, or depending on Core as
an SDK.

## Evaluate or run examples

Use the source checkout, the CPU development container, and the `//:core`
runtime.

- [Quick start](quickstart.md) is the shortest path to a running component.
- [Examples](../examples/index.md) is the complete, ordered example catalog.
- [Build Core from source](../development/build-from-source.md) explains the
  underlying build and runtime setup.

`//:core` contains the Core tools and CPU examples. This is the right product
for evaluation and source-tree development.

## Install the runtime tools

Use `//:core_deb` when you need the native tools on an Ubuntu target and do
not need the repository examples.

- [Package installation and run](../guides/operations/install-runtime.md)

The installed package contains Core tools and runtime libraries only. It does
not contain `examples/`.

## Develop an application

Choose one of these integration modes before writing code:

| Application | Recommended entry | Core dependency |
| --- | --- | --- |
| C++ Bazel workspace | [C++ application](../development/cpp-application.md) | `@wheelos_core//cyber` |
| Python package user | [Python guide](../guides/python/index.md) | `pycyber` wheel |
| Bazel-managed Python workspace | [Python guide](../guides/python/index.md) | `@wheelos_core//cyber/python/pycyber:cyber` |
| Product assembled with Core modules | [Runtime packaging](../development/runtime-packaging.md) | `runtime_module` and `runtime_product` |

For performance, long-run stability, leak, or release acceptance work, use
[Testing and validation](../validation/index.md) after the runtime is
available.

Use [Develop and integrate](../development/index.md) for the complete
comparison of checkout, released Bazel dependency, runtime bundle, and Python
wheel modes.

## Work on Core itself

Use the source checkout and development container. Start with
[prerequisites](prerequisites.md), then
[build-from-source guide](../development/build-from-source.md), and follow the
repository [contribution workflow](https://github.com/wheelos/core/blob/main/CONTRIBUTING.md).

## Next

- [Check prerequisites](prerequisites.md)
- [Run the quick start](quickstart.md)
- [Browse examples](../examples/index.md)
