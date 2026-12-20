# AD/Robotics Middleware Gap Analysis & Architecture Design

Status: Partially implemented — Phases 1, 2, and 5 landed (see section 6);
Phases 3, 4, and 6 remain design proposals. Default `diff_proc: ICEORYX` now
routes `PodMessage` over `ICEORYX` and non-Pod messages (including Protobuf)
over `SHM` (`hybrid_transmitter.h` / `hybrid_receiver.h`), while `diff_host`
stays `RTPS`.

## 1. Positioning and Principles

`wheelos_core` is a **high-performance, deterministic, relocatable middleware for autonomous driving and robotics**, not a clone of ROS 2.

Every new capability must pass three gates:

1. **Domain value**: solves a real AD/robotics bottleneck in determinism, latency, CPU2CPU/GPU2GPU zero-copy, reliability, or safety degradation.
2. **TDD + measurable acceptance**: can be gated by Red -> Green -> Refactor tests and quantitative metrics (tail latency, zero-copy stage ownership, drops, recovery time, memory).
3. **Minimal core**: keep hot paths simple; push application-level orchestration out of `cyber/`.

### Decisions (Benchmark vs ROS 2)

| # | Capability | Decision | Scope |
| --- | --- | --- | --- |
| 1 | QoS guarantees & mismatch observability | **Design first (this doc)** | Clarify DDS vs middleware ownership across all transports; add `deadline`/`liveliness`/`lifespan` + incompatible-QoS observability. |
| 2 | Multi-sensor time synchronization | **Design first (this doc)** | Add window-based nearest-neighbor alignment alongside `AllLatest`, with skew tolerance, timeout trigger, and drop metrics. |
| 3 | Zero-copy redesign & error observability | **Design first (this doc)** | Re-architect CPU2CPU (`PodMessage`/Iceoryx) and GPU2GPU (`NvSci`/CUDA) error reporting, metadata preservation, backpressure, and production lifecycle. |
| 4 | Parameter change notification & validation | **Accept** | Lightweight `OnChange` callback + atomic validation rejection in `ParameterServer`. |
| 5 | Minimal component health state machine | **Accept (minimal)** | Report `Init`/`Active`/`Degraded`/`Error` and transition timestamps via `metrics`; do not clone full ROS 2 RPC lifecycle services. |
| 6 | Heterogeneous CPU<->GPU buffer negotiation | **Defer** | Guarantee **CPU2CPU** and **GPU2GPU** zero-copy only for now. |
| 7 | ROS 2 `Action` framework | **Reject** | Keep RPC (`Client::AsyncSendRequest`) + status channel; verify timeout/restart/cancel hygiene. |
| 8 | ROS 2 `rmw_*` multi-middleware abstraction | **Reject** | Preserves tight integration across Iceoryx, NvSci, `croutine`, and `metrics`. |
| 9 | ROS 2 `tf2` / full `namespace` + `remap` | **Reject in Core** | Keep explicit deterministic channel names; `tf2` belongs in upper-layer libraries. |
| 10 | ROS 2 `MultiThreadedExecutor` / `CallbackGroup` | **Reject** | Keep `croutine` + `scheduler_choreography` CPU pinning; harden starvation metrics. |

---

## 2. Deep Dive 1: QoS Ownership Audit & Target Architecture

### 2.1 Current Reality (Verified in Source)

Cyber's QoS is currently a **fragmented hybrid guarantee** rather than pure DDS or a unified middleware contract:

