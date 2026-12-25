# Environment variables

Use environment variables for deployment-specific process settings. Put
persistent, product-wide messaging behavior in `conf/cyber.pb.conf` instead of
making it depend on an operator's shell.

For supported behavior, prefer the variables listed under **Runtime and
transport**. Variables described as diagnostic or internal are not stable
configuration interfaces.

## Runtime activation

`bin/setup.bash` is the supported entry point. It discovers its own runtime
root and sets the required search paths.

| Variable | Scope | Purpose |
| --- | --- | --- |
| `WHEELOS_RUNTIME_ROOT` | Selected runtime | Identifies the complete runtime; `setup.bash` sets it and `cyber_launch` requires it |

Sourcing `bin/setup.bash` is preferable to constructing a related group of
`PATH`, `LD_LIBRARY_PATH`, `PYTHONPATH`, and `WHEELOS_RUNTIME_ROOT` values
manually. See [Runtime layout](runtime-layout.md).

Some native executables can infer the root from their own location, and the
standalone `pycyber` wheel can select its bundled configuration. Do not rely
on those fallbacks when a shell command needs an explicit selected runtime.

The legacy variables `CYBER_PATH` and `APOLLO_ROOT_DIR` are ignored. Do not
use them to select a runtime or configuration.

## Runtime and transport

### DDS domain and discovery

| Variable | Default | Behavior |
| --- | --- | --- |
| `CYBER_DOMAIN_ID` | `80` | Fast DDS domain identifier |
| `CYBER_IP` | See below | Local IPv4 address used for RTPS locators |
| `CYBER_RTPS_PEERS` | Empty | Comma-separated IPv4 peer addresses for unicast discovery |
| `CYBER_RTPS_MULTICAST` | Disabled | Set to `1` to enable standard DDS multicast discovery |
| `CYBER_RTPS_SOCKET_BUFFER_BYTES` | `0` | Positive value sets both RTPS send and receive socket buffer sizes |
| `CYBER_RTPS_ASYNC_PUBLISH` | Disabled | Set to `1` to use asynchronous RTPS publication |

`setup.bash` sets `CYBER_DOMAIN_ID=80` when it is not already defined.
Processes that communicate through RTPS must use the same domain, discovery
method, and compatible peer configuration.

For multi-host unicast discovery, set an explicit local address and peers:

```bash
export CYBER_IP=10.0.0.10
export CYBER_DOMAIN_ID=80
export CYBER_RTPS_PEERS=10.0.0.11,10.0.0.12
```

`CYBER_RTPS_PEERS` may contain the local address; duplicate and invalid IPv4
entries are ignored. The RTPS participant adds the selected local address to
its own peer list.

Without `CYBER_IP`, general host metadata selects the first non-loopback IPv4
address, while the RTPS participant falls back to `127.0.0.1`. Set
`CYBER_IP` explicitly whenever cross-host discovery must use a particular
interface.

Large fragmented RTPS payloads may also require matching Linux
`net.core.rmem_max` and `net.core.wmem_max` limits. Check the effective
configuration with:

```bash
cyber_diag --check env,net
```

### Iceoryx runtime

| Variable | Default | Behavior |
| --- | --- | --- |
| `CYBER_ICEORYX_START_ROUDI` | `1` | Start an embedded RouDi; `0` expects an external RouDi |
| `CYBER_ICEORYX_MEMPOOL_CHUNK_SIZE` | `8388608` | Embedded RouDi large-chunk size in bytes |
| `CYBER_ICEORYX_MEMPOOL_CHUNK_COUNT` | `16` | Embedded RouDi large-chunk count |
| `CYBER_ICEORYX_ROUDI_LOCK` | `/tmp/cyber_iceoryx_roudi.lock` | Lock path coordinating embedded RouDi startup |
| `CYBER_ICEORYX_ROUDI_TIE_TO_PARENT` | `1` | Terminate embedded RouDi when its parent process exits |

The default embedded pool holds 16 chunks of 8 MiB. Increase the count for
workloads with more concurrent loans. Increase chunk size only when a single
borrowed message exceeds 8 MiB.

Pin every process in one Iceoryx group to the same pool and RouDi ownership
model. Mixing embedded and external RouDi processes in one communication
group is a deployment error.

### Recorder reader depth

`CYBER_PENDING_QUEUE_SIZE` controls the reader pending queue used by
`cyber_recorder` when it records live channels. Its default is `50`.

This variable does not change the application `Reader` default, which is `1`
and is configured per reader or per component reader option.

### Transport profile output

Set `CYBER_TRANSPORT_PROFILE_PATH` to write a TOML transport-profile snapshot
when `Transport::Shutdown()` completes:

```bash
export CYBER_TRANSPORT_PROFILE_PATH=/tmp/wheelos-transport-profile.toml
```

The dump is best-effort diagnostic output. It is not written after `SIGKILL`,
an OOM termination, or a crash that bypasses transport shutdown.

## Logging

Cyber uses gflags/glog logging variables. `bin/setup.bash` sets
`GLOG_logtostderr=1` only when neither `GLOG_log_dir` nor
`GLOG_logtostderr` is already defined.

Common settings:

| Variable | Purpose |
| --- | --- |
| `GLOG_log_dir` | Directory for file logs |
| `GLOG_logtostderr` | Send logs to stderr instead of log files |
| `GLOG_alsologtostderr` | Write logs to stderr as well as files |
| `GLOG_minloglevel` | Minimum enabled severity |
| `GLOG_colorlogtostderr` | Enable colored stderr output |

For a service manager that collects stdout/stderr, keep the runtime default.
For file-based collection, choose a writable directory and set it before
starting the process:

```bash
export GLOG_log_dir=/var/log/wheelos
export GLOG_logtostderr=0
```

## Diagnostic and internal variables

`sysmo_start` enables periodic scheduler-status inspection in the process.
It is a diagnostic switch, not an application configuration interface.

The repository also reads `RUNFILES_DIR`, `RUNFILES_MANIFEST_FILE`,
`TEST_SRCDIR`, and `TEST_WORKSPACE` for Bazel runfiles, and several
test-only variables. Bazel generates them inside test processes. Do not set
them in a deployed runtime.

## Boolean and validation rules

Cyber's boolean helpers generally treat an unset or empty value as disabled
and recognize `0`, `false`, and `FALSE` as false. Use `1` and `0` explicitly
for portable scripts.

Validate a runtime shell before starting an application:

```bash
cyber_diag --check env,net,ipc
```

The check reports invalid runtime roots, domain identifiers, IP values, RTPS
peer lists, socket-buffer requests, and Iceoryx sizing. It does not prove
that a remote peer is reachable or that a workload meets performance limits.

## Related references

- [Runtime configuration](configuration.md)
- [Topology and transport](../guides/operations/topology-and-transport.md)
- [Runtime tools and diagnosis](../guides/tools/diagnosis.md)
- [Compatibility](compatibility.md)
