# WheelOS Core Jetson AGX Orin Performance Baseline

Status: Verified on Jetson AGX Orin (`--config=ci`, `-O3`, JetPack R36.4.3 /
CUDA 12.6). Captured in an isolated container (`--ipc=private --shm-size=1g
--cpus=3 --memory=6g`, private Docker network) on a shared host running other
Apollo workloads (load avg `2.4–3.0`); treat these numbers as a constrained
shared-host Orin reference baseline rather than an exclusive hardware ceiling.

## 1. Environment & Provenance

- **Device / Arch:** NVIDIA Jetson AGX Orin Developer Kit, `aarch64` (8 logical
  CPUs), Ubuntu 22.04.5 LTS
- **Kernel / JetPack:** `Linux 5.15.148-tegra #5 SMP PREEMPT aarch64`,
  JetPack `R36.4.3`
- **GPU / CUDA:** `Orin (nvgpu)` integrated GPU (`prop.integrated == 1`),
  driver `540.4.0`, CUDA `12.6`
- **Toolchain / Build:** Bazel `8.8.1`, `--config=ci` (`-c opt -O3`, C++17);
  GPU targets built with `--config=cuda` (automatically selects `ORIN_UMA`
  POSIX SHM + `cudaHostRegister` + host-synchronized fences). `--config=orin`
  requires proprietary DRIVE OS NvSci SDK (`nvscibuf.h` / `libnvscibuf.so`) and
  is not applicable on JetPack / L4T.
- **Container Limits:** `--ipc=private --shm-size=1g --ulimit memlock=-1:-1
  --security-opt seccomp=unconfined --cpus=3 --memory=6g`, mapped invoking
  non-root UID/GID via `docker/core_entrypoint.sh`.

## 2. Communication Matrix Baseline (`benchmark_monitor`)

Run command:

```bash
bazel-bin/tests/perf_test/benchmark_monitor \
  --output_json=baseline.json \
  --quick \
  --run_payload_sweep_comparison=true \
  --payload_sweep_sizes_mb=1,4,7 \
  --payload_sweep_frequency_hz=30 \
  --payload_sweep_duration_s=3
```

Overall result: **`85/85` cases PASSED (`fail=0`)**, including **`33/33`
release gates with `total_loss = 0`** and **`52/52` exploratory cases with
`total_loss = 0`**. `shm_zero_copy_probe` confirmed `borrowed_messages = 20`,
`zero_copy_copy_count = 0`, `loan_publish_successes = 20`,
`fallback_transmit_attempts = 0`.

### 2.1 Cross-Process Zero-Copy Comparison (`SHM` Protobuf vs `Iceoryx` POD)

| Payload & Rate | Transport / Message | p50 | p95 | p99 | Throughput | Loss / Copies |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| 1 KiB @ 1000 Hz | SHM Protobuf | `121.2 µs` | `239.4 µs` | `270.1 µs` | `1000 msg/s` | `0 / 0` |
| 1 KiB @ 1000 Hz | **Iceoryx POD** | **`59.6 µs`** | **`103.9 µs`** | **`181.3 µs`** | `1000 msg/s` | `0 / 0` |
| 1 MiB @ 30 Hz | SHM Protobuf | `0.717 ms` | `3.903 ms` | `4.020 ms` | `30.0 MiB/s` | `0 / 0` |
| 1 MiB @ 30 Hz | **Iceoryx POD** | **`0.277 ms`** | **`0.347 ms`** | **`0.364 ms`** | `30.0 MiB/s` | `0 / 0` (`11.0×` lower p99) |
| 4 MiB @ 30 Hz | SHM Protobuf | `2.361 ms` | `14.847 ms` | `15.165 ms` | `120.0 MiB/s` | `0 / 0` |
| 4 MiB @ 30 Hz | **Iceoryx POD** | **`0.844 ms`** | **`0.992 ms`** | **`1.216 ms`** | `120.0 MiB/s` | `0 / 0` (`12.5×` lower p99) |
| 7 MiB @ 30 Hz | SHM Protobuf | `4.130 ms` | `19.221 ms` | `21.303 ms` | `210.0 MiB/s` | `0 / 0` |
| 7 MiB @ 30 Hz | **Iceoryx POD** | **`1.421 ms`** | **`1.651 ms`** | **`1.785 ms`** | `210.0 MiB/s` | `0 / 0` (`11.9×` lower p99) |

### 2.2 Frequency, Bandwidth, CPU Interference & Scaling (`Protobuf`, `loss = 0`)

| Coverage / Transport | 1 KiB @ 4100 Hz p50 / p99 | 10 MiB @ 30 Hz (`300 MiB/s`) p99 | 90% CPU Interference @ 1 kHz p50 / p99 | `1→N` / `N→1` Scaling |
| --- | ---: | ---: | ---: | ---: |
| `intra_process` (`INTRA`) | `2.8 µs` / `6.0 µs` | `0.026 ms` | `0.9 µs` / `2.4 µs` | `4 / 4` PASS |
| `inter_process` (`SHM`) | `62.5 µs` / `248.7 µs` | `23.159 ms` | `58.2 µs` / `96.4 µs` | `4 / 4` PASS |
| `inter_host` (`RTPS`) | `104.5 µs` / `230.4 µs` | `52.474 ms` | `59.8 µs` / `90.5 µs` | `4 / 4` PASS |

