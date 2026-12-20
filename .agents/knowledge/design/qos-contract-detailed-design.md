# QoS Contract Detailed Design (Phase 3)

Status: Detailed design (implementation deferred until Phases 1/2/5/6 stabilize).
Parent overview: [AD middleware ROS 2 gap analysis & design](ad-middleware-ros2-gap-design.md).

## 1. Design Goal

Give AD and robotics nodes **honest, backend-agnostic QoS guarantees and failure observability** without pretending every local transport implements full DDS wire semantics.

Non-goals:
- No full OMG DDS XML profile language.
- No implicit rate limiting on the publish hot path (`mps` stays documented as RTPS heartbeat tuning).

## 2. Responsibility Split (3 Layers)

| Layer | Owner | Guarantees | Transports Covered |
| --- | --- | --- | --- |
| **A. Compatibility Check** | Middleware (`cyber/transport/qos/`) | Discovery-time offered vs requested check; structured error + metrics + optional callback | `INTRA`, `SHM`, `ICEORYX`, `RTPS`, `HYBRID` |
| **B. Wire / Buffer Semantics** | Each transport backend | Only what the backend actually enforces; unsupported requests fail/warn explicitly | Per-backend matrix below |
| **C. Temporal Guards** | Middleware (`Writer`/`Reader` + `TimingWheel` + `ChannelBuffer`) | `deadline`, `liveliness`, `lifespan` independent of transport backend | All transports uniformly |

### Honest Capability Matrix

| Policy | `INTRA` | `SHM` | `ICEORYX` | `RTPS` | Enforced By |
| --- | --- | --- | --- | --- | --- |
| `history` / `depth` | `ChannelBuffer` | `ChannelBuffer` (pool size separate) | `historyCapacity`/`queueCapacity` | Fast DDS `historyQos` | Backend + `ChannelBuffer` |
| `reliability` | Reliable (direct call) | Best-effort (no retransmit) | Best-effort (`DISCARD_OLDEST_DATA`) | Fast DDS `m_reliability` | Backend (checked at discovery) |
| `durability` (`TRANSIENT_LOCAL`) | `Hybrid` `History<M>` | `Hybrid` `History<M>` | Native `historyCapacity`/`historyRequest` | Fast DDS `m_durability` | DDS for RTPS-only; `Hybrid` for non-RTPS |
| `deadline` | ✅ | ✅ | ✅ | ✅ (also mapped to DDS) | Middleware `TimingWheel` |
| `liveliness` | ✅ | ✅ | ✅ | ✅ (also mapped to DDS) | Middleware lease / `TopologyManager` |
| `lifespan` | ✅ | ✅ | ✅ | ✅ (also mapped to DDS) | `ChannelBuffer` enqueue/fetch |
| `incompatible_qos` callback | ✅ | ✅ | ✅ | ✅ (Fast DDS listener) | Middleware + Fast DDS |

## 3. Proto Additions (`cyber/proto/qos_profile.proto`)

Keep all new fields `optional` with default `0` (disabled / infinite) for full wire and config backward compatibility:

```protobuf
enum QosLivelinessPolicy {
  LIVELINESS_SYSTEM_DEFAULT = 0;
  LIVELINESS_AUTOMATIC = 1;
  LIVELINESS_MANUAL_BY_TOPIC = 2;
}

message QosProfile {
  optional QosHistoryPolicy history = 1 [default = HISTORY_KEEP_LAST];
  optional uint32 depth = 2 [default = 1];
  optional uint32 mps = 3 [default = 0];  // RTPS heartbeat hint only, NOT rate limit
  optional QosReliabilityPolicy reliability = 4 [default = RELIABILITY_RELIABLE];
  optional QosDurabilityPolicy durability = 5 [default = DURABILITY_VOLATILE];
  // 0 = disabled (infinite).
  optional uint64 deadline_ns = 6 [default = 0];
  optional uint64 lifespan_ns = 7 [default = 0];
  optional QosLivelinessPolicy liveliness = 8 [default = LIVELINESS_AUTOMATIC];
  optional uint64 liveliness_lease_duration_ns = 9 [default = 0];
}
```

### Clarifying `depth` vs `pending_queue_size` (`cyber/proto/component_conf.proto`)
- `qos_profile.depth`: transport/history depth (`Hybrid History<M>`, RTPS `historyQos`, Iceoryx `queueCapacity`).
- `ReaderOption.pending_queue_size`: unprocessed callback queue depth in `ChannelBuffer`.
- Rule: warn once if `qos_profile.history == HISTORY_KEEP_LAST && qos_profile.depth > 0 && pending_queue_size > qos_profile.depth`, so users notice silent double-buffering mismatch.

## 4. Compatibility Checker (`cyber/transport/qos/qos_compatibility.h`)

Pure, allocation-free helper evaluated on every `Enable(opposite_attr)`:

