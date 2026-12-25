# Runtime configuration

WheelOS Core reads process-wide runtime settings from
`<runtime>/conf/cyber.pb.conf`. The file uses Protobuf text format and is
loaded once when the Cyber singleton initializes. Changing it requires a new
process.

The selected runtime is identified by `WHEELOS_RUNTIME_ROOT`, normally through
`bin/setup.bash`. A missing or invalid runtime configuration prevents
initialization. See [Runtime layout](runtime-layout.md).

## Configuration structure

`CyberConfig` contains these groups:

| Group | Purpose |
| --- | --- |
| `transport_conf` | SHM, Iceoryx, RTPS, hybrid routing, slow-consumer policy, and history limits |
| `run_mode_conf` | Reality/simulation node behavior and clock source |
| `scheduler_conf` | Common scheduler limits and placement defaults |
| `runtime_metrics_conf` | In-process runtime Metrics level and snapshot export |
| `perf_conf` | Low-level diagnostic event collection |

The repository default is:

```protobuf
transport_conf {
  shm_conf {
    notifier_type: "multicast"
  }
  communication_mode {
    same_proc: INTRA
    diff_proc: ICEORYX
    diff_host: RTPS
  }
  slow_consumer_policy: DROP
}

run_mode_conf {
  run_mode: MODE_REALITY
  clock_mode: MODE_CYBER
}

scheduler_conf {
  routine_num: 100
  default_proc_num: 16
}
```

The default file omits `runtime_metrics_conf` and `perf_conf`; their effective
defaults are `runtime_metrics_conf.mode: OFF` and `perf_conf.enable: false`.

## Transport

See [Topology and transport](../guides/operations/topology-and-transport.md)
for selecting transports between processes and hosts.

### Communication mode

`communication_mode` maps each peer relationship to a backend:

| Field | Allowed production values | Shipped value |
| --- | --- | --- |
| `same_proc` | `INTRA`, `SHM`, `ICEORYX`, `RTPS` | `INTRA` |
| `diff_proc` | `SHM`, `ICEORYX`, `RTPS` | `ICEORYX` |
| `diff_host` | `RTPS` | `RTPS` |

`HYBRID` is also an available mode value in the schema. The receiver and
transmitter map peer locality and message type to a concrete backend. Use one
explicit mode only for controlled experiments or failure isolation.

### SHM and Iceoryx

`shm_conf.notifier_type` accepts `condition` or `multicast`. When omitted, the
runtime uses `condition`; the shipped configuration selects `multicast`.

`shm_conf.shm_type` accepts `xsi` or `posix`. When omitted, the runtime uses
`xsi`. `shm_locator` supplies the multicast IP and port when multicast
notification is selected.

Iceoryx transport is selected by `communication_mode.diff_proc: ICEORYX` for
`PodMessage` traffic. Its embedded RouDi defaults to a configurable 8 MiB
chunk pool with 16 chunks. The pool is controlled by environment variables,
not `cyber.pb.conf`; see [Environment variables](environment-variables.md).

### Slow-consumer policy and history

`slow_consumer_policy` accepts `DROP` or `OVERWRITE`. For the current Iceoryx
paths, both values map to Iceoryx `DISCARD_OLDEST_DATA`; `DROP` logs an
explicit mapping warning. Do not assume the two enum values produce different
Iceoryx queue behavior.

`resource_limit.max_history_depth` is the upper bound for history retention.
The schema default is `1000`. A reader or writer QoS depth is clamped to this
limit.

### RTPS participant attributes

`participant_attr` supplies Fast DDS participant timing and port settings:

| Field | Default | Unit |
| --- | ---: | --- |
| `lease_duration` | `12` | seconds |
| `announcement_period` | `3` | seconds |
| `domain_id_gain` | `200` | port mapping multiplier |
| `port_base` | `10000` | first RTPS port |

Keep lease duration and announcement period at least 30% apart. Environment
overrides such as the DDS domain and peer list are documented in
[Environment variables](environment-variables.md).

## Run mode and clock

`run_mode_conf.run_mode` controls how a `Node` creates communication
endpoints:

- `MODE_REALITY`: join topology and use the selected transport path. This is
  the default and the only customer deployment mode.
- `MODE_SIMULATION`: use the in-process simulation reader/writer adapters for
  a single process. Do not use simulation mode to claim cross-process or
  cross-host transport validation.

`clock_mode` selects the clock returned by `apollo::cyber::Clock::Now()`:

- `MODE_CYBER` reads wall time.
- `MODE_MOCK` starts at zero and follows `Clock` messages on `/clock`.
  Initialization creates an internal reader for that channel.

Mock mode does not replace direct `apollo::cyber::Time::Now()` calls. Use
`Clock::Now()` for time that must follow the configured simulation clock.

Set `MODE_SIMULATION` and `MODE_MOCK` only in simulation or deterministic test
products. Do not mix them into a vehicle runtime product without an explicit
simulation product boundary.

## Scheduler

Global `scheduler_conf` supplies defaults shared by scheduler creation:

- `routine_num` sizes the coroutine context pool.
- `default_proc_num` is used when a policy-specific configuration omits its
  processor count.
- `process_level_cpuset` applies a process-level CPU affinity mask.
- `threads` configures named inner threads.

Concrete `classic` and `choreography` topology is loaded from
`conf/<process_group>.conf`. The factory falls back to `classic` when that
file is absent or its policy is unknown. See
[Scheduler strategy](../guides/operations/scheduler.md) for selecting and
validating a policy.

The current scheduler factory resolves the policy from the process-group
configuration. `mainboard -s` is passed through, but do not assume it changes
this lookup until the implementation changes.

## Runtime Metrics

`runtime_metrics_conf` enables in-process measurements for writers, readers,
consumers, tasks, and components:

```protobuf
runtime_metrics_conf {
  mode: BASIC
  snapshot_path: "/run/user/1000/wheelos/metrics"
}
```

Supported modes are `OFF`, `BASIC`, and `DETAILED`. `OFF` is the default.
Current code enables Metrics recording and export for both `BASIC` and
`DETAILED`; the selected mode is preserved in the JSON output, but this
release does not guarantee additional fields for `DETAILED`.

When `snapshot_path` is non-empty, it must be an absolute path without a
trailing slash. Its parent directory must:

- exist;
- be owned by the effective user;
- have no group or other permissions (`0700` or stricter).

The runtime appends `.<pid>.json` and rewrites the snapshot atomically about
once per second, plus once during orderly shutdown. A process ID is therefore
part of every exported filename.

Metrics are observational data. They do not establish reliable delivery or
replace the [delivery semantics](delivery-semantics.md) and
[validation procedures](../validation/index.md).

## Perf diagnostics

`perf_conf.enable` enables low-level diagnostic event recording.
`perf_conf.type` accepts `SCHED`, `TRANSPORT`, `DATA_CACHE`, or `ALL`. Current
`PerfEventCache` recording consumes `SCHED`, `TRANSPORT`, and `ALL`;
`DATA_CACHE` is present in the schema but has no independent recording branch
in this release.

This facility is intended for diagnostics. It is disabled by default and its
output format is not a supported cross-release data interface. Use the
customer-facing [Performance testing](../validation/performance.md) workflow
for comparable measurements.

## Validate configuration

After editing a product configuration:

```bash
source /path/to/runtime/bin/setup.bash
cyber_diag
```

Start the smallest application that uses the changed section, then inspect
its logs and runtime topology. A configuration file is valid only when the
selected product starts and the intended behavior is observable.
