---
name: tdd
description: Drive industrial-grade autonomous driving middleware feature development, defect fixes, performance optimization, and dynamic test pruning using contract-first Red-Green-Refactor-Prune TDD against the repository test coverage baseline.
---

# TDD for Industrial Autonomous Driving Middleware

## When

Use this skill whenever adding a middleware feature, fixing a bug/race/crash,
optimizing latency or throughput, refactoring contracts, or removing/deprecating
capabilities in `wheelos/core`.

## Core Workflow: Red -> Green -> Refactor -> Prune

1. **Locate the capability in the baseline**:
   Read `.agents/knowledge/design/ad-middleware-test-baseline.md` to find the
   owning subsystem, existing test targets, and SOTA KPIs before writing code.
2. **Choose the lowest sufficient test layer** (do not duplicate across layers):
   - `//tests:unit` (`< 1s` target): pure algorithms, state machines, wire
     codecs, lock-free queues, coroutine/TLS invariants, QoS compatibility,
     sequence/window trackers, and CLI/script logic.
   - `//tests:integration` (`< 5s` target where practical): real multi-node,
     cross-process, IPC/SHM/Iceoryx/RTPS discovery, backpressure, slow-consumer
     recovery, restart/churn, `mainboard`/`cyber_recorder`/CLI contracts.
   - `//tests:performance_regression` (fast, CI-safe): hot-path latency,
     overhead, zero-copy `copy_count == 0`, and jitter regression checks.
   - `//tests:hardware` (`manual`, `--config=cuda`): GPU2GPU zero-copy
     (`CUDA_IPC` on x86_64 discrete GPU; `ORIN_UMA` on JetPack Jetson Orin;
     DRIVE OS NvSci when target SDK is present).
   - Release soak/leak/comparative gates (`scripts/release/run_performance_baseline.sh`,
     `run_cyber_memory_leak_matrix.sh`, 7200s stability): keep out of the fast
     inner loop; run at milestone/release boundaries.
3. **RED — Write a minimal, high-signal failing test first**:
   - Encode the exact behavioral, concurrency, fault, or performance contract.
   - Verify the test fails **for the expected reason** before editing production
     code.
   - For lock-free, assembly, coroutine, TLS, or ABI paths, always run RED and
     GREEN under `--config=ci` (`-O3`) on the target architecture (`x86_64` and
     `aarch64` where applicable); `-O0` hides compiler hoisting bugs (such as
     `tpidr_el0` caching across cross-thread coroutine yields).
4. **GREEN — Implement the minimal root-cause change**:
   - Fix the underlying contract, ownership, synchronization, or hot-path
     bottleneck.
   - Never add compatibility shims, sleep-based workarounds, or loosened
     assertions to make a red test pass.
5. **REFACTOR & PRUNE — Keep the test suite lean and non-redundant**:
   - **Add** tests when introducing a new contract, failure mode, or SOTA
     metric.
   - **Consolidate or delete** tests when a feature is removed, refactored, or
     strictly subsumed by a sharper/faster contract test.
   - **Forbid bloat**: never add tests that only assert static constants,
     trivial getters/setters, language/protobuf defaults, or duplicate another
     layer's coverage.
   - Run `python3 scripts/testing/check_test_layers.py` to enforce zero
     unclassified targets, zero orphan `*_test.{cc,py}` files, zero intra-layer
     duplicates, zero cross-layer overlaps, and zero `manual` targets leaked
     into CPU layers.
6. **Sync the baseline**:
   Update `.agents/knowledge/design/ad-middleware-test-baseline.md` whenever a
   core feature, target mapping, or SOTA KPI is added, changed, or retired.

## Industrial AD Middleware Rules

- **Contract-first, not mock-everything**: unit-test pure state/protocol logic
  directly, and test real IPC/RTPS/Iceoryx/CUDA paths in integration/hardware
  layers. Over-mocking transport or scheduler hides real race, SHM, and `-O3`
  bugs.
- **Deterministic synchronization**: gate readiness with discovery handshakes,
  pipes, or condition variables (`WaitFor`), never blind `sleep()` or busy
  spins. Isolate `CYBER_DOMAIN_ID`, temporary directories (`TEST_TMPDIR`), and
  private IPC namespaces.
- **Explicit SOTA invariants** (assert quantitatively, not just liveness):
  - **Integrity**: zero payload corruption (including embedded `\0` bytes),
    exact sequence accounting, zero loss/duplication/reordering on release gates.
  - **Zero-copy proof by stage**: verify `zero_copy_copy_count == 0`,
    `fallback_transmit_attempts == 0`, `send_failures == 0` for Iceoryx POD,
    and fence-ordered ownership + quarantine on timeout for GPU channels.
  - **Tail latency & determinism**: track p50/p99/p99.9 under CPU interference
    and scheduling jitter; compare only on matched hardware/isolation.
  - **Memory & lifecycle hygiene**: Valgrind `definitely lost == 0` and
    `indirectly lost == 0` (`scripts/release/run_cyber_memory_leak_matrix.sh`),
    clean `SIGINT` exit (`0`), and flat RSS/thread count in 7200s stability runs.
  - **Cross-architecture parity**: verify `x86_64` and `aarch64` (Jetson Orin)
    builds, packaging (`Architecture: amd64` / `arm64`), and real `dpkg -i`
    installation.

## Quick Verification Commands

```bash
# 1. Governance: zero orphans, duplicates, or cross-layer overlaps
python3 scripts/testing/check_test_layers.py

# 2. Fast inner loop (always include --config=ci for -O3 checks)
bazel test --config=ci --test_output=errors //path/to/pkg:target_test

# 3. Layered CPU regression
bazel test --config=ci --test_output=errors \
  //tests:unit //tests:integration //tests:performance_regression

# 4. GPU hardware suite (x86_64 CUDA IPC or JetPack Orin ORIN_UMA)
bazel test --config=ci --config=cuda --test_env=CYBER_GPU_IPC_E2E=1 \
  --test_output=errors //tests:hardware
```

## Sources

- `.agents/knowledge/design/ad-middleware-test-baseline.md`
- `.agents/knowledge/design/ad-middleware-ros2-gap-design.md`
- `.agents/skills/testing/SKILL.md`
- `scripts/testing/check_test_layers.py`
- `tests/BUILD`
