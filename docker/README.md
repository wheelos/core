# Core development and test containers

Core builds CPU and NVIDIA GPU images from Ubuntu 22.04 and the CUDA 12.8.1
cuDNN development base respectively; neither inherits the Apollo development
image. Development images contain the Core build toolchain without Git or
Valgrind. Test images add Git, Valgrind and the CI lint toolchain for test,
lint and release workflows. The separate runtime-only image remains the
isolated E2E image.

## Pull and enter

The x86_64 Ubuntu 22.04 images use the
`registry.cn-hangzhou.aliyuncs.com/wheelos/core` repository:

| Purpose | Tag |
| --- | --- |
| CPU development | `dev-x86_64-22.04-cpu` |
| NVIDIA GPU development | `dev-x86_64-22.04-gpu` |
| CPU testing (Git and Valgrind) | `test-x86_64-22.04-cpu` |
| NVIDIA GPU testing (Git and Valgrind) | `test-x86_64-22.04-gpu` |
| Isolated CPU E2E runtime | `test-runtime-x86_64-22.04-cpu` |

Pull the image for the intended mode before entering. For example, from the
Core checkout:

```bash
# CPU development
docker pull registry.cn-hangzhou.aliyuncs.com/wheelos/core:dev-x86_64-22.04-cpu
bash docker/enter_container.sh

# NVIDIA GPU development
docker pull registry.cn-hangzhou.aliyuncs.com/wheelos/core:dev-x86_64-22.04-gpu
CORE_USE_GPU=true bash docker/enter_container.sh

# CPU or NVIDIA GPU testing
docker pull registry.cn-hangzhou.aliyuncs.com/wheelos/core:test-x86_64-22.04-cpu
CORE_MODE=test bash docker/enter_container.sh
docker pull registry.cn-hangzhou.aliyuncs.com/wheelos/core:test-x86_64-22.04-gpu
CORE_MODE=test CORE_USE_GPU=true bash docker/enter_container.sh
```

For lint, enter the CPU test container and run:

```bash
CORE_MODE=test bash docker/enter_container.sh
bash scripts/lint/lint.sh --all
```

The test image provides Black 24.4.2, isort 5.13.2, Flake8 7.0.0,
clang-format-14, ShellCheck and Buildifier 7.1.2. CI builds the same Bake test
target and runs lint without root privileges inside the container.

`CORE_IMAGE_REPO` is not required for these tags. GPU mode requires an NVIDIA
GPU, a compatible driver and Docker's NVIDIA runtime; it never falls back to
CPU. The launcher prints the appropriate pull command when no container
exists, but does not pull or build automatically.

Containers persist across shell sessions. Pulling a newer image under the same
tag does **not** update an existing container. After stopping its workloads,
explicitly stop and remove that container, then enter again. To identify the
container for this checkout, mode and variant without affecting other projects:

```bash
project_hash="$(printf '%s' "$(pwd -P)" | sha256sum | cut -c1-12)"
# INSTANCE is cpu, gpu, test-cpu, or test-gpu.
INSTANCE=cpu
docker ps -a --filter "label=com.docker.compose.project=wheelos-core-$(id -u)-${project_hash}-${INSTANCE}"
# After checking the name and stopping its workloads:
docker stop <container-name>
docker rm <container-name>
```

Each checkout, UID, mode and CPU/GPU selection has its own container, HOME
and Bazel output root. Repository, disk and distdir caches remain shared
under `${XDG_CACHE_HOME:-$HOME/.cache}/wheelos-core`, configurable with
`CORE_CACHE_DIR`. Avoid concurrent builds in different containers of the same
checkout because Bazel's workspace symlinks are shared. The old shared `home`
and `output` directories are left intact and are not automatically migrated.
Commands run as the invoking UID/GID with private IPC; the container briefly
bootstraps that identity as root, then drops privileges.

In `dev` mode, interactive shells automatically source
`/workspace/bazel-bin/core/bin/setup.bash` when it exists (managed in the
persistent container `HOME/.bashrc`). After the very first build, source it
once in the current terminal or open a new container shell; subsequent rebuilds
do not need re-sourcing. Non-interactive commands (`bash -c ...`) and `test`
mode do not auto-source a runtime. For an installed product or a standalone
example runtime, source its `bin/setup.bash` explicitly.

Inside containers, `bazel` resolves to `scripts/testing/bazel` (prepended to
`PATH`), which binds `/cache/output`, `/cache/repository`, `/cache/disk`, and
`/cache/distdir` automatically. Release and validation scripts under
`scripts/release/` require `git`; run them in `CORE_MODE=test`. Containers use
private IPC, 1 GiB shared memory, unlimited memlock, and `seccomp=unconfined`
for `io_uring`.

For isolated E2E, pull the runtime image as well as the CPU test image:

```bash
docker pull registry.cn-hangzhou.aliyuncs.com/wheelos/core:test-runtime-x86_64-22.04-cpu
python3 scripts/testing/container_test.py e2e
```

E2E requires a previously built candidate and fixtures; see
[release and verification](../docs/guides/release-and-verification.md).
The runtime image is not an interactive development container. The test
runner uses local images and prints pull guidance if they are missing.

## Build images locally

From the Core checkout, build with the existing BuildKit cache:

```bash
bash docker/build_docker.sh cpu
bash docker/build_docker.sh gpu
bash docker/build_docker.sh test-cpu
bash docker/build_docker.sh test-gpu
bash docker/build_docker.sh test-runtime
```

For native ARM64 test CI, use `test-cpu-arm64` and `test-runtime-arm64`.
These targets produce `test-aarch64-22.04-cpu` and
`test-runtime-aarch64-22.04-cpu`; they require native ARM validation and are not
currently published in the Aliyun registry (build them locally on ARM64).

Set `CORE_IMAGE_REPO` for a different local image repository, or
`CORE_RELEASE_VERSION` for versioned platform-specific tags. Test and
test-runtime release tags include those role names. The wrapper builds
locally and never pushes.
`--dry` prints the Bake configuration and `--check` checks the Dockerfile
without exporting an image.

`CORE_IMAGE` overrides the complete image name when entering. Use the test
runner's `--build-images` to explicitly build the selected Bake targets, or
`--build-image`/`--runtime-image` to select specific existing tags or digests.
CI explicitly builds the same Bake targets from its checkout.
