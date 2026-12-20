---
name: review
description: Review code, configuration, and Bazel BUILD changes for reproducible issues, caller behavior, tests, and runtime configuration. Use when reviewing a change or preparing it for submission.
---

# Review

## When

Read this when reviewing code, configuration, or BUILD changes, or preparing a
change for submission.

## Rules / Facts

- Inspect the diff first, then verify behavior through callers, configuration,
  and adjacent tests.
- Check that Bazel targets, dependencies, test coverage, and runtime
  configuration remain synchronized.
- Check constraints such as component arity versus DAG readers, path
  resolution, and topology-name uniqueness.
- Do not treat unverified architecture assumptions as facts; use source,
  configuration, or tests as evidence.
- Report only reproducible or clearly evidenced issues, with location and
  impact.

## Sources

- `.github/copilot-instructions.md`
- `cyber/component/`
- `cyber/mainboard/`
- `cyber/proto/`
- `examples/components/common_component_example/`
- `examples/components/timer_component_example/`