| Path | `history` / `depth` | `reliability` | `durability` (`TRANSIENT_LOCAL`) | `mps` | Incompatible QoS callback |
| --- | --- | --- | --- | --- | --- |
| **RTPS** (`cyber/transport/rtps/attributes_filler.cc:32-177`) | DDS (`historyQos`), `max_samples=10000` hard-coded | DDS (`m_reliability`) | DDS (`m_durability`) | **Not rate limiting**: only computes RTPS `heartbeatPeriod` (`attributes_filler.cc:88-105`) | **None** (`sub_listener.cc:77-81` is empty; no `on_offered_incompatible_qos`) |
| **Hybrid** (`cyber/transport/transmitter/hybrid_transmitter.h:290-360`) | Middleware `History<M>` cache | None | **Middleware replay**: spawns a temporary `RtpsTransmitter` and sends cached items with `USleep(1000)` per message | None | None |
| **SHM** (`shm_transmitter.h` / `shm_dispatcher.h`) | None (fixed segment blocks) | None (best effort) | None (relies on `Hybrid`) | None | None |
| **Iceoryx** (`iceoryx_transmitter.h:51-77`, `iceoryx_receiver.h:51-76`) | Mapped to `historyCapacity` / `queueCapacity` | None | Mapped to `historyCapacity` / `historyRequest` | None | None |
| **INTRA** (`intra_transmitter.h`) | None (direct dispatch to `ChannelBuffer`) | In-process call | None (relies on `Hybrid`) | None | None |
| **Reader queue** (`cyber/data/channel_buffer.h:55-82`) | Middleware `CacheBuffer` sized by `pending_queue_size`, **decoupled from `qos_profile.depth`** | — | — | — | — |

### 2.2 Concrete Bugs / Gaps Found

1. **Iceoryx `slow_consumer_policy` is a no-op**: in both `iceoryx_transmitter.h:65-75` and `iceoryx_receiver.h:64-74`, `DROP`, `OVERWRITE`, and `default` all map to `DISCARD_OLDEST_DATA`.
2. **Silent QoS mismatch**: `SubListener::onSubscriptionMatched` ignores matching info, and neither `on_requested_incompatible_qos` nor `on_offered_incompatible_qos` is wired.
3. **Misleading `mps` field**: callers may assume rate limiting, while it only tunes RTPS heartbeat period (clamped to `[64, 1024]`).
4. **Dual depth semantics**: `qos_profile.depth` and `ReaderConfig::pending_queue_size` are independently configured with no consistency rule or warning.
5. **Missing AD-critical policies**: `cyber/proto/qos_profile.proto` lacks `deadline`, `liveliness`, and `lifespan`.

### 2.3 Target Architecture (Clean Layering)

Keep **one canonical QoS contract** in `cyber/proto/qos_profile.proto` and split responsibility cleanly by layer instead of pretending every backend enforces DDS semantics:

- **Layer A — Discovery-time compatibility check (middleware-owned, backend-agnostic)**:
  - Before `HybridTransmitter::Enable(opposite_attr)` / `HybridReceiver::Enable(opposite_attr)` activates any backend (`INTRA`, `SHM`, `ICEORYX`, `RTPS`), run a single pure helper `CheckQosCompatibility(offered, requested) -> QosCompatibilityResult`.
  - Report incompatibilities via structured `AERROR` + `metrics` counter + optional user callback (`OnQosEvent`), regardless of whether the data plane uses RTPS, SHM, or Iceoryx.
  - Also bind Fast DDS `on_offered_incompatible_qos` / `on_requested_incompatible_qos` so external RTPS peers are caught identically.
- **Layer B — Transport-enforced semantics (honest capability matrix)**:
  - `RTPS`: owns wire `reliability`, `durability`, `history`. Remove temporary-transmitter `Hybrid` replay for RTPS-only pairs where DDS already replays; keep middleware `History<M>` strictly for non-RTPS late-joiners (and document it explicitly).
  - `ICEORYX`: explicitly honor `slow_consumer_policy` or remove dead enum variants; reject unsupported policies loudly during `Init()` rather than silently coercing.
  - `SHM`/`INTRA`: document as best-effort local delivery whose buffering is governed by `ChannelBuffer`.
