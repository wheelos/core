# Project Name

wheelos_core

# Overview

`wheelos_core` is the WheelOS runtime foundation for message passing and middleware coordination. The repository implements the Cyber RT stack used for publish/subscribe channels, service/client RPC, component lifecycle management, coroutine-style scheduling, topology discovery, shared-memory and RTPS transport, record/playback, native tools, and Python bindings.

The code is organized under `cyber/`, with the public C++ entry point exposed through `cyber/cyber.h`. The project is built with Bazel and ships native runtime tools such as `cyber_launch`, `cyber_monitor`, and `cyber_recorder`.

The [runtime layout](runtime/README.md) defines one relocatable application
directory for source builds and installations. Build a product, source its
`bin/setup.bash`, and run the native Cyber tools.

# Role in WheelOS

`wheelos_core` sits in the WheelOS Runtime layer and provides the message-oriented middleware runtime used by higher-level components and applications.

```text
WheelOS
 |
 +--- Runtime
      |
      +--- wheelos_core
           |
           +--- cyber runtime
           |    +--- Node / Channel / Service APIs
           |    +--- Scheduler and task execution
           |    +--- Transport: INTRA / SHM / RTPS
           |    +--- Topology and service discovery
           |    +--- Record, tools, and Python integration
           |
           +--- examples
           +--- docs and release tooling
```

# Architecture

```text
Application / Component
          |
          v
+-----------------------------------------------+
| Node API (CreateNode / Channel / Service)     |
+-----------------------------------------------+
          |
          +----------------------+------------------+
          |                      |
          v                      v
+-------------------+   +----------------------------+
| Scheduler / Task  |   | Component loader / lifecycle |
+-------------------+   +----------------------------+
          |
          v
+-----------------------------------------------+
| Topology manager / service discovery          |
+-----------------------------------------------+
          |
          v
+-----------------------------------------------+
| Transport layer                                |
| INTRA / SHM / RTPS / QoS / message routing    |
+-----------------------------------------------+
          |
          v
Subscriber / Receiver / Proc() execution
```

