# Multi-Sensor Time Synchronization Detailed Design (Phase 4)

Status: Detailed design (implementation deferred until Phases 1/2/5/6 stabilize).
Parent overview: [AD middleware ROS 2 gap analysis & design](ad-middleware-ros2-gap-design.md).

## 1. Problem Statement

Current multi-channel fusion (`cyber/data/fusion/all_latest.h`) has three AD-critical defects:

1. **No waiting window**: fires immediately on `M0` arrival even when `M1` (from the same exposure/scan) arrives 2–5 ms later.
2. **Latest, not nearest**: pairs `M0(t=100 ms)` with stale `M1(t=90 ms)` even though `M1(t=101 ms)` is already in flight.
3. **No skew bound or observability**: emits tuples with arbitrarily large timestamp skew and zero drop/skew metrics.

## 2. Design Goals

- Keep `AllLatest` as the zero-wait default (100% backward compatible).
- Support **waiting up to `wait_window_ns`** and selecting the **nearest timestamp** across channels within `max_skew_ns`.
- Support **early emit** as soon as the nearest candidate is provably finalized (no unnecessary latency penalty).
- **Zero extra payload copies** (stores `std::shared_ptr<M_i>` only).
- **No thread per component** (driven by any-channel arrival + existing `TimingWheel` or lazy sweep on wakeup).
- Full determinism for unit tests via injectable monotonic/virtual clock.

## 3. Public API & Config

### 3.1 Policy & Config (`cyber/data/fusion/time_window_sync.h`)

```cpp
enum class SyncPolicy : uint8_t {
  kAllLatest = 0,       // Existing behavior (default)
  kTimeWindowSync = 1,  // Wait window + nearest-in-skew
};

enum class IncompletePolicy : uint8_t {
  kDrop = 0,              // Strict AD fusion: drop anchor if any channel misses max_skew_ns
  kEmitBestAvailable = 1, // Emit anchor + null for missing channels (still skew-gated for present ones)
};

struct TimeWindowSyncConfig {
  uint64_t max_skew_ns = 0;            // Required when kTimeWindowSync; max |t_i - t_anchor|
  uint64_t wait_window_ns = 0;         // Max wall/monotonic time to wait after anchor arrival
  uint64_t early_emit_skew_ns = 0;     // Optional: emit immediately if all |t_i - t_anchor| <= this
  uint32_t max_pending_anchors = 8;    // Bounded pending queue; oldest evicted on overflow
  uint64_t clock_jump_reset_ns = 5'000'000'000ULL;  // Flush stale buffers on large backward jump
  IncompletePolicy on_incomplete = IncompletePolicy::kDrop;
};
```

### 3.2 Timestamp Extraction

```cpp
template <typename M>
using TimestampExtractor = std::function<uint64_t(const M&)>;
```

Resolution order for default extractor (compile-time trait, zero runtime overhead):
1. `msg.header().timestamp_sec()` (Apollo protobuf convention, converted to `uint64_t` ns) or `msg.timestamp()` (`PodMessage` / `RawMessage` if present).
2. Explicit caller-provided `TimestampExtractor<M>`.
3. Fallback: receive monotonic clock (`Clock::now()`), logging a one-time `AWARN` so users never mistake arrival time for hardware capture time.

### 3.3 `Component` / `DataVisitor` Integration
- Keep `DataFusion<M0, M1, M2, M3>` interface unchanged (`cyber/data/fusion/data_fusion.h`).
- Optional `sync_config` on `ReaderOption`/`ComponentConfig` (proto) or `DataVisitor` constructor overload.
- `DataVisitor` registers arrival callbacks on **all participating channels** (`M0..M3`), not only `M0`, when `SyncPolicy::kTimeWindowSync` is active.

## 4. Data Structures & Algorithm

### 4.1 Per-Channel Ordered Buffer
For each channel `i` in `0..N-1`:
- Small bounded `std::deque<StampedSample<M_i>>` (capacity = `queue_size_i`), kept sorted by `timestamp_ns`:
  - Normal monotonic arrival: O(1) `push_back`.
  - Minor out-of-order arrival: insertion scan from back (tiny N, typically 8–32).
  - Overflow: evict front (oldest timestamp).

### 4.2 Pending Anchor Queue
Each arrival on the anchor channel (`M0`, timestamp `t_a`, arrival monotonic `now_ns`) creates:
```cpp
struct PendingAnchor {
  std::shared_ptr<M0> anchor;
  uint64_t anchor_ts_ns;
  uint64_t deadline_mono_ns;  // now_ns + wait_window_ns
};
```
- Bounded by `max_pending_anchors`.
- If full on push: finalize/evict the oldest anchor immediately (never silently lose state without incrementing `sync_window_overflow_count`).

### 4.3 Evaluation & Early-Emit Proof

`EvaluatePending(now_ns)` scans pending anchors in FIFO order (always emits in anchor order):

For each channel `i >= 1`, find candidate `best_i` minimizing `delta_i = |t_i - t_a|`:
- **Provably finalized condition (`can_early_emit`)** — holds when for every `i >= 1`:
  - Buffer `i` contains at least one sample with `t_i >= t_a` (assuming monotonic per-channel future arrivals, no later sample can be closer to `t_a` than the current nearest), **OR**
  - `best_i` exists and `delta_i <= early_emit_skew_ns` (caller explicitly declared "close enough").