- **Layer C — Middleware-owned temporal guards (`deadline`, `liveliness`, `lifespan`)**:
  - Implement `deadline` and `liveliness` timers in the shared endpoint layer (`Writer`/`Reader` backed by existing `TimingWheel` / `metrics`), so sensor-dropout detection works identically across **INTRA, SHM, Iceoryx, and RTPS**.
  - Enforce `lifespan` at enqueue/fetch time in `ChannelBuffer` (dropping expired samples with a new `DropReason::LifespanExpired` counter) using monotonic/message timestamps.
- **Clarify `mps`**: rename/document its RTPS heartbeat role; do not add implicit publish throttling in the hot path.

---

## 3. Deep Dive 2: Multi-Sensor Time Synchronization

### 3.1 Current Limitation

`cyber/data/fusion/all_latest.h` only attaches a callback to `buffer_m0_`. Whenever an `M0` sample arrives, it grabs `buffer_m1_.Latest()`, `buffer_m2_.Latest()`, etc., and immediately emits a tuple:

- **Trigger-only on `M0`**: never waits for a slightly delayed companion message (`M1` arriving 2 ms after `M0`).
- **Latest, not nearest**: if `M0` at `t=100 ms` arrives while `M1` already has `t=95 ms` and `t=110 ms` is in flight, it pairs `100` with `95` even if `102` arrives 1 ms later, and emits pairs even when skew is 500 ms.
- **No skew or drop observability**: stale or mismatched frames pass silently into perception/fusion.

### 3.2 Target Design: Pluggable `DataFusion` Policy

Preserve `DataVisitor` + `DataFusion<M0, M1, M2, M3>` (`cyber/data/fusion/data_fusion.h`) and keep `AllLatest` as the zero-wait default. Add a second policy: **`TimeWindowSync` (nearest-in-window)**.

#### Inputs & Configuration (per `Component` / `DataVisitor`)
- `sync_policy`: `ALL_LATEST` (default, backward compatible) | `TIME_WINDOW_SYNC`.
- `timestamp_extractor`: pluggable function `(const M&) -> uint64_t ns` (defaulting to message header timestamp when present, otherwise receive monotonic time with a one-time warning).
- `anchor_channel`: default channel 0 (trigger basis), or configurable earliest/reference stream.
- `max_skew_ns`: maximum allowed `|t_i - t_anchor|`.
- `wait_window_ns`: bounded time to wait for late arrivals after `t_anchor` before finalizing and emitting (or dropping) the anchor frame.
- `on_incomplete`: `DROP` (strict AD perception) | `EMIT_BEST_AVAILABLE` (tolerant fallback, still gated by `max_skew_ns`).

#### Algorithm (Simple, Bounded, Zero Extra Copy)
1. **Per-channel bounded ring buffers** (`CacheBuffer` keyed by timestamp order) hold `std::shared_ptr<M_i>` — no payload copying.
2. **Anchor queue**: each incoming `M0` registers a pending slot `(m0, t_anchor, deadline = now + wait_window_ns)`.
3. **Readiness check** (triggered on arrival of **any** channel `M0..M3`, not just `M0`):
   - For each channel `i`, find the sample with minimum `|t_i - t_anchor|`.
   - **Early emit**: if every channel already has a sample with `t_i >= t_anchor` (or within an exact-match epsilon `<= early_emit_skew_ns`), the nearest candidate cannot improve further — finalize and emit **immediately** without waiting the full `wait_window_ns`.
   - **Wait**: otherwise keep the pending slot open until either the above holds or `now >= deadline`.
4. **Timeout finalization** (driven by `TimingWheel` or lazy sweep on next `Fetch`/wake, avoiding an extra background thread per reader):
   - Re-evaluate nearest candidate within `max_skew_ns` across each buffer.
   - If all channels satisfy `|t_i - t_anchor| <= max_skew_ns`, emit `(m0, m1, ...)` immediately.
   - Otherwise drop the anchor (or follow `on_incomplete`) and increment explicit metrics.
5. **Memory bound**: pending anchor slots are capped (e.g., `buffer_0` capacity); overflow evicts the oldest pending anchor with `DropReason::SyncWindowOverflow`.