Applications depend on `//cyber` or the explicit targets in the
[public API contract](docs/reference/api.md#supported-public-surface).
`//cyber:cyber_core`, discovery managers, scheduler policies, and transport
backends are internal implementation targets, not external APIs.

The main ownership boundaries are:

| Directories | Responsibility |
| --- | --- |
| `node/`, `service/`, `parameter/`, `gpu/` | Application APIs and their adapters; RPC uses transport directly rather than Node internals |
| `component/`, `mainboard/`, `class_loader/` | Component contracts, process assembly, and dynamic loading |
| `scheduler/`, `croutine/`, `task/`, `timer/` | Dispatch policies, execution contexts, task submission, and timers |
| `data/`, `blocker/` | Scheduling data buffers/fusion and publish/observe caches; simulation Node adapters live in `node/internal/` |
| `transport/`, `service_discovery/` | Data backends and topology control; GPU Node control-plane adapters live in `gpu/`, not the backend |
| `record/`, `tools/`, `python/` | Record-file library, runtime commands, and language bindings |

Paths in this table are relative to `cyber/`. The public SDK distinguishes
supported header roots from the internal support headers needed to compile
C++ templates; it does not export the entire runtime dependency graph.

# Installation

## Enter the build environment

From the Core checkout, pull the CPU image and enter:

```bash
docker pull registry.cn-hangzhou.aliyuncs.com/wheelos/core:dev-x86_64-22.04-cpu
bash docker/enter_container.sh
```

The Core Ubuntu container supplies the build tools and uses the invoking
user's UID/GID. See [container images](docker/README.md) for GPU and test
containers, updates and local builds, and
[source build and run](docs/guides/source-build-and-run.md) for examples.

## Build the project

Use Bazel **8.8.1**, matching Apollo-Lite. Bazelisk reads the version from
`.bazelversion`; a separately installed `bazel` binary must match it.
Protobuf 36.2 generates Python code requiring `protobuf>=7.36.2,<8`.
Abseil and GoogleTest remain at the latest versions compatible with
Protobuf's Abseil compatibility level 1.

```bash
# Single development runtime: Core tools + CPU examples (use --config=release for optimized/stripped output)
bazel build //:core

# Library-only build / unit tests (does not refresh bazel-bin/core/)
bazel build //cyber
bazel test //cyber/message/...
```

Run builds inside the container. In `dev` mode, interactive shells
automatically source `/workspace/bazel-bin/core/bin/setup.bash` once built.
For CI or release validation with the repository's default cache settings, see
`scripts/build.sh` and the
[test ownership and release workflow](docs/guides/release-and-verification.md).

## Offline / vendor build mode

Vendor mode is an opt-in Bazel
workflow for offline or air-gapped builds. Generate the lockfile and vendor
tree while online, then publish a self-contained archive:

```bash
bazel mod deps --config=release --lockfile_mode=update
bash scripts/release/build_vendor_bundle.sh --outdir artifacts/vendor
```

The script refreshes the Bazel 8.8.1-compatible `MODULE.bazel.lock`, runs
`bazel vendor --lockfile_mode=update`, validates `//:core_deb`, and writes
an archive such as
`artifacts/vendor/wheelos_core_vendor_<timestamp>.tar.gz`. The archive
contains the source snapshot, `vendor/bazel` repositories and registry files,
and the lockfile. It does not contain `bazel-external`, which Bazel recreates
at runtime.

To compile from the archive, extract it into a writable directory. Keep the
lockfile and vendor tree together, use a fresh output root and empty repository
cache, and disable downloads:

```bash
mkdir -p /work/wheelos-vendor
tar -xzf artifacts/vendor/wheelos_core_vendor_<timestamp>.tar.gz \
  -C /work/wheelos-vendor
cd /work/wheelos-vendor/repo
mkdir -p /tmp/empty-repository-cache
bazel \
  --output_user_root=/tmp/wheelos-vendor-output \
  build \
  --config=release \
  --lockfile_mode=error \
  --vendor_dir=vendor/bazel \
  --repository_cache=/tmp/empty-repository-cache \
  --repository_disable_download \
  //:core_deb
```

For strict validation, run the extracted tree in an Ubuntu 22.04 container
with Docker `--network none`. Do not mount `vendor/bazel` read-only: Bazel
must create the runtime `bazel-external` symlink. Do not delete the lockfile
or use `--lockfile_mode=off`, because Bazel then falls back to remote
registries.

## Install the runtime bundle

Build inside the container, then install the resulting `.deb` on the host or
target Ubuntu 22.04 machine (the `dev` container is non-root and has no `sudo`):

```bash
# Inside the Core container:
bazel build --config=release //:core_deb
DEB="$(bazel cquery --config=release //:core_deb --output=files | grep '\.deb$')"

# On the host or target machine:
sudo apt install "$DEB"
source /opt/wheelos/core/bin/setup.bash
cyber_launch --help
```

The Debian package provides the tools-only runtime under `/opt/wheelos/core`.
Release and validation scripts under `scripts/release/` require `git`; run them
in the test container (`CORE_MODE=test bash docker/enter_container.sh`).

# Examples

CPU examples are included in the single `//:core` development runtime:

```bash
bazel build //:core
source bazel-bin/core/bin/setup.bash   # automatic in dev container interactive shells
cyber_launch start launch/timer_component_example/timer.launch
```

See [source build and run](docs/guides/source-build-and-run.md) for the Core
Ubuntu container and common/timer examples.

# Documentation

Start with the [documentation index](docs/README.md) for the complete, categorized
guide list.

- **Getting started:** [Installation](docs/getting-started/installation.md) ·
  [Quick start](docs/getting-started/quickstart.md) ·
  [Deployment options](docs/guides/build-and-run.md)
- **Runtime and applications:** [Pub/Sub](docs/guides/pubsub-basics.md) ·
  [Service and Client](docs/guides/service-client.md) ·
  [GPU zero-copy](docs/guides/gpu-zero-copy.md) ·
  [Record and Replay](docs/guides/record-and-replay.md) ·
  [Scheduler optimization](docs/guides/scheduler-optimization.md)
- **Development and operations:** [Component development](docs/guides/component-development.md) ·
  [Secondary development and integration](docs/guides/secondary-development.md) ·
  [Performance testing](docs/guides/performance-testing.md) ·
  [Release validation](docs/guides/release-validation.md) ·
  [Common issues](docs/troubleshooting/common-issues.md)
- **Reference:** [Generated API](docs/reference/api.md) ·
  [Doxygen/Sphinx index](docs/doxy-docs/source/index.md) ·
  [C++ API](docs/doxy-docs/source/cpp-api.md) ·
  [Python API](docs/doxy-docs/source/python-api.md) ·
  [Terms](docs/doxy-docs/source/terms.md)
- **Examples:** [Common component](examples/components/common_component_example/README.md) ·
  [Timer component](examples/components/timer_component_example/README.md)

The guides are the recommended entry point for installation and runtime usage;
generated API documentation remains the code-level reference.
