---
name: testing
description: Choose and run repository Bazel unit, runtime, transport, message, example, and integration tests, including the canonical CI baseline. Use when changing code or tests and validation is needed.
---

# Testing

## When

Read this when changing runtime, transport, message, example, or test code.

## Rules / Facts

- Prefer Bazel targets instead of invoking compilers directly.
- The canonical Ubuntu 22.04 CI build and test entrypoint is
  `bash scripts/release/ubuntu2204_baseline.sh`. It checks the release version
  and Bzlmod lockfile, builds `//cyber` and `//:core_deb`, and runs the
  layered unit and integration test matrix, including
  `//tests/integration_test:core_tool_matrix_tests`.
- To match GitHub Actions when running Python tests locally, use Python 3.10
  and an isolated `PYTHONUSERBASE` with `protobuf==7.36.2`; pass that same
  `PYTHONUSERBASE` to Bazel via `--test_env`. The CI setup is defined in
  `.github/workflows/core-ci.yml`.
- The reproducible entrypoints are
  `python3 scripts/testing/container_test.py unit` and
  `python3 scripts/testing/container_test.py integration`. They use
  `//tests:unit`, `//tests:integration` and `//tests:performance_regression`;
  assign new explicit test rules in `tests/BUILD`.
- Installed-package E2E runs via
  `python3 scripts/testing/container_test.py package`, then
  `python3 scripts/testing/container_test.py e2e`; its runtime container does
  not mount the checkout or Bazel outputs. Full release authorization comes
  from `python3 scripts/testing/qualify_release.py`, not a diagnostic stage.
- `bazel test //...` runs every Bazel test target and is broader than the
  curated CI baseline; use it when a full repository-wide test run is needed.
- For small changes, run targets from the nearest `BUILD` file; message changes
  can use `bazel test //cyber/message/...`.
- After Fast DDS, RTPS, or examples changes, run the durable regression targets:
  `//tests/integration_test:examples_regression_tests`,
  `//cyber/transport/integration_test:rtps_transceiver_test`, and
  `//cyber/transport/rtps:rtps_test`.
- The complete native/Python runtime, transport, record/play, mainboard, and
  command-line tool acceptance matrix is
  `//tests/integration_test:core_tool_matrix_tests`.
- Build `//:core` and source its generated `bin/setup.bash` before running tools.
- If an integration test has a timing-sensitive failure, rerun only the failed
  target once and distinguish an intermittent failure from a regression.
- Iceoryx tests use shared `/tmp` and `/dev/shm` resource names. If local tests
  fail because another user owns stale IPC resources, run them in an
  IPC-isolated container or namespace; do not remove shared host IPC files.

## Example, Integration & Stress Test Principles

