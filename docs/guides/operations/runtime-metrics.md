# Runtime Metrics snapshots

Runtime Metrics provides a low-overhead per-process JSON snapshot of active
writers, readers, callbacks, tasks, queueing, latency windows, drops, and
transport errors. It is disabled by default.

The feature is intended for local diagnosis and controlled performance
experiments. The JSON file is the supported export interface; Core does not
start an HTTP server for these snapshots.

## Enable snapshots

Add `runtime_metrics_conf` to the active `cyber.pb.conf`:

```protobuf
runtime_metrics_conf {
  mode: BASIC
  snapshot_path: "/run/user/1000/wheelos-runtime/metrics"
}
```

Prepare a private, user-owned directory:

```bash
mkdir -m 700 -p /run/user/$(id -u)/wheelos-runtime
```

`snapshot_path` is an absolute path prefix, not the final filename. Core
appends `.<pid>.json`, creating a path such as
`/run/user/1000/wheelos-runtime/metrics.1234.json`.

Setting a non-`OFF` mode without `snapshot_path` enables internal collection
but writes no external snapshot. For customer-visible output, set both fields.

The parent directory must:

- exist;
- be owned by the effective user;
- grant no group or other permissions;
- be writable by that user.

If export initialization fails, Cyber initialization fails and the metrics
mode is not silently reported as active.

## Modes

| Mode | Behavior |
| --- | --- |
| `OFF` | Default; runtime metric endpoints are not registered |
| `BASIC` | Enables endpoint registration and JSON snapshots |
| `DETAILED` | Also enables the collector; the current snapshot schema records the same endpoint fields as `BASIC` |

Choose `OFF` for production workloads unless the snapshot overhead has been
measured in that environment. Do not assume that `DETAILED` currently emits
more fields than `BASIC`; consumers should use `schema_version` and known
field names.

## Snapshot lifecycle

After initialization, Core:

1. writes the first snapshot;
2. atomically replaces the file approximately every second;
3. writes a final snapshot during orderly shutdown;
4. removes the previous file by rename rather than writing in place.

New snapshot files use owner read/write permissions (`0600`). The temporary
write and final file remain in the same private directory.

There is one `process_instance` identifier in each snapshot. Endpoint series
that retire are retained in a bounded snapshot history until displaced.
`live_series` reports the current count. The process can hold at most 4096
active series; `rejected_registrations` makes overflow visible.

## Output

The top-level schema is:

```json
{
  "schema_version": 1,
  "process_instance": "unique-id",
  "generated_at_unix_ns": 0,
  "mode": "basic",
  "live_series": 1,
  "rejected_registrations": 0,
  "retired_snapshots_dropped": 0,
  "endpoints": []
}
```

Each endpoint contains stable identity fields and counters relevant to its
kind:

- `writer`: publish attempts, results, errors, latency, and transport state
- `receiver` and `consumer`: receive, enqueue, dequeue, queue depth, discard,
  and drop reasons
- `task`: scheduling and callback activity
- callback and queue latency `count`, `p50_ns`, `p90_ns`, `p99_ns`,
  `p999_ns`, and `max_ns`
- GPU counters for quarantine, fence timeout, consumer loss, and rollback

Latency windows cover the current 60-second window. Samples outside the
supported 1 microsecond–60 second range are counted as underflow or overflow.
Counters are cumulative for the endpoint lifetime unless their field name
identifies a window or a high-water mark.

Inspect a current file with ordinary JSON tooling:

```bash
python3 -m json.tool /run/user/$(id -u)/wheelos-runtime/metrics.1234.json
```

## Performance verification

The deterministic regression suite exercises mode overhead, Node Pub/Sub
counters, and snapshot/JSON cost:

```bash
bazel test --config=ci \
  //tests/perf_test:runtime_metrics_hot_path_benchmark_test \
  //tests/perf_test:runtime_metrics_pubsub_benchmark_test \
  //tests/perf_test:runtime_metrics_snapshot_benchmark_test \
  //tests/perf_test:runtime_metrics_compare_test
```

These tests compare behavior and output shape. For release claims, use the
controlled procedure in [Performance testing](../../validation/performance.md).

## Privacy and operations

- Treat snapshots as internal operational data.
- Channel, node, consumer, and task names can reveal application structure.
- Keep snapshot directories private and rotate or remove old PID files.
- Do not expose the directory through an unauthenticated web server.
- Validate JSON parsing before sending it to external systems.

## Related pages

- [Configuration reference](../../reference/configuration.md)
- [Runtime diagnostics CLI](../../reference/cli/diagnostics.md)
- [Performance testing](../../validation/performance.md)