#### Observability
Add counters/histograms to `metrics::Endpoint` (only allocated when `TimeWindowSync` is enabled):
- `sync_matched_count`, `sync_dropped_skew_count`, `sync_dropped_timeout_count`, `sync_early_emit_count`.
- `sync_skew_ns` distribution (max channel delta per emitted bundle).
- `sync_wait_ns` distribution (actual wait before emit).

---

## 4. Deep Dive 3: CPU2CPU & GPU2GPU Zero-Copy Redesign & Error Observability

Scope explicitly restricted to **CPU2CPU** (`INTRA` / `PodMessage`+`Iceoryx`) and **GPU2GPU** (`NvSci` / `CUDA IPC`). Heterogeneous CPU<->GPU negotiation is deferred.

### 4.1 Current Problems (Verified in Source)

#### CPU2CPU (`PodMessage` + `Iceoryx`)
1. **Opaque boolean errors**: `IceoryxTransmitter::Transmit`, `Loan`, and `Publish` (`iceoryx_transmitter.h:132-193`) return `bool` with **no error reason, no log, and no metric** on payload-too-large, pool exhaustion, disabled state, encoding error, or `RouDi` disconnect.
2. **Dropped `MessageInfo`**:
   - `iceoryx_transmitter.h:133`: `(void)msg_info;`
   - `iceoryx_receiver.h:168`: `this->OnNewMessage(msg, MessageInfo());`
   - Downstream loses `sender_id`, `seq_num`, and message identity needed for loss detection, latency tracing, and time sync.
3. **Rigid 8 MiB chunk**: `iceoryx_chunk.h:34-36` hard-codes `kIceoryxChunkPayloadCapacity = 8 MiB - 256` as a fixed `std::array` inside `IceoryxByteChunk`. Small messages waste megabytes per slot; messages > 8 MiB silently return `false`.
4. **Extra copy on non-loan `Transmit`**: `EncodeMessageToIceoryxChunk` (`iceoryx_chunk.h:45-61`) serializes into a temporary `std::string` then `memcpy`s into shared memory.
5. **All-or-nothing `HybridTransmitter::Loan`**: `HasActiveReceiversOnly(ICEORYX)` (`hybrid_transmitter.h:265-282`) causes `Loan()` to silently fail whenever an `INTRA` or `RTPS` reader shares the channel (e.g., `cyber_monitor` or `cyber_recorder` joining).
6. **Production `RouDi` lifecycle**: no reconnect/re-register path after external `RouDi` restart (also noted in `.agents/knowledge/roadmaps/middleware-evolution.md`).
7. **Dead `slow_consumer_policy` switch**: all cases hard-code `DISCARD_OLDEST_DATA`.

#### GPU2GPU (`NvSci` / `CUDA IPC`)
1. **Separate observability island**: `GpuChannelSession` / `GpuWriter` track slots, leases, and quarantine, but do not export structured failure counters/reasons (`no_consumer`, `pool_exhausted`, `fence_timeout`, `quarantined`, `consumer_lost`, `ipc_send_failed`) into `cyber::metrics`.
2. **Inconsistent contract**: CPU2CPU `Writer::Loan` returns `bool`; GPU2GPU `GpuWriter` uses its own `GpuLoan<MetaT>` + `GpuBackpressurePolicy`.

### 4.2 Target Architecture (Simple, Explicit, Zero Silent Failure)

#### A. Unified Error Model (Both CPU2CPU and GPU2GPU)
Introduce a lightweight, allocation-free enum + status struct in `cyber/transport/common/` (no exceptions, no strings on hot path):

```cpp
enum class TransportError : uint8_t {
  kOk = 0,
  kNotEnabled,
  kUnsupported,          // e.g. Loan with mixed transport receivers
  kPayloadTooLarge,      // size > chunk/slot capacity
  kPoolExhausted,        // no free loan chunk/slot
  kTimeout,              // backpressure / consumer wait timeout
  kNoConsumer,           // require_consumer violated
  kSerializationFailed,
  kBackendDisconnected,  // e.g. RouDi / IPC peer lost
  kFenceTimeout,         // GPU2GPU fence wait / quarantine
  kInvalidArgument,
};
```

