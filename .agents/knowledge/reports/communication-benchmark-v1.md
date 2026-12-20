# WheelOS Core Communication Benchmark v1.0

Status: v1.0 baseline verified on single host (`-c opt -O3`, RTX 4060 / CUDA 12.8.1);
two-physical-host RTPS and 8-hour soak remain open release gates.

## 1. Supported Scope

| Dimension | Supported (v1.0) | Explicitly Out of Scope |
| --- | --- | --- |
| Data paths | `CPU→CPU`, `GPU→GPU` (single-GPU CUDA IPC on one host) | `CPU↔GPU` heterogeneous negotiation, multi-GPU P2P, cross-host GPU |
| Scope | `INTRA` (same process), `DIFF_PROC` (same host), `DIFF_HOST` (CPU RTPS) | Cross-host GPU |
| Topologies | `1→1`, `1→N` (N=2,4,8), `N→1` (N=2,4,8, per-writer seq ordering) for CPU; **`1→1`, `1→N` only for GPU** | `N→N`, **`GPU N→1`** (single-writer-per-channel-per-host contract: `cyber/gpu/gpu_writer.h:247`, `cyber/transport/nvsci/gpu_channel_manager.cc:118`) |
| Default `diff_proc` routing | `PodMessage` → `ICEORYX`; non-Pod (Protobuf) → `SHM`; `diff_host` → `RTPS` | Silent fallback of non-Pod `ICEORYX` to `RTPS` (removed) |
| Payload sizes | Small: `64 B, 256 B, 1 KiB`; Medium: `64 KiB, 256 KiB`; Large: `1 MiB, 7 MiB, 16 MiB` (`ICEORYX` default cap: `8 MiB - 256`) | `ICEORYX` > `8 MiB - 256` without pool reconfiguration |

## 2. Measurement Semantics & Copy Accounting

| Path | App Write | Serialize / IPC / Receive | Actual Copies (Benchmark Path) |
| --- | --- | --- | --- |
| `INTRA` | `Write(const M&)`: 1 copy; `Write(shared_ptr<M>)`: 0 | Pointer dispatch | **0 or 1** |
| `SHM` (Protobuf) | Existing object | Serialize into SHM + parse into new object | **2 + codec** |
| `ICEORYX` (`PodMessage`) | `BuildPodChunk` into loaned buffer | `Publish` + `Borrow` (`copy_count=0`) | **1 app write + 0 IPC/rx copy** |
| `RTPS` (`DIFF_HOST`) | Existing object | Serialize + UDP tx/rx + parse | **≥2 + kernel/network copy** |
| `GPU` (single-GPU) | `cudaMemsetAsync` to VRAM | Slot/event handle exchange only | **0 CPU copies** (GPU `P50 9.74 µs` = in-process 4 KiB+1 B readback; `1098 Gb/s` = in-process 1 MiB write + D2D read ≈ RTX 4060 VRAM BW) |

## 3. Environment & Verified Baseline (`-c opt -O3`, `--config=ci`)

- Host: Linux x86_64 (`6.8.0-138-generic`), 20 logical CPUs, 31 GiB RAM, `/dev/shm` 16 GiB, `net.core.{rmem,wmem}_max=212992` (208 KiB).
- GPU: NVIDIA GeForce RTX 4060 (8188 MiB), driver `570.211.01`, CUDA `12.8.1`, Bazel `8.8.1`.

### 3.1 CPU `DIFF_PROC` (`ICEORYX` Pod vs `SHM` Protobuf)

