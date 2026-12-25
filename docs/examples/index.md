# Examples

The examples form a short, verifiable path from the first running process to
specialized transport and hardware use cases. Start with the timer component;
introduce more processes only after the development runtime is working.

## Recommended order

```text
timer component
  └── C++ publish/subscribe
        └── service and parameter
              └── common component
                    ├── record and replay
                    ├── Python applications
                    └── zero-copy and GPU
```

## Example matrix

| Example | What it validates | Runtime product | Processes |
| --- | --- | --- | --- |
| [Timer component](timer-component.md) | Component loading, timer trigger, logging | `//:core` | 1 |
| [C++ publish/subscribe](cpp-pubsub.md) | Typed channel discovery and delivery | `//:core` | 2 |
| [Service and parameter](cpp-service-parameter.md) | Request/response and runtime parameters | `//:core` | 1 or 2 |
| [Common component](common-component.md) | Multi-input component trigger | `//:core` | 3 |
| [Python](python.md) | Python lifecycle and communication APIs | `//:core`; wheel for downstream apps | 1–2 |
| [Record and replay](record-play.md) | Recording, inspection, playback, POD round trip | `//:core` | 1–2 |
| [Zero-copy and GPU](zero-copy-gpu.md) | Borrowed POD buffers and GPU transport | `//:core` or GPU runtime | 2 |

## Runtime products

The normal example runtime is built and activated with:

```bash
bazel build //:core
source bazel-bin/core/bin/setup.bash
```

`//:core` contains the Core tools and CPU examples. It is the development and
validation product.

The installed `//:core_deb` package contains Core tools, but not the example
modules. Run repository examples from `//:core`; use the installed package to
deploy and operate Core tools and application products.

GPU examples use a separate CUDA-enabled target:

```bash
bazel build --config=cuda //examples/gpu:gpu_runtime
source bazel-bin/examples/gpu/gpu_runtime/bin/setup.bash
```

## Example source

Run instructions and source live together under
[`examples/`](https://github.com/wheelos/core/tree/main/examples). Each directory and `BUILD` target is the
implementation reference for the matching page.

## Next steps

- [Quick start](../getting-started/quickstart.md)
- [Runtime model](../concepts/runtime-model.md)
- [Tools guide](../guides/tools/index.md)
