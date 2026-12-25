# QoS and reader behavior

QoS describes delivery expectations for a channel endpoint. It does not turn a
channel into a transaction, rate limiter, or universal delivery guarantee.
Each transport implements the applicable policies, and some fields only affect
specific backends.

## Defaults

When an application uses the channel-name overloads
`CreateWriter<T>(channel_name)` or `CreateReader<T>(channel_name, callback)`,
Core applies this `QosProfile`:

| Field | Default | Meaning |
| --- | --- | --- |
| `history` | `HISTORY_KEEP_LAST` | Retain only the newest messages within `depth` |
| `depth` | `1` | History capacity for `KEEP_LAST` |
| `mps` | `0` | Transport default |
| `reliability` | `RELIABILITY_RELIABLE` | Request reliable backend behavior where supported |
| `durability` | `DURABILITY_VOLATILE` | Do not provide a transient local history to late readers |

The default reader callback queue also has `pending_queue_size = 1`. A slow
callback can therefore skip older messages even when `depth` is larger.

## Configure a writer

Use `RoleAttributes` when an application needs a non-default profile. The
following excerpt assumes the process has initialized Cyber and `node`,
`SensorFrame`, and reader callback `OnImage` are defined by the application:

```cpp
#include "cyber/cyber.h"

apollo::cyber::proto::RoleAttributes attr;
attr.set_channel_name("/sensor/image");

auto* qos = attr.mutable_qos_profile();
qos->set_history(
    apollo::cyber::proto::QosHistoryPolicy::HISTORY_KEEP_LAST);
qos->set_depth(5);
qos->set_mps(30);
qos->set_reliability(
    apollo::cyber::proto::QosReliabilityPolicy::RELIABILITY_BEST_EFFORT);
qos->set_durability(
    apollo::cyber::proto::QosDurabilityPolicy::DURABILITY_VOLATILE);

auto writer = node->CreateWriter<SensorFrame>(attr);
```

`Writer::Write()` reports synchronous transport submission, not delivery or
callback completion. See
[delivery semantics](../reference/delivery-semantics.md) before treating a
boolean return value as an application acknowledgement.

## Configure a reader

`ReaderConfig` combines channel, QoS, and the scheduler callback queue:

```cpp
apollo::cyber::ReaderConfig config;
config.channel_name = "/sensor/image";
config.pending_queue_size = 8;
config.qos_profile.set_history(
    apollo::cyber::proto::QosHistoryPolicy::HISTORY_KEEP_LAST);
config.qos_profile.set_depth(5);
config.qos_profile.set_reliability(
    apollo::cyber::proto::QosReliabilityPolicy::RELIABILITY_BEST_EFFORT);
config.qos_profile.set_durability(
    apollo::cyber::proto::QosDurabilityPolicy::DURABILITY_VOLATILE);

auto reader = node->CreateReader<SensorFrame>(config, OnImage);
```

The two capacities have different purposes:

| Capacity | Controls | Result when exceeded |
| --- | --- | --- |
| `pending_queue_size` | Scheduler queue between transport receive and callback | Older pending messages can be skipped |
| `qos_profile.depth` | Reader blocker history used by `Observe()` and supported replay paths | Oldest retained history is discarded |

`Reader::SetHistoryDepth()` changes blocker history, not
`pending_queue_size`. The default initial reader fetch selects the newest
available message; a newly joined application does not receive every message
that predated it unless a supported durable-history path is configured.

## Policy behavior

### History

- `HISTORY_KEEP_LAST` retains the newest `depth` entries.
- `HISTORY_KEEP_ALL` requests all retained history, subject to transport and
  runtime resource limits. It is not a promise of unbounded memory.
- `HISTORY_SYSTEM_DEFAULT` delegates to the selected transport.

### Reliability

- `RELIABILITY_RELIABLE` requests retransmission or recovery where the backend
  supports it.
- `RELIABILITY_BEST_EFFORT` does not request retransmission.
- `RELIABILITY_SYSTEM_DEFAULT` delegates to the selected transport.

Reliability is not an end-to-end exactly-once guarantee. It does not prove that
an application callback completed before a shutdown or a process failure.

### Durability

- `DURABILITY_VOLATILE` retains no history for future readers.
- `DURABILITY_TRANSIENT_LOCAL` requests history replay to compatible late
  readers when the transport supports it.
- `DURABILITY_SYSTEM_DEFAULT` delegates to the selected transport.

Durable replay also depends on history depth, matching endpoint policy, and
transport support. Do not assume that a reader joining after publication will
receive the first message.

### Messages per second

`mps` is not a write throttle. In the RTPS mapping it tunes the Fast DDS
heartbeat period and is clamped to the supported range. It does not limit
`Writer::Write()` calls or protect a slow consumer. Use an application-level
rate limiter or drop policy for that purpose.

## Recommended configurations

| Workload | Reasonable starting point | Verify |
| --- | --- | --- |
| Camera or other high-rate sensor stream | `KEEP_LAST`, small depth, best effort, volatile | Loss, p99 latency, slow-consumer behavior |
| Control command that must survive transient RTPS loss | Reliable, volatile | Backend failure and reconnect behavior |
| State required by late joiners | Reliable plus transient-local history | Late join, history depth, restart behavior |
| Record processing | `RecordReader`/`RecordViewer` directly | File ordering and timestamp range |

Do not raise queue depth or reliability to compensate for unbounded callback or
consumer work. Bound processing first, measure with
[performance testing](../validation/performance.md), and check long-run
stability.

## Python boundary

The current Python `Node.create_writer()` accepts `qos_depth`; it does not
expose the complete C++ `QosProfile`. Python readers similarly do not expose
`ReaderConfig.pending_queue_size`. Use the Python option documented in
[Python applications](python/index.md), and move QoS-sensitive paths to C++
when the full profile is required.

## Source references

- [`QosProfile` schema](https://github.com/wheelos/core/blob/main/cyber/proto/qos_profile.proto)
- [`ReaderConfig` and node channel creation](https://github.com/wheelos/core/blob/main/cyber/node/node_channel_impl.h)
- [Reader queue and observation behavior](https://github.com/wheelos/core/blob/main/cyber/node/reader.h)
- [RTPS policy mapping](https://github.com/wheelos/core/blob/main/cyber/transport/rtps/attributes_filler.cc)

## Next

- [Delivery semantics](../reference/delivery-semantics.md)
- [Topology and transport runtime](operations/topology-and-transport.md)
- [Performance testing](../validation/performance.md)
- [Stability testing](../validation/stability.md)