- **Layer responsibilities clearly & separate fast from slow**: keep unit/library checks beside the code in `//tests:unit`; runtime-assembled example smoke tests in `//examples/tests:runtime_smoke_test`; Python source-runfile example checks in `//examples/pycyber:examples_smoke_test`; cross-module/cross-process/bounded-burst stress regressions in `//tests/integration_test/...` (`//tests:integration`, targeting `< 5s` per test where possible); long-running stability, leak, and comparative throughput/latency gates in `//tests/perf_test/...` and `manual` release workflows; GPU/delivery checks as `manual` targets.
- **Assert contracts & real behavior, never just liveness or brittle numbers**: do not use timeout-only checks (`run_until_timeout`) as proof of functionality. Pub/sub, RPC, parameter, record, component, and timer tests must assert actual message delivery, response content, counts, embedded-`\0` integrity, or state transitions. In CI stress tests, assert bounded completion, zero loss/duplication/mismatch, and resource reclamation instead of brittle absolute latency or throughput thresholds.
- **Fail loudly with non-zero exit codes**: examples and CLI tools must check open/read/write/get/set results and return non-zero on error or missing arguments. Long-running processes must handle `SIGINT` cleanly and exit with status `0`.
- **Isolate every run**: use per-process/per-test `CYBER_DOMAIN_ID`, private `CYBER_ICEORYX_ROUDI_LOCK` inside the temp dir when testing Iceoryx, isolated DDS port namespaces for cross-process churn, and temporary output paths (`TEST_TMPDIR` or `TemporaryDirectory`). Never write fixed artifacts into the repo or cwd.
- **Synchronize with events/gates, not blind sleeps or busy-spins**: gate discovery with warmup messages, wait on conditions with short-interval polling (`WaitFor`) or condition variables instead of fixed `sleep_for` or busy `yield()` loops, and never throttle producers with artificial `sleep` inside burst stress tests. Reuse generated fixtures where possible (for example, feed a record written by one step directly into dump/translate/info checks).
- **Cover autonomous-driving failure modes**: validate large-payload `PodMessage`/Iceoryx multi-reader fanout, slow-consumer `DROP` handling and slot reclamation, cross-process lifecycle/restart/reconnection, mixed transport & QoS behavior, and runtime metrics consistency.
- **Keep directory boundaries clean & guard against orphans**: organize `examples/` by concern (`proto/`, `cpp/`, `components/`, `zero_copy/`, `record_play/`, `gpu/`, `pycyber/`, `tests/`); avoid duplicate launch/product definitions or duplicate `BUILD` targets; keep `examples/record_play/` focused on record playback/conversion examples and tools; run `python3 scripts/testing/check_test_layers.py` to block unclassified targets and orphan `*_test.{cc,py}` files.
- **Handle Bazel runfiles symlinks explicitly**: when running against a `//:core` runfiles projection inside `linux-sandbox`, materialize config/runtime files while keeping `bin/python_examples` symlinks intact so `ResourceManager`, `mainboard`, and hermetic Python venvs all resolve cleanly.

### TDD Workflow for Middleware Defects & Performance

1. **Write a minimal failing probe first**: encode the suspected functional bug, race, backpressure limit, or latency bottleneck as a fast (`< 5s`), isolated test in `tests/integration_test/`.
2. **Record the baseline symptom**: capture exact failure messages, memory/pool logs, and per-test timings before changing runtime code.
3. **Fix the root cause minimally**: address the underlying contract/lifecycle/sync bug without adding compatibility shims or loosening assertions.
4. **Re-run and compare**: verify the probe passes cleanly, compare before/after durations and resource usage, run `python3 scripts/testing/check_test_layers.py`, and iterate until all principles are satisfied.

## GPU zero-copy

- CPU-safe ownership/session checks:
  `//cyber/transport/nvsci:gpu_channel_manager_test`,
  `//cyber/transport/nvsci:gpu_channel_session_test`, and
  `//tests/integration_test:gpu_channel_ipc_session_test`.
- On a CUDA host, use `--config=cuda` for
  `//cyber/gpu:gpu_writer_reader_test`,
  `//tests/integration_test:gpu_writer_reader_ipc_test`,
  `//examples/gpu:gpu_classifier_kernel_test`, and
  `//tests/perf_test:gpu_zero_copy_perf_test`. Set
  `--test_env=CYBER_GPU_IPC_E2E=1` to enable the cross-process RTPS/CUDA IPC
  case; without it that test skips. These CUDA targets are
  `requires_cuda()`-gated so default CPU builds do not require a CUDA toolkit.
- GPU writer tests need a writable, user-private `XDG_RUNTIME_DIR` (or
  `HOME` fallback). For Bazel tests, create a private subdirectory under
  `TEST_TMPDIR`; the manager test does this itself. A cross-container writer
  reservation works only when both processes share the same lock directory.
- Treat the zero-copy performance target as a short regression/stress check,
  not as the two-hour stability or comparative SOTA acceptance gate.

## Sources

- `scripts/build.sh`
- `.github/copilot-instructions.md`
- `tests/integration_test/`
- `cyber/transport/nvsci/BUILD`
- `cyber/transport/nvsci/gpu_channel_manager_test.cc`
- `cyber/transport/nvsci/gpu_writer_reader_test.cc`
- The nearest `BUILD` file for each target
