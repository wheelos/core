# Stability and memory-leak testing

Stability testing detects failures that bounded correctness and performance
checks cannot: packet loss or corruption over time, stalled progress, crashes,
resource growth, and memory leaks.

## Release acceptance

Use the single authoritative
[release qualification workflow](release-qualification.md) for complete
release acceptance. The direct commands below are for diagnosis and focused
investigation; their output is not a substitute for a missing qualification
stage.

## Two-hour pub/sub run

The stability workload publishes at 200 Hz with a 1024-byte payload for
7200 seconds. It checks both delivery reliability and payload integrity.

Inside the Ubuntu 22.04 test container:

```bash
set -euo pipefail
mkdir -p artifacts/validation/stability

bazel build --config=ci \
  //:core \
  //tests/perf_test:benchmark_monitor
source "$(bazel cquery --config=ci //:core --output=files)/bin/setup.bash"

timeout --foreground --kill-after=30s 7500s \
  bazel-bin/tests/perf_test/benchmark_monitor \
  --output_json="$PWD/artifacts/validation/stability/long-run.json" \
  --enable_long_run=true \
  --long_run_seconds=7200 \
  --long_run_frequency_hz=200 \
  --long_run_payload_bytes=1024 \
  --run_comparison_bandwidth_search=false \
  --run_frequency_sweep=false \
  --run_bandwidth_sweep=false \
  --run_subscriber_scaling=false \
  --run_publisher_scaling=false \
  --run_cpu_interference=false \
  2>&1 | tee artifacts/validation/stability/long-run.log
```

The outer timeout prevents an indefinitely stalled process from appearing
healthy. It is longer than the 7200-second measurement to allow discovery,
warmup, cooldown, and result finalization. The two-hour value remains the
release stability duration; a shorter run is diagnostic and must be reported
as such.

Success requires:

1. the process exits with status `0`;
2. `long-run.json` contains the `long_run` scenario;
3. that result has `success: true`;
4. `reliability.total_loss` is `0`;
5. the log does not contain a timeout, crash, OOM kill, or stalled progress
   message.

Inspect the result directly:

```python
import json

report = json.load(
    open("artifacts/validation/stability/long-run.json")
)
long_runs = [
    result for result in report["results"]
    if result["scenario"] == "long_run"
]

assert len(long_runs) == 1, "expected one long-run result"
assert long_runs[0]["success"]
assert long_runs[0]["reliability"]["total_loss"] == 0
```

Payload validation happens in the benchmark receive path. A discovery or
environment failure is a failed run, not a reason to rerun until a pass without
preserving both reports.

## Resource observations

While the long run is active, sample the process without restarting or
changing its workload:

```bash
pid="$(pgrep -n benchmark_monitor)"
grep -E 'VmRSS|VmHWM|Threads' "/proc/$pid/status"
```

Capture observations at startup, 15 minutes, one hour, and completion. A
monotonic unexplained RSS increase, thread growth, crash, OOM kill, or stalled
packet counter is a stability failure. RSS is an observation, not proof of a
leak; use Valgrind for attribution.

## Memory-leak checks

Valgrind uses the repository suppression file and fails on definite, indirect,
or possible leaks. A clean run must not rely on disabling those categories.

### Bounded runtime matrix

```bash
bash scripts/release/run_cyber_memory_leak_matrix.sh \
  --outdir artifacts/validation/memory-leak/matrix
```

The matrix builds and checks:

- `//tests/integration_test:examples_integration_test`
- `//tests/integration_test:examples_stress_test`
- `//cyber/parameter:parameter_client_test`
- `//cyber/parameter:parameter_server_test`
- `//cyber/parameter:parameter_test`

The command fails if any target exits non-zero or Valgrind reports a supported
error category. Each target has a process log, Valgrind log, and summary.

### Bounded record-operation check

The default check exercises a record write path:

```bash
bash scripts/release/run_memory_leak_check.sh \
  --outdir artifacts/validation/memory-leak/record-write
```

For a real record reader, use a non-empty fixture on local storage and bound
the processed data:

```bash
bash scripts/release/run_memory_leak_check.sh \
  --record-file /absolute/path/to/fixture.record \
  --mode uring_stream \
  --max-chunks 1 \
  --outdir artifacts/validation/memory-leak/record-read
```

Supported record-reader modes are `baseline`, `uring`, `uring_stream`, and
`uring_hysteresis`.

## Required artifacts

Keep one timestamped evidence directory containing:

```text
validation/
├── performance/
│   ├── baseline.json
│   ├── summary.md
│   ├── benchmark.log
│   └── metadata.txt
├── stability/
│   ├── long-run.json
│   └── long-run.log
└── memory-leak/
    ├── matrix/
    └── record-*/
```

Record the exact commands, Git commit, container image digest, CPU, memory,
kernel, transport, fixture path and filesystem, resource limits, and any
environmental failure. Build, performance, long-run delivery, payload
integrity, and leak results are separate rows in the report.

Never report stability as passed when the two-hour run or either applicable
memory-leak gate was skipped. Mark each gate `passed`, `failed`, or
`not evaluated`.

## Source references

- [Release qualification](https://github.com/wheelos/core/blob/main/scripts/testing/qualify_release.py)
- [Long-run container stage](https://github.com/wheelos/core/blob/main/scripts/testing/container_stage.sh)
- [Memory-leak matrix](https://github.com/wheelos/core/blob/main/scripts/release/run_cyber_memory_leak_matrix.sh)
- [Record memory-leak check](https://github.com/wheelos/core/blob/main/scripts/release/run_memory_leak_check.sh)

## Next

- [Performance testing](performance.md)
- [Testing and validation overview](index.md)
- [Release qualification](release-qualification.md)
- [Compatibility](../reference/compatibility.md)