```cpp
enum class QosPolicyId : uint8_t {
  kNone = 0,
  kReliability,
  kDurability,
  kDeadline,
  kLiveliness,
};

struct QosCompatibilityResult {
  bool compatible = true;
  QosPolicyId first_incompatible_policy = QosPolicyId::kNone;
  const char* reason = "";
};

QosCompatibilityResult CheckQosCompatibility(
    const proto::QosProfile& offered,
    const proto::QosProfile& requested);
```

Exact RxO (Request vs Offered) rules:
1. **Reliability**: `offered == BEST_EFFORT && requested == RELIABLE` -> incompatible.
2. **Durability**: `offered == VOLATILE && requested == TRANSIENT_LOCAL` -> incompatible.
3. **Deadline**: if `requested.deadline_ns > 0`, require `offered.deadline_ns > 0 && offered.deadline_ns <= requested.deadline_ns` -> otherwise incompatible.
4. **Liveliness**: `offered.liveliness < requested.liveliness` (stricter requested), or `requested.liveliness_lease_duration_ns > 0 && (offered.liveliness_lease_duration_ns == 0 || offered.liveliness_lease_duration_ns > requested.liveliness_lease_duration_ns)` -> incompatible.

Behavior on incompatibility:
- Log rate-limited `AERROR` with channel, writer node, reader node, offered vs requested values.
- Increment `metrics::Endpoint` counter (`qos_incompatible_count` to be added when Phase 3 lands).
- Fire optional user callback `QosEventCallback(QosEvent)` registered on `ReaderConfig` / `Writer`.
- Do **not** crash or silently mutate the caller's QoS profile.

## 5. Fast DDS Listener Integration (`cyber/transport/rtps/sub_listener.cc`)

Wire these callbacks (currently `onSubscriptionMatched` is a no-op):
- `on_requested_incompatible_qos` (Subscriber) -> maps `last_policy_id` to `QosPolicyId`, forwards to unified `QosEvent` handler.
- `on_offered_incompatible_qos` (Publisher) -> same.
- `on_requested_deadline_missed` (Subscriber) -> increments `deadline_missed_count`, emits `QosEvent::kDeadlineMissed`.
- `on_liveliness_changed` (Subscriber) -> emits `QosEvent::kLivelinessLost` when `alive_count_change < 0 && alive_count == 0`.

For `AttributesFiller`:
- Map `deadline_ns` -> `qos.m_deadline.period`.
- Map `lifespan_ns` -> `qos.m_lifespan.duration`.
- Map `liveliness` + `liveliness_lease_duration_ns` -> `qos.m_liveliness`.
- Remove duplicate `HybridTransmitter::ReplayHistoryMsg` when the pair is RTPS-only (`DIFF_HOST` or explicit `RTPS`), letting DDS native `TRANSIENT_LOCAL` own replay.

## 6. Middleware Temporal Guards (Non-RTPS Uniformity)

### 6.1 `deadline`
- `Reader` stores `std::atomic<uint64_t> last_msg_mono_ns_`.
- When `deadline_ns > 0`, register a single periodic check on the existing global `TimingWheel` (no thread per reader).
- On tick: if `now_ns - last_msg_mono_ns_ >= deadline_ns`, fire `kDeadlineMissed` and increment metric.
- Zero overhead when `deadline_ns == 0`.

### 6.2 `lifespan`
- Checked in `ChannelBuffer::Fetch` (and optionally on `Enqueue` eviction):
  - Sample carries `enqueue_mono_ns` (and message header timestamp when provided).
  - If `lifespan_ns > 0 && now_ns - sample_ts_ns > lifespan_ns`, skip the sample and increment `DropReason::LifespanExpired`.
- Prevents stale perception/control frames from executing after a GC pause, scheduler stall, or consumer lag spike.

### 6.3 `liveliness`
- `AUTOMATIC`: driven by `TopologyManager` participant/writer presence (zero extra traffic).
- `MANUAL_BY_TOPIC`: driven by writer `Write`/`Publish` timestamps (shares the same `last_msg_mono_ns_` mechanism as `deadline`).

## 7. TDD Test Matrix (Write Red First)

| Test Case | Layer | Asserts |
| --- | --- | --- |
| `CheckQosCompatibility` truth table | `unit` | Every RxO rule for reliability, durability, deadline, liveliness |
| Hybrid mismatch (`BEST_EFFORT` writer vs `RELIABLE` reader) | `integration` | Callback invoked, structured metric incremented, no hang |
| RTPS external mismatch via Fast DDS listener | `integration` | `on_requested_incompatible_qos` & `on_offered_incompatible_qos` emit `QosEvent` |
| Stopped writer triggers `deadline` on `INTRA` / `ICEORYX` / `RTPS` | `integration` | Callback fires within bounded `[deadline, deadline + tolerance]` |
| Resumed writer stops further `deadline` misses | `integration` | Miss counter stops incrementing after traffic resumes |
| `lifespan` drops expired samples | `unit` | Stale sample skipped, fresh sample delivered, `LifespanExpired` count exact |
| Disabled QoS (`0` defaults) hot-path guard | `performance_regression` | `runtime_metrics_hot_path_benchmark_test` shows zero regression |
