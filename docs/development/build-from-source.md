# Build Core from source

Use the source-tree workflow when you are changing Core or need the bundled
examples. It produces a relocatable development runtime under `bazel-bin/`.

## Enter the development container

From the repository root:

```bash
docker pull registry.cn-hangzhou.aliyuncs.com/wheelos/core:dev-x86_64-22.04-cpu
bash docker/enter_container.sh
```

The CPU image is the supported default for the quick start. For GPU work, see
[GPU and zero-copy](../guides/gpu-zero-copy.md). The container image guide
documents CPU/GPU and test variants.

## Choose the build target

| Target | Result | Use when |
| --- | --- | --- |
| `//cyber` | C++ library targets | Compile or test the library only |
| `//:core` | Core tools and CPU examples | Develop, evaluate, and run examples |
| `//:core_deb` | Tools-only Debian package | Install a runtime without examples |

`bazel build //cyber` does not refresh `bazel-bin/core/`. Build `//:core`
before running the development runtime.

## Build and activate `//:core`

Inside the container:

```bash
bazel build //:core
source bazel-bin/core/bin/setup.bash
```

Activation sets `WHEELOS_RUNTIME_ROOT`, `PATH`, `LD_LIBRARY_PATH`, and
`PYTHONPATH`. The runtime does not depend on the caller's working directory.
Use the runtime's `bin/setup.bash` every time you switch to a different
product directory.

## Run the timer component

```bash
cyber_launch start launch/timer_component_example/timer.launch
```

The component publishes on `/carstatus/channel` every 10 ms and logs
`timer_component_example: Write drivermsg`. Press `Ctrl+C` to stop it.

For the single-DAG form, run:

```bash
mainboard -d dag/timer_component_example/timer.dag
```

## Run a multi-process example

The common component waits for messages from two independent writers. Read
the [common component example](https://github.com/wheelos/core/blob/main/examples/components/common_component_example/README.md)
before starting it; it requires three terminals.

## Offline builds

Vendor mode is an opt-in workflow for air-gapped source builds. Generate and
publish the bundle while network access is available:

The bundle script requires Git, which is supplied by the test container rather
than the development container. Exit the development container and enter the
CPU test image from the host:

```bash
docker pull registry.cn-hangzhou.aliyuncs.com/wheelos/core:test-x86_64-22.04-cpu
CORE_MODE=test bash docker/enter_container.sh
```

Run the bundle creation inside that container:

```bash
bazel mod deps --config=release --lockfile_mode=update
bash scripts/release/build_vendor_bundle.sh --outdir artifacts/vendor
```

The bundle contains the source snapshot, `vendor/bazel`, and
`MODULE.bazel.lock`. It does not contain `bazel-external`; Bazel recreates it
when extracting the vendor tree.

To build from an extracted bundle without downloads:

```bash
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

Extract the bundle into a writable directory. Keep the lockfile and
`vendor/bazel` together, use a fresh output root and repository cache, and do
not mount `vendor/bazel` read-only.

## Runtime layout

The resulting application directory is relocatable:

```text
<runtime>/
├── bin/
├── lib/
├── conf/
├── dag/
├── launch/
└── assets/
```

See the
[runtime contract](https://github.com/wheelos/core/blob/main/runtime/README.md) for lookup rules and
packaging behavior.

## Next

- [Run the example sequence](../examples/index.md)
- [Create a component](component-development.md)
- [Install the tools-only package](../guides/operations/install-runtime.md)
- [Package an application runtime](runtime-packaging.md)