- Keep existing `bool` overloads as thin wrappers delegating to `*WithStatus(...)` (or internal error recording) so hot-path callers stay concise while every failure increments `metrics::Endpoint` by `TransportError` bucket and rate-limits error logs.
- Add `error_counts[kTransportErrorCount]` and `zero_copy_stage` counters (`loan_ok`, `loan_fallback_copy`, `borrow_ok`, `drop_consumer_slow`) to `metrics::EndpointSnapshot` (allocated lazily when metrics mode != `Off`).

#### B. CPU2CPU Zero-Copy Fixes (`Iceoryx` + `PodMessage`)
1. **Embed `MessageInfo` header in `IceoryxByteChunk`**: store compact fixed-size header (`sender_id`, `spare_id`, `seq_num`, `timestamp_ns`, `payload_size`, `schema_version`) in the existing 256-byte headroom so `Transmit`/`Loan`/`Receive` preserve full metadata at zero extra copy cost.
2. **Eliminate temporary `std::string` copy on direct `Transmit`**: serialize protobuf directly into `chunk->payload.data()` with `SerializeToArray` when `message::ByteSize(msg) <= capacity`.
3. **Explicit `Loan` policy for mixed receivers**:
   - Do **not** silently fail `HybridTransmitter::Loan()` when a second transport attaches.
   - Define explicit behavior:
     - `STRICT_ZERO_COPY` (default for Pod same-host): return `kUnsupported` with reason logged/counted if a non-zero-copy receiver joins.
     - `ALLOW_COPY_FALLBACK`: keep `ICEORYX` zero-copy for local Pod readers and copy out to `RTPS`/`INTRA` readers on `Publish()`, incrementing `loan_fallback_copy`.
4. **Chunk size tiering / runtime validation** (later stage): validate `kIceoryxChunkPayloadCapacity` at `Init()` and allow channel-profiled chunk pools (e.g., 64 KiB / 1 MiB / 8 MiB) without changing the user API.
5. **External `RouDi` recovery**: isolate `IceoryxTransmitter`/`IceoryxReceiver` endpoint creation behind a replaceable session handle with bounded reconnect + re-register state machine (`Connected` -> `Disconnected` -> `Reconnecting`).

#### C. GPU2GPU Zero-Copy Hardening (`NvSci` / `CUDA IPC`)
1. Attach a `metrics::Endpoint` (optional) to `GpuChannelSession` and `GpuWriter`/`GpuReader`:
   - Export `slot_free`, `slot_inflight`, `slot_quarantined`, `fence_timeout_count`, `consumer_lost_count`, `no_consumer_drop_count`, `publish_rollback_count`.
2. Reuse the exact same `TransportError` enum in `GpuWriter` status reporting so `cyber_monitor` and JSON snapshots present **one unified error taxonomy** across CPU2CPU and GPU2GPU.
3. Keep CPU2CPU and GPU2GPU pipelines strictly independent — no premature heterogeneous buffer abstraction.

---

## 5. Brief Notes on Accepted P1 Items (#4 & #5)

- **#4 Parameter change notification & validation**: add `SetValidator(fn)` (reject invalid values atomically before mutating `param_map_`) and `AddChangeCallback(fn)` (invoked outside `param_map_mutex_` to prevent deadlock). Zero overhead when unregistered.
- **#5 Minimal component health**: add `enum class ComponentHealth { kInitializing, kActive, kDegraded, kError }` + `SetHealth(state, code)` on `ComponentBase`, exported through existing `metrics::Endpoint` snapshot. No new RPC lifecycle service layer.

---

## 6. TDD Execution Order (Value / Effort Ratio)

