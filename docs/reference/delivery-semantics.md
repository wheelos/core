# Delivery and shutdown semantics

This page describes the observable behavior of the current C++ channel runtime.
It defines implementation boundaries so applications do not treat a successful
write as a delivery guarantee.

The rules apply to normal topologies and transport modes. Specific backends can
add copies, serialization, buffering, or failure modes. They do not weaken the
application-level rules below.

## Writer submission is not delivery

| API or condition | Current behavior |
| --- | --- |
| `Write(const M&)` | Allocates a `shared_ptr<M>` and copies the application object before calling the transmitter |
| `Write(shared_ptr<M>)` | Passes the shared object to the transmitter without copying it at this layer; the backend may still copy or serialize |
| Successful `Write()` | Reports synchronous transport submission. It does not mean a reader received the message, invoked its callback, or retained history |
| Failed `Write()` | Returns `false` when the writer is not initialized or when every active backend rejects submission |
| `Loan()` / `Publish()` | Delegate to the selected transmitter; they do not imply zero-copy for every message type or route |

A write may allocate, serialize, acquire locks, or block inside a transport
backend. There is no general bounded execution-time guarantee for `Write()`.

### HYBRID result behavior

With HYBRID routing:

- no active reader can still produce `Write() == true`; no backend receives the
  message;
- multiple active backends are attempted and `true` means at least one backend
  accepted submission;
- a partial backend rejection is logged but is not represented separately;
- a caller cannot know which reader received the message from the boolean
  result.

Default volatile durability does not retain messages for a reader that joins
later. Enable an appropriate durability and history policy when late-joining
consumers must receive previous samples.

Never interpret `Write() == true` as `no_route == false`, reliable delivery, or
callback completion. Safety-critical flows that require confirmation need an
application acknowledgement or a protocol-level result in the message.

## Reader queues and ordering

| Surface | Current behavior |
| --- | --- |
| Payload | A callback receives a `shared_ptr<M>`; timestamps and sequence semantics are defined by the application |
| Reader delay | `GetDelayNs()` measures time recorded by the local reader enqueue path; it is not a source timestamp or cross-host transport latency |
| Pending queue | Default `pending_queue_size` is `1`; configure `ReaderConfig` when bursts require more capacity |
| Initial fetch | The first fetch selects the newest available message |
| Overflow | A late cursor skips older items and resumes at the newest surviving item |
| Ordering | Preserved only for readable items along one reader's local cursor. No total order is guaranteed across writers, backends, reconnects, or processes |

The same constraints apply to Python readers: a slow callback loses messages
after the configured queue capacity is exhausted. Inspect
`pending_queue_size` and QoS history separately; they control different
resources.

`Reader.Observe()` reads retained blocker history. It is not a work queue for
every message ever submitted. `SetHistoryDepth()` changes retained history; it
does not resize the pending callback queue.

## Callback lifetime

Every successful write does not guarantee that a callback will run. A reader
can skip a message because of queue overflow, shutdown, or lack of an active
backend.

During graceful shutdown, a reader:

1. leaves topology;
2. releases receiver ownership;
3. removes its scheduler task;
4. waits for an already executing callback to return.

Pending messages do not need to run during shutdown. There is no enforced
callback deadline or safe forced cancellation mechanism.

## Shutdown is not a submission barrier

`Writer::Shutdown()` removes topology registration and clears the writer's
transmitter ownership. A write, loan, or publish that already captured its
shared transmitter can finish after shutdown begins. Later writes return
`false`.

`Reader::Shutdown()` provides the callback boundary described above, but it is
not a deadline for unbounded application work.

`Clear()` stops scheduler work before transport and topology cleanup. On Python
exit, the runtime uses a separate cleanup path. A process killed without
orderly cleanup cannot promise graceful release.

Applications should:

- stop submission first;
- wait for application-level delivery confirmation if required;
- stop long-running callbacks with an application-owned cancellation flag;
- close readers, writers, nodes, and Python context managers explicitly;
- call `Clear()` or `cyber.shutdown()` before process exit.

## Restart and failure boundaries

Existing churn tests cover bounded process departure and re-attachment in the
scenarios they exercise. They do not prove recovery from every failure.

The following require separate fault injection and evidence:

- `SIGKILL` and OOM termination;
- host reboot and stale IPC resource reclamation;
- GPU completion-fence failure;
- stale-epoch acknowledgement rejection;
- loss of a network path while discovery remains reachable.

Do not infer crash-safe recovery from a graceful restart test. Do not infer
cross-host ordering from same-host tests.

## Operational guidance

- Size pending queues for burst duration and callback latency.
- Use sequence numbers and explicit gaps in application protocols.
- Treat dropped or skipped samples as an expected outcome unless an
  acknowledgement proves delivery.
- Use Runtime Metrics to observe queues, drops, callback latency, transport
  errors, and egress/ingress rates.
- Run bounded and long-run validation separately; see
  [Performance testing](../validation/performance.md) and
  [Stability testing](../validation/stability.md).

## Related references

- [Communication model](../concepts/communication.md)
- [Publish/subscribe basics](../guides/pubsub-basics.md)
- [Python applications](../guides/python/index.md)
- [Public API contract](api.md)
- [Runtime configuration](configuration.md)