- **Decision**:
  1. If `can_early_emit`:
     - If all channels have `best_i` with `delta_i <= max_skew_ns`: **emit immediately** (`early_emit_count++`).
     - Else (channel already passed `t_a` and still exceeds `max_skew_ns`): **drop immediately** (`dropped_skew_count++`) — waiting longer cannot fix it!
  2. Else if `now_ns >= pending.deadline_mono_ns`:
     - Re-check best candidate per channel against `max_skew_ns`.
     - If complete -> **emit** (`matched_count++`).
     - Else -> apply `on_incomplete` (`dropped_timeout_count++` or emit partial with nulls).
  3. Else: stop scanning FIFO (preserve ordering) and wait for next arrival or deadline tick.

### 4.4 Edge Cases

| Edge Case | Handling |
| --- | --- |
| **Out-of-order sensor arrival** (e.g., `M1(101)` arrives before `M1(99)`) | Sorted insert places `99` before `101`; nearest selection picks accurately |
| **Duplicate timestamps** | Deterministic tie-breaker: prefer earlier arrival (smaller sequence number) |
| **Large backward clock jump** (e.g., bag loop / NTP step, `t_new + clock_jump_reset_ns < last_ts`) | Clear channel deques + pending anchors, increment `sync_clock_reset_count`, log `AWARN` |
| **Starved secondary sensor** | Anchor expires at `deadline_mono_ns`, drops cleanly with `dropped_timeout_count`, never stalls `M0` beyond `wait_window_ns` |
| **Slow downstream callback** | `buffer_fusion_` uses existing `CacheBuffer` overflow policy + metrics |
| **Borrowed `PodMessage` zero-copy** | `shared_ptr<PodMessage>` holds borrow owner intact until consumer finishes; no copy |
| **Shutdown** | Detach callbacks from all channels `M0..M3` under each buffer's mutex (matching `AllLatest::~AllLatest`) |

### 4.5 Deadline Wakeup (No Extra Thread)
- When a pending anchor cannot early-emit, schedule a single one-shot timer on the existing global `TimingWheel` for `earliest_deadline_mono_ns`.
- If an earlier arrival resolves that anchor before the timer fires, the tick is a cheap O(1) no-op checking `pending_anchors_.empty()`.

## 5. Observability (`metrics::Endpoint`)

Allocated only when `SyncPolicy::kTimeWindowSync` is enabled (zero overhead for `AllLatest`):
- Counters:
  - `sync_matched_count`
  - `sync_early_emit_count`
  - `sync_dropped_skew_count`
  - `sync_dropped_timeout_count`
  - `sync_window_overflow_count`
  - `sync_clock_reset_count`
- Distributions (reusing existing `metrics::Histogram`):
  - `sync_skew_ns` (max `|t_i - t_anchor|` per emitted tuple)
  - `sync_wait_ns` (`emit_mono_ns - anchor_arrival_mono_ns`)

## 6. Deterministic TDD Test Trace Matrix

Write these unit tests in `cyber/data/fusion/time_window_sync_test.cc` using a fake clock **before** writing production code:

| Trace | Events (`(arrival_ms, ch, ts_ms)`) | Config (`max_skew`, `wait`) | Expected Output |
| --- | --- | --- | --- |
| **Exact / Early emit** | `(0, M0, 100)`, `(2, M1, 100)` | `(10ms, 20ms)` | Emit `(100, 100)` at `t=2ms` (early emit, did not wait 20ms) |
| **Nearest, not latest** | `(0, M1, 90)`, `(5, M0, 100)`, `(8, M1, 102)`, `(9, M1, 115)` | `(15ms, 20ms)` | At `t=5ms` waits (does NOT emit `(100, 90)`); at `t=8ms` emits `(100, 102)` |
| **Pass-over early drop** | `(0, M0, 100)`, `(3, M1, 130)` | `(10ms, 50ms)` | Drop at `t=3ms` with `dropped_skew_count=1` (no point waiting 50ms) |
| **Timeout drop** | `(0, M0, 100)` (no `M1`) | `(10ms, 20ms)` | Nothing at `t=19ms`; at `t=20ms` `dropped_timeout_count=1` |
| **Out-of-order recovery** | `(0, M0, 100)`, `(4, M1, 105)`, `(6, M1, 101)` | `(10ms, 20ms)` | If `early_emit_skew_ns=0`: emits `(100, 105)` on arrival of `105` (documents the strict tradeoff); with `wait_window` configured, verify tie-breaking deterministically |
| **FIFO ordering** | `(0, M0, 100)`, `(5, M0, 200)`, `(6, M1, 200)`, `(20, tick)` | `(10ms, 20ms)` | `100` finalized (timeout drop) at `t=20ms` before `200` emits `(200, 200)` |
| **Overflow bound** | 10 `M0` frames with `max_pending_anchors=4` | `(10ms, 100ms)` | Oldest evicted, `sync_window_overflow_count == 6`, memory bounded |
| **Clock jump backward** | `(0, M0, 10000)`, `(1, M0, 100)` | `clock_jump_reset=5s` | Clears stale buffers, `sync_clock_reset_count == 1`, resumes matching |
| **Zero-copy ownership** | `PodMessage` borrowed buffer passed through sync | `(10ms, 20ms)` | Emitted `msg->is_borrowed() == true`, identical `data()` pointer |