Always follow **Red (failing test) -> Green (minimal change) -> Refactor (perf guardrail)**, adding each test to the proper suite in `tests/BUILD`.

| Stage | Size | Value | Task | First Red Test(s) | Perf / Safety Guardrail |
| --- | --- | --- | --- | --- | --- |
| **Phase 1: Quick Wins** *(done)* | S | High | Fix Iceoryx `MessageInfo` loss + eliminate `std::string` copy in `EncodeMessageToIceoryxChunk` + remove dead `slow_consumer_policy` coercion | `pod_zero_copy_stress_test`: verify received `MessageInfo` (`sender_id`, `seq_num`) matches sender; unit test for unsupported slow-consumer policy | `core_transport_matrix_test` |
| **Phase 2: Observability Core** *(done)* | S–M | High | Add `TransportError` enum + error/stage counters in `metrics::Endpoint`; wire `IceoryxTransmitter` / `HybridTransmitter::Loan` / `GpuChannelSession` | Unit/integration tests asserting exact `TransportError` & metric count for oversize payload, mixed-receiver `Loan`, `require_consumer` drop, and pool exhaustion | `runtime_metrics_hot_path_benchmark_test` (no regression when `Mode::Off`) |
| **Phase 3: QoS Honesty & Guards** *(pending)* | M | High | `CheckQosCompatibility` + Fast DDS incompatible-QoS listener + middleware `deadline`/`liveliness`/`lifespan` | Integration tests: mismatched `RELIABLE`/`BEST_EFFORT` fires callback + metric; stopped writer triggers `deadline`; expired `lifespan` sample dropped | `rtps_transceiver_test`, `hybrid_transceiver_test` |
| **Phase 4: Time Sync** *(pending)* | M | High | Implement `TimeWindowSync` (`DataFusion` policy) with `max_skew_ns`, `wait_window_ns`, early emit, and drop metrics | `cyber/data/fusion/`: deterministic out-of-order / jitter / dropout traces asserting nearest match, early emit, skew rejection, and zero extra copy | `data_visitor_test`, `runtime_metrics_pubsub_benchmark_test` |
| **Phase 5: Accepted P1s** *(done)* | S–M | Medium | `ParameterServer` validator + `OnChange` callback; `ComponentBase` minimal health state | `parameter_server_test` (atomic reject + deadlock-free callback); `component_test` (health transition visible in `metrics` snapshot) | `tests:unit` |
| **Phase 6: Production Resilience** *(pending)* | L | High | External `RouDi` restart/re-register, short-lived `PodMessage` capture in `cyber_recorder record -a`, chunk-size tiering, slow-consumer matrix | Integration tests killing/restarting external `RouDi`; `record -a` capturing short-lived Pod writers with zero loss; Valgrind leak matrix | `examples_regression_tests`, Valgrind matrix |

---

## 7. Sources Verified

- `cyber/proto/qos_profile.proto`
- `cyber/transport/rtps/attributes_filler.cc`
- `cyber/transport/rtps/sub_listener.cc`
- `cyber/transport/transmitter/hybrid_transmitter.h`
- `cyber/transport/transmitter/intra_transmitter.h`
- `cyber/transport/transmitter/shm_transmitter.h`
- `cyber/transport/dispatcher/shm_dispatcher.h`
- `cyber/transport/transmitter/iceoryx_transmitter.h`
- `cyber/transport/receiver/iceoryx_receiver.h`
- `cyber/transport/iceoryx_chunk.h`
- `cyber/transport/iceoryx_runtime.h`
- `cyber/gpu/gpu_writer.h`
- `cyber/transport/nvsci/gpu_channel_session.h`
- `cyber/data/channel_buffer.h`
- `cyber/data/data_visitor.h`
- `cyber/data/fusion/all_latest.h`
- `cyber/parameter/parameter_server.h`
- `cyber/component/component_base.h`
- `cyber/metrics/metrics.h`
- `tests/BUILD`