| Scenario | Topo | Payload / Rate | Result | sent / recv | loss / dup / reo | borrowed / copy | p50 / p95 / p99 / p999 (ms) | CPU% | RSS (MiB) |
| --- | --- | --- | --- | --- | --- | --- | --- | ---: | ---: |
| `iox_64B_1to1` | `1→1` | 64 B / 1 kHz | PASS | 2000 / 2000 | 0 / 0 / 0 | 2000 / 0 | 0.014 / 0.019 / 0.034 / 0.201 | 3.0 | 14.8 |
| `iox_256B_1to1` | `1→1` | 256 B / 1 kHz | PASS | 2000 / 2000 | 0 / 0 / 0 | 2000 / 0 | 0.014 / 0.019 / 0.033 / 0.143 | 3.1 | 15.0 |
| `iox_1K_1to1` | `1→1` | 1 KiB / 1 kHz | PASS | 3000 / 3000 | 0 / 0 / 0 | 3000 / 0 | 0.014 / 0.025 / 0.046 / — | 3.2 | 29.7 |
| `iox_256K_1to1` | `1→1` | 256 KiB / 100 Hz | PASS | 200 / 200 | 0 / 0 / 0 | 200 / 0 | 0.050 / 0.079 / 0.107 / 0.686 | 1.8 | 15.2 |
| `iox_1K_1to2` | `1→2` | 1 KiB / 500 Hz | PASS | 1000 / 2000 | 0 / 0 / 0 | 2000 / 0 | 0.018 / 0.034 / 0.045 / 0.072 | 3.1 | 14.9 |
| `iox_1K_1to4` | `1→4` | 1 KiB / 500 Hz | 1 cooldown* | 1000 / 3999 | 1* / 0 / 0 | 4000 / 0 | 0.048 / 0.119 / 0.168 / 0.229 | 6.5 | 15.1 |
| `iox_1K_1to8` | `1→8` | 1 KiB / 500 Hz | 1 cooldown* | 1000 / 7999 | 1* / 0 / 0 | 8000 / 0 | 0.090 / 0.158 / 0.212 / 0.553 | 10.2 | 15.1 |
| `iox_1K_2to1` | `2→1` | 1 KiB / 500 Hz | PASS | 2000 / 2000 | 0 / 0 / 0 | 2000 / 0 | 0.020 / 0.048 / 0.085 / 0.931 | 4.6 | 15.0 |
| `iox_1K_4to1` | `4→1` | 1 KiB / 250 Hz | PASS | 2000 / 2000 | 0 / 0 / 0 | 2000 / 0 | 0.024 / 0.061 / 0.088 / 0.702 | 4.9 | 15.7 |
| `iox_1K_8to1` | `8→1` | 1 KiB / 125 Hz | PASS | 2000 / 2000 | 0 / 0 / 0 | 2000 / 0 | 0.031 / 0.120 / 0.242 / 0.924 | 7.1 | 16.4 |
| `iox_flood_1M` | `1→1` | 1 MiB / unthrottled | PASS | 73807 / 73807 | 0 / 0 / 0 | 73807 / 0 | 24,602 msg/s (24.6 GiB/s) | 99.6 | 54.5 |
| `iox_flood_7M` | `1→1` | 7 MiB / unthrottled | PASS | 14105 / 14104 | 0 / 0 / 0 | 14105 / 0 | 4,701 msg/s (32.9 GiB/s) | 99.8 | 116.9 |
| `iox_fanout_7M_1to8` | `1→8` | 7 MiB / 150 Hz | PASS | 1200 msg/s agg | 0 / 0 / 0 | — / 0 | 0.563 / — / 1.409 / 3.390 | 11.5 | 147.8 |
| `iox_16M_1to1` | `1→1` | 16 MiB / 10 Hz | UNSUPPORTED | — | — | — | `8 MiB - 256` chunk cap | — | — |
| `shm_64B_1to1` | `1→1` | 64 B / 1 kHz | PASS | 2000 / 2000 | 0 / 0 / 0 | — | 0.043 / 0.078 / 0.131 / 1.036 | 6.8 | 13.2 |
| `shm_256B_1to1` | `1→1` | 256 B / 1 kHz | PASS | 2000 / 2000 | 0 / 0 / 0 | — | 0.034 / 0.075 / 0.274 / 1.039 | 5.4 | 13.2 |
| `shm_256K_1to1` | `1→1` | 256 KiB / 100 Hz | PASS | 200 / 200 | 0 / 0 / 0 | — | 0.165 / 0.831 / 1.127 / 1.294 | 3.8 | 35.7 |
| `shm_16M_1to1` | `1→1` | 16 MiB / 10 Hz | PASS | 20 / 20 | 0 / 0 / 0 | — | 5.742 / 25.371 / 25.545 / 25.584 | 11.2 | 426.7 |
| `shm_1K_4to1` | `4→1` | 1 KiB / 250 Hz | FAIL (0.20%) | 2000 / 1996 | 4 / 0 / 0 | — | 0.065 / 0.214 / 0.319 / 1.124 | 7.4 | 14.3 |
| `shm_1K_8to1` | `8→1` | 1 KiB / 125 Hz | FAIL (0.15%) | 2000 / 1997 | 3 / 0 / 0 | — | 0.105 / 0.500 / 0.945 / 2.404 | 9.6 | 14.4 |

### 3.2 CPU `DIFF_HOST` (Isolated Multi-Container Bridge RTPS)

