# Architecture

WheelOS Core provides the message-oriented runtime beneath WheelOS
applications. It is an application infrastructure library and process
runtime, not a complete autonomous-driving stack.

## Runtime responsibilities

```text
Application or component
            |
            v
      Node / Component API
            |
            +----------------------+
            |                      |
            v                      v
    Scheduler and tasks     Services and parameters
            |
            v
Topology discovery and transport
      INTRA / SHM / RTPS / GPU
```

Applications use these capabilities through supported public APIs:

- publish/subscribe channels;
- service/client request-response;
- parameter service;
- timer and message-triggered components;
- coroutine-style tasks and timers;
- shared-memory, intra-process, RTPS, and GPU data transfer;
- record and replay;
- native runtime tools and Python bindings.

## Runtime products

Applications are assembled into a relocatable directory containing
executables, shared libraries, configuration, DAG files, launch files, and
assets. `runtime_module` declares module-owned inputs and `runtime_product`
assembles Core tools and selected modules into that directory.

`bin/setup.bash` is the only shell activation entry point. Runtime files are
resolved from the selected product root, so the same product works from Bazel
output, an archive, or an installed package.

The [runtime composition reference](../reference/runtime-composition.md)
defines module and product assembly. The
[runtime layout contract](https://github.com/wheelos/core/blob/main/runtime/README.md) defines lookup rules.

## Public versus internal surface

The supported public C++ surface starts with `//cyber`; narrower public
packages are listed in the [API contract](../reference/api.md). Runtime
internals such as scheduler policies, discovery managers, transport
implementations, and class-loader internals are not stable downstream APIs.

Generated code documentation can include internal implementation details.
That inclusion does not make the corresponding target public.

## Source map

| Source area | Responsibility |
| --- | --- |
| `cyber/node`, `cyber/service`, `cyber/parameter` | Application APIs |
| `cyber/component`, `cyber/mainboard`, `cyber/class_loader` | Component loading and process assembly |
| `cyber/scheduler`, `cyber/croutine`, `cyber/task`, `cyber/timer` | Dispatch, execution, and time |
| `cyber/transport`, `cyber/service_discovery` | Data transport and topology |
| `cyber/record`, `cyber/tools` | Record files and runtime commands |
| `cyber/python` | Python bindings |
| `runtime` | Relocatable runtime rules |
| `examples` | Runnable integration examples |

For implementation structure, start from the
[C++ API guide](../doxy-docs/source/cpp-api.md) and
[Python API guide](../doxy-docs/source/python-api.md).
