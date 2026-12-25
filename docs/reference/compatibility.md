# Compatibility

This page defines the platform and language constraints that customers must
match. It describes the build and packaging configuration in this repository;
it does not promise support for untested combinations.

## Source build and runtime

| Component | Configuration |
| --- | --- |
| Supported development container | Ubuntu 22.04, x86_64 |
| Bazel | 8.8.1 |
| C++ runtime | GCC `libstdc++` ABI and system libraries supplied by the Ubuntu 22.04 image |
| Debian package target | `/opt/wheelos/core`; package metadata selects amd64 or arm64 |
| CPU development | `//:core` |
| Tools-only package | `//:core_deb` |

The published x86_64 development image is:

```text
registry.cn-hangzhou.aliyuncs.com/wheelos/core:dev-x86_64-22.04-cpu
```

The Debian target uses the build platform to select `amd64` or `arm64`.
ARM64 images described by the repository require native ARM64 validation and
are not currently published in the configured image registry. Do not infer
ARM64 support from the existence of the package selector alone.

Use the container documented in
[Build Core from source](../development/build-from-source.md) for a source build.
Host compilation outside the supported Ubuntu environment is not part of the
documented baseline.

## GPU

GPU development uses an NVIDIA environment built from Ubuntu 22.04 with CUDA
12.8.1 support. It requires a compatible host driver and Docker NVIDIA runtime;
the launcher does not silently fall back to CPU.

GPU examples have a separate runtime product. Follow the GPU guide linked from
the [examples](../examples/index.md) rather than adding GPU assumptions to
the standard `//:core` workflow.

## Python

The released `pycyber` wheel declares:

| Requirement | Constraint |
| --- | --- |
| Operating system | Linux POSIX |
| Python | CPython 3.10 (`>=3.10,<3.11`) |
| Protobuf runtime | `protobuf>=7.36.2,<8` |
| Import path | `from pycyber import cyber` |

The wheel includes a default Cyber configuration and native bindings. It does
not include repository-only test protobuf modules. Applications must generate
and package their own message classes as described in
[Python messages](../guides/python/messages.md).

Bazel source builds currently use Protobuf 36.2 through Bzlmod. Keep generated
code and the Python runtime on compatible protobuf releases.

## Runtime artifacts

| Artifact | Contents | Use |
| --- | --- | --- |
| `//:core` | Core tools and CPU example modules | Source development and guided examples |
| `//:core_deb` | Core tools and runtime libraries under `/opt/wheelos/core` | Deployment |
| `pycyber` wheel | Python bindings, native libraries, default configuration | Standalone Python applications |
| GPU runtime target | Core tools plus selected GPU examples | NVIDIA GPU validation |

`//:core_deb` does not contain example modules. Application repositories build
their own runtime product when examples or application components must be
deployed.

## Verify the active environment

Check the toolchain versions before source builds:

```bash
cat .bazelversion
bazel --version
python3 --version
```

The Bazel version must match `.bazelversion`. Check system health inside the
active runtime:

```bash
cyber_diag --topology
```

For Python, inspect the installed package and protobuf versions in the same
interpreter that runs the application:

```bash
python3.10 -c "import google.protobuf, pycyber; print(google.protobuf.__version__, pycyber.__file__)"
```

If these versions or the runtime root come from different environments,
resolve the environment before debugging application code.

## Related references

- [Public API contract](api.md)
- [Runtime composition](runtime-composition.md)
- [Docker environments](https://github.com/wheelos/core/blob/main/docker/README.md)
- [`pycyber` package metadata](https://github.com/wheelos/core/blob/main/packaging/pycyber/pyproject.toml)
