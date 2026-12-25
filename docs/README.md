# WheelOS Core documentation

Use this page to choose the path that matches your goal. The documentation is
organized by the work you need to do, not by the layout of the source tree.

## Start here

1. [Choose your path](getting-started/installation.md) — decide whether to
   evaluate, deploy, integrate, or work on Core itself.
2. [Check prerequisites](getting-started/prerequisites.md) — confirm the
   platform, container, and toolchain.
3. [Quick start](getting-started/quickstart.md) — build the development
   runtime and run the timer component.

You should see the expected timer log within the quick-start steps. If a
command fails, use the [troubleshooting guide](guides/operations/troubleshooting.md)
before changing the environment.

## Learn and use Core

- [Concepts](concepts/runtime-model.md) — understand the runtime, nodes,
  channels, services, components, and runtime products.
- [Application guides](guides/pubsub-basics.md) — publish/subscribe, RPC,
  parameters, components, record/replay, and GPU zero-copy.
- [Examples](examples/index.md) — run the bundled examples in a deliberate
  order and verify each result.
- [Tools](guides/tools/index.md) — choose and use launch, inspection, record,
  and diagnostic tools.
- [Python](guides/python/index.md) — choose a Python runtime mode, write an
  application, define messages, and work with record files.

## Build and extend

- [Development](development/index.md) — build Core, create your own C++ or
  Python application, use public Bazel targets, and package a runtime.
- [Custom messages](development/custom-messages.md) — define and generate
  application message types.
- [Runtime configuration](reference/configuration.md) and
  [environment variables](reference/environment-variables.md) — configure
  transport, scheduler, simulation, and Metrics.
- [Delivery semantics](reference/delivery-semantics.md) — understand
  submission, queueing, ordering, and shutdown guarantees.
- [Public API contract](reference/api.md) — identify targets and schemas that
  external projects may depend on.
- [Runtime layout](reference/runtime-layout.md) — understand the shared
  relocatable runtime directory.
- [Testing and debugging Core](development/testing.md) — choose the owning
  test layer and preserve reproducible evidence.

## Validate and operate

- [Validation](validation/index.md) — choose correctness, performance,
  stability, leak, and release-qualification evidence.
- [Performance testing](validation/performance.md) — run the repository
  benchmark baseline and interpret throughput, latency, loss, and zero-copy.
- [Stability testing](validation/stability.md) — run the two-hour Pub/Sub,
  packet-integrity, memory-watermark, and Valgrind leak checks.
- [Install the runtime package](guides/operations/install-runtime.md) — install the
  tools-only runtime on Ubuntu.
- [Runtime Metrics](guides/operations/runtime-metrics.md) — enable and inspect
  per-process queues, callbacks, latency, drops, and transport errors.
- [CLI reference](reference/cli/index.md) — look up commands, subcommands, and
  key options; use [runtime tools](guides/tools/index.md) to choose a tool by
  task.
- [Compatibility](reference/compatibility.md) — review supported platforms,
  toolchain versions, and runtime boundaries.
- [Glossary](doxy-docs/source/terms.md) — shared terminology.

## Project and contribution

- [Source and architecture](project/architecture.md)
- [Contributing](project/contributing.md)
- [Releases and verification](project/releases.md)
- [Security policy](https://github.com/wheelos/core/blob/main/SECURITY.md)
- [Support](https://github.com/wheelos/core/blob/main/SUPPORT.md)

## Documentation conventions

Every task guide answers four questions:

1. Which runtime or integration mode does it apply to?
2. What must already be available?
3. Which commands produce the result?
4. How can the reader verify success?

Generated API documentation describes signatures and implementation details.
It does not redefine the supported public surface in the
[API contract](reference/api.md).