| Scenario | Containers / Topo | Payload / Rate | Result | loss / dup / reo | p50 / p95 / p99 / p999 (ms) | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| `mcast_pb_1k_100hz` | 2 (`1→1`) | 1 KiB / 100 Hz | PASS | 0 / 0 / 0 | 0.05 / — / 0.10 / — | `CYBER_RTPS_MULTICAST=1`, `udp_snmp={0,0,0}` |
| `rtps_64B_1to1` | 2 (`1→1`) | 64 B / 500 Hz | PASS | 0 / 0 / 0 | 0.04 / 0.09 / 0.20 / 0.96 | `CYBER_RTPS_PEERS` |
| `rtps_256B_1to1` | 2 (`1→1`) | 256 B / 500 Hz | PASS | 0 / 0 / 0 | 0.05 / 0.14 / 0.65 / 1.18 | `CYBER_RTPS_PEERS` |
| `rtps_256K_1to1` | 2 (`1→1`) | 256 KiB / 30 Hz | PASS | 0 / 0 / 0 | 2.15 / 11.97 / 12.76 / 12.77 | `CYBER_RTPS_PEERS` |
| `pod_64k_30hz` | 2 (`1→1`) | 64 KiB / 30 Hz | PASS | 0 / 0 / 0 | 0.23 / — / 0.46 / — | `PodMessage` serialized RTPS |
| `pb_1m_30hz_async` | 2 (`1→1`) | 1 MiB / 30 Hz | PASS | 0 / 0 / 0 | 1.70 / — / 22.92 / — | `ASYNCHRONOUS_PUBLISH_MODE` + 1 MiB buf; `RcvbufErrors=93` recovered by NACK |
| `rtps_1K_1to4` | 5 (`1→4`) | 1 KiB / 100 Hz | PASS | 0 / 0 / 0 | 0.25 / 0.56 / 0.77 / 2.92 | — |
| `rtps_1K_1to8` | 9 (`1→8`) | 1 KiB / 100 Hz | PASS | 0 / 0 / 0 | 0.61 / 0.87 / 1.63 / 3.41 | — |
| `rtps_1K_4to1` | 5 (`4→1`) | 1 KiB / 100 Hz | PASS | 0 / 0 / 0 | 0.15 / 0.31 / 1.11 / 6.80 | — |
| `rtps_1K_8to1` | 9 (`8→1`) | 1 KiB / 50 Hz | PASS | 0 / 0 / 0 | 0.30 / 0.59 / 1.31 / 21.92 | — |
| `disconnect_1s` | 2 (`1→1`) | 1 KiB / 50 Hz | PASS | 58 (link down) / 0 / 0 | 0.063 / 0.106 / 0.117 / 0.469 | `docker network disconnect` 1.0s → auto-recovered |
| `rtt_1k` | 2 (UDP echo) | 1 KiB / 50 samples | PASS | 0 | RTT p50 0.009 / p99 0.193 ms | Clock-independent one-way est. 4 µs / 97 µs |

### 3.3 Metrics, GPU, Leak & Stability

- **Runtime Metrics (`-c opt`)**: hot-path `off/basic/detailed = 5.22 / 179.89 / 174.89 ns/op`; Node pub/sub 5 kHz / 256 B CPU `27.7 ms` (RSS `14.1 MiB`).
- **GPU (RTX 4060, `--config=cuda`, `CYBER_GPU_IPC_E2E=1`)**: `gpu_writer_reader_test` (8/8), `gpu_writer_reader_ipc_test` (1/1), `cuda_ipc_process_test` (3/3), `gpu_zero_copy_integration_test` (2/2, merged from `nvsci_integration_test`), `gpu_zero_copy_perf_test` (9/9, in-process `p50 9.74 µs`, D2D `1098 Gb/s`).
- **Functional & Lifecycle (`--config=ci`)**: 48/48 pub/sub & Iceoryx lifecycle tests passed (2 hardware `nvsci` targets skipped on CPU image); `cyber_recorder` 9/9 passed.
- **Fault Recovery & Leaks**:
  - External RouDi `SIGKILL` → restart → fresh clients: `100/100` (`borrowed=100, copies=0`).
  - `ICEORYX` `1→2` Reader `SIGKILL`: surviving reader `113/113` (`borrowed=113, loss=0`).
  - Valgrind 3.18.1: `runtime_metrics_hot_path_benchmark` (`off`/`basic`/`detailed`) `0 bytes in 0 blocks`, `0 errors`; `cyber_lifecycle_test` `0 definite leaks`.
  - 30-minute stability (`1800s`, 200 Hz, 1 KiB, CPU 19): `360,000/360,000`, `0` loss/`dup`/`reord`, `p50=0.126 ms`, `p99=0.308 ms`, CPU `3.92%`, threads constant `19/19/6`, `rss_end=21.9 MiB`.

## 4. Key Optimization Applied

- **`cyber/transport/iceoryx_chunk.h`**: Replaced `payload{}` default zero-init with a 40-byte header-only default constructor (preserving `is_trivially_copyable`), eliminating 8 MiB `memset` on every `publisher_.loan()`. Result (`-c opt`): 1 KiB CPU `36.76%→3.97%` (9.3×), p99 `0.727→0.036 ms` (20.2×), 1 MiB flood `2.8k→24.6k msg/s` (8.7×), 7 MiB flood `5.7→32.9 GiB/s` (5.8×), 7 MiB 1→8 fanout CPU `27.19%→11.51%`.

## 5. Open Release Gates & Follow-ups

1. Fix/root-cause `SHM N→1` (4/8 writers) 0.15%–0.20% concurrent drop.
2. Execute two-physical-host RTPS matrix (with tuned `net.core.{rmem,wmem}_max` and `tc netem`).
3. Execute GPU cross-process `1→2` / `1→4` fanout and abnormal-exit reclamation test.
4. Execute 8-hour soak (`28800s`) and Phase 3 (QoS contract) / Phase 4 (`TimeWindowSync`).
