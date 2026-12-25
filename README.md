# WheelOS Core

`wheelos_core` is the WheelOS runtime foundation for message-oriented
autonomous-driving applications. It provides the Cyber RT stack used for
publish/subscribe channels, service/client RPC, components, scheduling,
topology discovery, shared-memory and RTPS transport, record/replay, native
tools, and Python bindings.

The project is open source and is built with Bazel. Application code uses the
public `//cyber` target; the runtime, tools, examples, and Python packages are
delivered as relocatable runtime products.

## Try it in the development container

The shortest supported path uses the Ubuntu 22.04 CPU development container:

```bash
docker pull registry.cn-hangzhou.aliyuncs.com/wheelos/core:dev-x86_64-22.04-cpu
bash docker/enter_container.sh

bazel build //:core
source bazel-bin/core/bin/setup.bash
cyber_launch start launch/timer_component_example/timer.launch
```

The timer component repeatedly logs
`timer_component_example: Write drivermsg`. Stop it with `Ctrl+C`.

Continue with the [quick start](docs/getting-started/quickstart.md), or read
the [documentation home](docs/README.md) to choose the right path.

## Choose your path

| Goal | Start here | Runtime product |
| --- | --- | --- |
| Evaluate Core and run examples | [Quick start](docs/getting-started/quickstart.md) | `//:core` |
| Install the native tools | [Install the runtime](docs/guides/operations/install-runtime.md) | `//:core_deb` |
| Build a C++ or Python application | [Development](docs/development/index.md) | Bazel public targets or `pycyber` |
| Inspect, record, or diagnose a runtime | [Tools](docs/guides/tools/index.md) | Active runtime |
| Measure performance or long-run stability | [Validation](docs/validation/index.md) | Clean Ubuntu validation runtime |
| Run GPU examples | [GPU and zero-copy](docs/guides/gpu-zero-copy.md) | GPU runtime |

`//:core` contains Core tools and CPU examples. `//:core_deb` contains the Core
tools only; it does not install the examples. See the
[compatibility matrix](docs/reference/compatibility.md) before choosing a
platform or Python package.

## Build products

```bash
bazel build //cyber                         # C++ libraries only
bazel build //:core                         # Tools + CPU examples
bazel build --config=release //:core_deb    # Installable tools-only runtime
```

Runtime products use one relocatable directory layout and are activated with
`bin/setup.bash`. See [the runtime contract](runtime/README.md) for the layout
and environment contract.

## Documentation

- [Documentation home](docs/README.md)
- [Concepts](docs/concepts/runtime-model.md)
- [Examples](docs/examples/index.md)
- [Tools](docs/guides/tools/index.md)
- [Python](docs/guides/python/index.md)
- [Development and integration](docs/development/index.md)
- [Performance and stability validation](docs/validation/index.md)
- [Runtime configuration](docs/reference/configuration.md)
- [CLI reference](docs/reference/cli/index.md)
- [Reference](docs/reference/api.md)
- [Contributing](CONTRIBUTING.md)
- [Security](SECURITY.md)
- [Support](SUPPORT.md)

The [C++ API guide](docs/doxy-docs/source/cpp-api.md) and
[Python API guide](docs/doxy-docs/source/python-api.md) summarize the
code-level reference.
Task guides explain the supported workflows and link to the relevant source
and tests.
