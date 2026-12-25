# Develop and integrate

This section turns a working WheelOS runtime into your own application. Use
the repository examples to learn the APIs, then create a separate Bazel
project, generate your message types, and package the result into a relocatable
runtime.

## Choose an integration path

| Goal | Use | Start with |
| --- | --- | --- |
| Modify WheelOS Core itself | The Core source checkout | [Build from source](build-from-source.md) |
| Build a C++ application | Public C++ targets from a Bazel project | [C++ application](cpp-application.md) |
| Build a Python application | The `pycyber` wheel or public Python Bazel targets | [Python applications](../guides/python/index.md) |
| Add a message schema | A customer-owned `.proto` and generated bindings | [Custom messages](custom-messages.md) |
| Develop a loadable component | A shared library, component registration, and a DAG | [Component development](component-development.md) |
| Deliver an application runtime | `runtime_module` and `runtime_product` | [Package a runtime](runtime-packaging.md) |

Use public Bazel targets when compiling an application. `//cyber:cyber_core`,
scheduler implementations, discovery managers, and transport backends are
runtime implementation details. See the
[public API contract](../reference/api.md) for the supported surface.

## The development loop

1. Generate or reuse message types.
2. Compile an application against the public C++ or Python API.
3. Run the application with another process or a built-in example.
4. Verify channels, services, or record files with Core tools.
5. Declare production components and resources with `runtime_module`.
6. Assemble, move, and run the product with `runtime_product`.

The first three steps are application development and do not require a
WheelOS component DAG. Add a component and runtime package when the process
must be loaded by `mainboard` or selected by a product runtime.

## Prerequisites

Start inside the Core Ubuntu 22.04 build container and build the C++
library and unified runtime once:

```bash
bash docker/enter_container.sh
bazel build //cyber
bazel build //:core
```

The first command confirms that the public C++ library compiles. The second
supplies the Python runtime, native tools, and CPU examples used to verify
interoperability.

To develop a separate Bazel project against an untagged local checkout, add the
Core module dependency and override it on the command line:

```python
bazel_dep(name = "wheelos_core", version = "1.0.6")
```

Configure the same toolchain and registries used by Core:

```text
# .bazelversion
8.8.1
```

```text
# .bazelrc
common --cxxopt=-std=c++17
common --registry=https://bcr.wheelos.cn/
common --registry=https://bcr.bazel.build/
```

```bash
bazel build \
  --override_module=wheelos_core=/path/to/core \
  //:your_target
```

Replace `/path/to/core` with the absolute path to this checkout. Use the
versioned dependency without `--override_module` when you consume a released
Core module.

## Next steps

- [Create a C++ application](cpp-application.md)
- [Create a Python application](../guides/python/index.md)
- [Define custom messages](custom-messages.md)
- [Package an application runtime](runtime-packaging.md)
