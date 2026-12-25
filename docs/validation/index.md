# Testing and validation

Validation answers specific questions about build, correctness, performance,
and runtime stability. A short smoke test, a benchmark, a two-hour soak, and a
memory-leak check are different gates; none substitutes for another.

## Choose the right check

| Question | Check | Start here |
| --- | --- | --- |
| Does the development runtime work? | Smoke and repository examples | [Quick start](../getting-started/quickstart.md) |
| Did a change regress short deterministic checks? | `//tests:performance_regression` | [Performance testing](performance.md#short-regression-check) |
| What are throughput, latency, zero-copy, and loss characteristics? | Performance baseline | [Performance testing](performance.md) |
| Does a continuous pub/sub workload remain correct and stable? | Two-hour long run | [Stability testing](stability.md#two-hour-pubsub-run) |
| Does a bounded workload leak memory? | Valgrind matrix and record-reader check | [Stability testing](stability.md#memory-leak-checks) |
| Is a release candidate qualified? | Complete release qualification | [Release qualification](release-qualification.md#mandatory-release-qualification) |

## Diagnostic runs and acceptance runs

Use the Ubuntu 22.04 test container for local diagnosis, debugging, and
development:

```bash
docker pull registry.cn-hangzhou.aliyuncs.com/wheelos/core:test-x86_64-22.04-cpu
CORE_MODE=test bash docker/enter_container.sh
```

The test image supplies Git, Valgrind, Bazel, and the C++/Python dependencies.
A diagnostic run can reuse host build or benchmark caches. Its output is useful
for finding problems, but it is not a reproducible release claim.

For release acceptance, exit the test container and run the isolated
qualification workflow from the host checkout as documented in
[Release qualification](release-qualification.md). It runs the required
correctness, packaging, installed-runtime, performance, stability, and leak
gates and binds their results to the source commit and candidate hashes.

## Measurement rules

- Record the source commit, container image and digest, CPU, memory, kernel,
  build mode, transport, process roles, and significant system tuning.
- Compare performance only with measurements from the same hardware,
  container, build mode, and transport configuration.
- Do not invent an absolute throughput or latency threshold after observing a
  result. Use a checked-in baseline or a threshold approved before the run.
- Treat packet loss, payload mismatch, timeout, crash, OOM kill, unexplained
  memory growth, or a Valgrind failure as a failed gate.
- Report skipped, unsupported, quick, and not-evaluated stages explicitly.
  They are not passes.
- Keep the JSON report and raw logs. A process exit code alone does not prove
  that the expected cases ran.

Interpret queueing, drop, ordering, and submission results with
[delivery and shutdown semantics](../reference/delivery-semantics.md); a
successful publish call is not a delivery measurement.

## Next

- [Performance testing](performance.md)
- [Stability and memory-leak testing](stability.md)
- [Topology and transport](../guides/operations/topology-and-transport.md)
- [Compatibility](../reference/compatibility.md)