## 3. Scheduler, Runtime Metrics, GPU Zero-Copy & Stability

| Subsystem | Target / Workload | Orin Measured Baseline |
| --- | --- | --- |
| **Coroutine & Scheduler Wakeup Jitter** | `//tests/perf_test:scheduler_wakeup_jitter_test` (`500` `DATA_WAIT` wakeups under `-O3`) | **p50 = `6.27 µs`**, **p95 = `13.44 µs`**, **p99 = `24.06 µs`**, max = `244.4 µs` (`0` missed wakeups) |
| **Runtime Metrics Hot-Path** | `runtime_metrics_hot_path_benchmark` (`200,000` iterations) | `off` = **`7.11 ns/iter`**, `basic` = **`430.95 ns/iter`**, `detailed` = **`433.92 ns/iter`** |
| **Runtime Metrics Node Pub/Sub** | `runtime_metrics_pubsub_benchmark` (`1 KiB @ 500 Hz`, `500` msgs, `0` loss) | CPU time: `off` `41.1 ms` / `basic` `53.4 ms` / `detailed` `58.4 ms` (`detailed` p99 = `106.6 µs`) |
| **GPU Zero-Copy (`ORIN_UMA`)** | `//tests/perf_test:gpu_zero_copy_perf_test` (`--config=cuda`, `9/9` PASS) | End-to-end **p50 = `32.10 µs`**, **p95 = `35.04 µs`**; `64 KiB` slot **`22,971 FPS`**, `1 MiB` slot **`18,430 FPS`**; `GpuWriter→GpuReader` **`11,476 FPS`** |
| **Record `io_uring` Stream Reader** | `//cyber/record:record_perf_reader --mode=uring_stream --max_chunks=1` (non-root, `seccomp=unconfined`) + `//cyber/record:record_file_integration_test` (`manual`) | `io_uring_pingpong_stream_parse` PASS (`100` msgs, `wall_ms = 0.057 ms`, `46.4 MiB/s`); `record_file_integration_test` PASS (`10.8s`) |
| **Memory Leak Matrix** | Valgrind 3.18.1 (`5` matrix targets + `//examples/cpp:record`, anchored suppressions) | **`6/6` PASS**: `definitely lost = 0`, `indirectly lost = 0`, `possibly lost = 0`, `0 errors` |
| **7200s Long-Run Reference** | `benchmark_monitor --enable_long_run=true --long_run_seconds=7200` (`SHM` Protobuf `1 KiB @ 200 Hz`) | `1,440,000` sent / `1,440,000` received, **`0` loss**, p50 = `184.4 µs`, p99 = `307.9 µs`, stable RSS & thread counts |

## 4. Verification Status & Open Release Prerequisites

- **Completed on Orin (all `167/167` Bazel test targets in repository):**
  - `//tests:unit` + `//tests:integration` + `//tests:performance_regression`: `165/165` PASS (`check_test_layers.py`: `167` targets, zero duplicates/orphans)
  - `//tests:hardware` (`--config=cuda`, `CYBER_GPU_IPC_E2E=1`): `9/9` PASS
  - All `3/3` `manual` targets (`//cyber/record:record_file_integration_test`, `//examples/tests:native_delivery_test`, `//examples/tests:runtime_delivery_test`) + non-root `io_uring` `record_perf_reader --mode=uring_stream`: PASS
  - `//examples/...` (all CPU & GPU examples + `//examples/pycyber:examples_smoke_test`): PASS
  - ARM64 `//:core_deb` (`wheelos-core_1.0.6_arm64.deb`, `Architecture: arm64`): real `dpkg -i` install + CLI smoke PASS
  - Valgrind leak matrix (`6/6`): PASS
  - Communication baseline (`85/85`): PASS
- **Remaining Formal Release Prerequisites (External / Infrastructure):**
  1. Regenerate and commit `MODULE.bazel.lock` via `bash scripts/release/check_bzlmod_lockfile.sh --update` on a networked host.
  2. Build/publish official ARM64 test/dev images (`docker/docker-bake.hcl` currently defines `test-arm64-cpu-u22` and `test-runtime-arm64-cpu-u22`, and lacks `dev-arm64-*` / `test-arm64-cuda-u22` targets) and rebuild `pycyber` `manylinux_2_35_aarch64` wheel/sdist post-fix inside the clean release pipeline.
  3. Execute full `python3 scripts/testing/qualify_release.py` (including installed-package E2E and a fresh 7200s stability run at the tagged release commit) on the clean official ARM64 image.
