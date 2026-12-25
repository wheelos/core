# Prerequisites

The quick start uses the repository's Ubuntu 22.04 development container. The
container provides the supported build toolchain and avoids installing Bazel
and C++ dependencies on the host.

## Required host software

- Docker with permission to run containers.
- Enough disk space for the development image, Bazel output, and dependency
  caches.
- Network access to `registry.cn-hangzhou.aliyuncs.com` for the development
  image.
- Network access to the configured Bazel registries, unless you use the
  [offline/vendor workflow](../development/build-from-source.md#offline-builds).

For GPU examples, the host must also provide a compatible NVIDIA driver and
the Docker NVIDIA runtime. The CPU quick start does not require a GPU.

## Supported quick-start platform

The published development image documented by this guide is:

```text
Ubuntu 22.04
x86_64
CPU
```

Pull and enter it from the repository root:

```bash
docker pull registry.cn-hangzhou.aliyuncs.com/wheelos/core:dev-x86_64-22.04-cpu
bash docker/enter_container.sh
```

The repository pins Bazel to `8.8.1`. Bazelisk and direct `bazel`
installations both use that version. The container also supplies the C++,
Python, and packaging dependencies used by the development image.

## Check that you are in the correct directory

Run commands from the repository root inside the container. It contains
`MODULE.bazel`, `BUILD`, `cyber/`, and `examples/`:

```bash
pwd
ls MODULE.bazel examples
```

The development container does not select a runtime automatically. After the
first `bazel build //:core`, activate it in the current shell:

```bash
source bazel-bin/core/bin/setup.bash
printf '%s\n' "$WHEELOS_RUNTIME_ROOT"
```

Open another container terminal with `bash docker/enter_container.sh`.
Interactive development shells source the runtime automatically when the
built `bin/setup.bash` already exists.

## Other environments

Do not assume an arbitrary host installation is equivalent to the development
container. For platform, CPU/GPU, Python, and packaging boundaries, see the
[compatibility matrix](../reference/compatibility.md).

## Next

- [Run the quick start](quickstart.md)
- [Choose another integration path](installation.md)
- [Read the container image guide](https://github.com/wheelos/core/blob/main/docker/README.md)
