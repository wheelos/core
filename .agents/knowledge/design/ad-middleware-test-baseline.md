# AD Middleware Core Feature & Test Coverage Baseline

Living baseline mapping `wheelos/core` autonomous-driving middleware
capabilities to their canonical Bazel test layers, SOTA quality metrics, and
current gaps. Update this matrix whenever a feature or test target is added,
consolidated, or retired (see `.agents/skills/tdd/SKILL.md`).

## Governance Invariants

Enforced automatically by `python3 scripts/testing/check_test_layers.py`:

- Every `cc_test` / `py_test` / `sh_test` is classified in exactly one layer in
  `tests/BUILD` (`unit`, `integration`, `performance_regression`, `hardware`) or
  explicitly tagged `manual` for fixture/delivery-only checks.
- Zero orphan `*_test.{cc,py}` files outside `BUILD`.
- Zero intra-layer duplicates and zero cross-layer overlaps.
- Zero `manual` tests leaked into CPU CI suites (`unit`, `integration`,
  `performance_regression`).

Current inventory (verified by `check_test_layers.py`):
`167` concrete targets (`unit=93`, `integration=56`, `performance_regression=6`,
`hardware=9`, `manual=3` fixture/delivery targets).

## Core Capability -> Test Layer Matrix

| Domain | Core Capabilities | Unit (`//tests:unit`) | Integration (`//tests:integration`) | Performance / Stress | Hardware (`//tests:hardware`) | SOTA KPIs & Gaps |
| --- | --- | --- | --- | --- | --- | --- |
| **1. Lifecycle & Config** | `Init`/`Clear`, `GlobalData`, `Environment`, `ResourceManager`, binary/file/time utils | `//cyber/common:*_test`, `//tests/integration_test:cyber_lifecycle_test`, `//tests/public_api:*_test` | `//cyber/python/cyber_py3/test:{init,shutdown_exit}_test` | — | — | Clean repeated init/shutdown, zero UAF/leaks under Valgrind |
| **2. Lock-Free Base & Data** | `BoundedQueue`, `UnboundedQueue`, `AtomicHashMap`, `AtomicRWLock`, `ObjectPool`, `Blocker`, `CacheBuffer`, `DataVisitor`, `AllLatest` | `//cyber/base:*_test`, `//cyber/blocker:*_test`, `//cyber/data:*_test` | Covered via Node/Component integration | — | — | **Gap**: `TimeWindowSync` nearest-in-window multi-sensor sync + skew/timeout drop metrics |
| **3. Coroutine & Scheduler** | `CRoutine` (`swap_x86_64.S`/`swap_aarch64.S`), cross-thread migration, `Classic`/`Choreography` schedulers, CPU pinning, `SysMo`, `Task`, `Poller`, `Timer` | `//cyber/croutine:croutine_test` (incl. cross-thread `-O3` TLS migration), `//cyber/scheduler:{pin_thread,processor}_test`, `//cyber/io:poller_test`, `//cyber/time:*_test` | `//cyber/scheduler:scheduler{,_classic,_choreo}_test`, `//cyber/sysmo:sysmo_test`, `//cyber/task:task_test`, `//cyber/timer:timer_test` | `//tests/perf_test:scheduler_wakeup_jitter_test` (`//tests:performance_regression`) | — | Zero missed wakeups, TLS integrity under `-O3`, bounded wakeup p99 jitter |
| **4. Component & Mainboard** | `Component<M0..M3>`, `TimerComponent`, `ClassLoader`, `ModuleController`, `mainboard` DAG loading | `//cyber/component:*_test`, `//cyber/mainboard:module_controller_test` | `//cyber/class_loader:*_test`, `//tests/integration_test:mainboard_integration_test`, `//examples/tests:runtime_smoke_test` | — | — | **Gap**: minimal component health state machine (`Init`/`Active`/`Degraded`/`Error`) metrics |
| **5. Node Pub/Sub & Messages** | `Node`, `Writer`, `Reader`, `RawMessage` embedded-`\0`, `ProtobufFactory`, `MessageTraits` | `//cyber/node:{reader,writer}_test`, `//cyber/message:*_test` | `//cyber/node:{node,node_channel_impl,writer_reader,intra_reader_writer}_test`, `//tests/integration_test:{examples_integration_test,core_ad_robustness_test}` | `//tests/integration_test:examples_stress_test` | — | 0 payload corruption (incl. `\0`), bounded backpressure & drop accounting |
| **6. Service RPC & Parameters** | `Service`, `Client`, `Parameter`, `ParameterServer`, `ParameterClient` | `//cyber/parameter:parameter_test` | `//cyber/service:client_test`, `//cyber/parameter:parameter_{client,server}_test`, `//cyber/python/cyber_py3/test:parameter_test` | Valgrind leak matrix (`run_cyber_memory_leak_matrix.sh`) | — | **Gap**: `ParameterServer` `OnChange` callback & atomic validation rejection |
| **7. Service Discovery & Topology** | `TopologyManager`, `NodeManager`, `ChannelManager`, `ServiceManager`, `Graph`, `Warehouse` | `//cyber/service_discovery:{graph,role,warehouse,single_value_warehouse,multi_value_warehouse}_test` | `//cyber/service_discovery:{topology,node,channel,service}_manager_test`, `//tests/integration_test:cross_process_churn_test` | — | — | Clean join/leave convergence under cross-process crash/restart churn |
| **8. Transport Matrix & QoS** | `INTRA`, `SHM`, `RTPS` (Fast DDS 2.14.6), `ICEORYX`, `HYBRID`, `QosProfile` | `//cyber/transport/common:*_test`, `//cyber/transport/message:*_test`, `//cyber/transport/dispatcher:dispatcher_test`, `//cyber/transport/shm:profile_test` | `//cyber/transport:transport_test`, `//cyber/transport/dispatcher:{intra,shm,rtps}_dispatcher_test`, `//cyber/transport/integration_test:*_transceiver_test`, `//cyber/transport/rtps:rtps_test`, `//cyber/transport/shm:condition_notifier_test`, `//tests/integration_test:core_transport_matrix_test` | `//tests/perf_test:transport_zero_copy_regression_test`, `scripts/release/run_performance_baseline.sh` (freq/bw/fanout/fanin/CPU interference), 7200s stability | — | **Gap**: `CheckQosCompatibility` + incompatible-QoS observability + `deadline`/`liveliness`/`lifespan` |
| **9. CPU2CPU Zero-Copy (`PodMessage`)** | `PodMessage`, `IceoryxTransmitter`/`Receiver`, `Loan`/`Publish`, embedded & external RouDi | `//cyber/transport:iceoryx_chunk_test`, `//cyber/transport/message:pod_message_test` | `//tests/integration_test:pod_zero_copy_stress_test`, `//tests/perf_test:iceoryx_roudi_lifecycle_test`, `//cyber/tools/cyber_recorder:pod_play_integration_test` | `//tests/perf_test:transport_zero_copy_regression_test` (`//tests:performance_regression`), `benchmark_monitor` 1/4/7 MiB comparison (`zero_copy_copy_count == 0`, `send_failures == 0`) | — | CI gates `copy_count == 0`, `fallback == 0`, 1 MiB POD p50/p95 < Protobuf; see `../reports/orin-performance-baseline.md` (1/4/7 MiB POD p99 `0.36`/`1.22`/`1.79 ms`, 0 loss) |
| **10. GPU2GPU Zero-Copy** | `GpuWriter`/`GpuReader`, `NvSciBufPool`, `NvSciSyncEngine`, `GpuChannelManager`/`Session`, `CUDA_IPC` (x86_64) & `ORIN_UMA` (JetPack Orin) | `//cyber/transport/nvsci:gpu_{channel_manager,channel_session,control_protocol,loaned_message}_test`, `//tests/integration_test:gpu_channel_ipc_session_test` | — (CPU-safe control plane tested in unit) | `//tests/perf_test:gpu_zero_copy_perf_test` (in `hardware`) | `//tests:hardware` (all 9 targets under `--config=cuda`, `CYBER_GPU_IPC_E2E=1`) | 9/9 passing on Jetson Orin (`ORIN_UMA`); **External dep**: `--config=orin` requires proprietary DRIVE OS NvSci SDK (`nvscibuf.h`/`libnvscibuf.so`) |
| **11. Record / Replay & `io_uring`** | `RecordReader`/`Writer`, `RecordViewer`, `cyber_recorder` (`record`/`play`/`info`/`split`/`recover`), `io_uring` streaming | `//cyber/record:record_{file,reader,viewer}_test`, `//cyber/tools/cyber_recorder:*_filter_test`, `policy_resolver_test`, `subscription_selector_test`, `recorder_tools_test` | `//cyber/tools/cyber_recorder:{pod_play,recorder_config,recorder_filter,recorder_pipeline}_integration_test`, `//examples/record_play:record_play{,_tool}_test` | `scripts/release/run_memory_leak_check.sh` (`//examples/cpp:record` + `record_perf_reader --mode=uring_stream`), `manual` `//cyber/record:record_file_integration_test` | — | Zero Valgrind leaks; non-root `seccomp=unconfined` + unlimited memlock for `io_uring` |
| **12. Runtime Metrics & Logging** | `metrics::Registry` (`off`/`basic`/`detailed`), `AsyncLogger` | `//cyber/metrics:metrics_test`, `//cyber/logger:*_test` | `//tests/integration_test:runtime_metrics_test` | `//tests:performance_regression` (`runtime_metrics_compare_test`, `runtime_metrics_{hot_path,pubsub,snapshot}_benchmark_test`) | — | Bounded hot-path overhead across `off`/`basic`/`detailed` modes |
| **13. CLI Tools, PyCyber, Delivery & CI** | `cyber_{channel,node,service,monitor,diag,launch}`, `pycyber`, `//:core_deb` (`amd64`/`arm64`), `docker/enter_container.sh`, release/container tooling | `//cyber/tools/cyber_{channel,diag,monitor,node,service}:*_test`, `//cyber/python/pycyber:bootstrap_test`, `//docker:enter_container_test`, `//runtime:*`, `//scripts/{lint,release,testing}:*`, `//tests/e2e:harness_test` | `//cyber/tools/cyber_launch:cyber_launch_test`, `//cyber/python/cyber_py3/test:*_test`, `//examples/pycyber:examples_smoke_test`, `//examples/tests:{native_runtime,runtime_smoke}_test`, `//tests/integration_test:cyber_tools_discovery_test` | `manual` `//examples/tests:{native,runtime}_delivery_test` (verifies `dpkg-deb` arch matches host), `container_test.py e2e` | — | Cross-arch `x86_64` + `aarch64` parity verified (`wheelos-core_1.0.6_arm64.deb` `dpkg -i` verified) |

## Dynamic Test Maintenance & Next SOTA TDD Priorities

When iterating toward SOTA industrial middleware, drive each priority with
`.agents/skills/tdd/SKILL.md` (`Red -> Green -> Refactor -> Prune`) and update
the table above in the same PR:

1. **Phase 3 QoS Contract & Observability**: TDD `CheckQosCompatibility`,
   incompatible-QoS callbacks/metrics, and middleware-owned `deadline` /
   `liveliness` / `lifespan` across INTRA, SHM, Iceoryx, and RTPS.
2. **Phase 4 Multi-Sensor Time Sync**: TDD `TimeWindowSync` nearest-in-window
   alignment with bounded wait, early emit, and skew/timeout drop metrics.
3. **Parameter Validation & Component Health**: TDD `ParameterServer::OnChange`
   + atomic validation rejection and minimal component health transitions.
4. **Continuous Pruning**: whenever a feature is deprecated or a slower test is
   subsumed by a sharper contract test, remove the redundant target from its
   `BUILD` file and `tests/BUILD`, and re-verify `check_test_layers.py`.
