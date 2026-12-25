# Contributing to the documentation

Documentation is part of the user-facing contract. Keep it concise,
task-oriented, executable, and aligned with the source and tests.

## Information architecture

Top-level navigation follows user goals:

| Section | Responsibility |
| --- | --- |
| Start | First verified success and runtime choices |
| Concepts | Mental model and boundaries |
| Examples | Ordered, runnable scenarios |
| Guides | One task: applications, tools, Python, operations |
| Validation | Performance, stability, leaks, and release evidence |
| Development | Source builds, downstream APIs, components, runtime products |
| Reference | Contracts, compatibility, layout, and generated API lookup |
| Project | Architecture, contribution, release, governance |

Keep pages at the level where the maintenance owner works. Do not mirror the
`cyber/` implementation tree in customer navigation.

Canonical ownership:

- `guides/python/` owns Python application workflows.
- `development/` owns source builds, SDK integration, messages, components,
  and runtime packaging.
- `validation/` owns performance, stability, leak, and qualification evidence.
- `reference/` owns stable contracts and lookup; it does not contain tutorials.
- `project/` owns contributor workflow and release administration.

When a previous URL is useful, keep a short redirect page and exclude it from
navigation. Do not maintain two full copies of the same procedure.

## Page types

- **Getting started:** one shortest path to a verified result.
- **How-to guide:** steps for one concrete task.
- **Explanation:** concepts, boundaries, and trade-offs.
- **Validation:** controlled experiment, acceptance rules, evidence, and limits.
- **Reference:** commands, layout, compatibility, and API contracts.

Do not mix all four page types into one document.

## Required content

Every operational page must identify:

1. the artifact or runtime mode it uses;
2. prerequisites and execution location;
3. the commands or source entry point;
4. the observable success condition;
5. how to stop or clean up;
6. the next useful page.

Commands should use repository targets and public interfaces. A command block
must explain whether it runs on the host, inside the development container,
in an active runtime, or in a downstream project.

## Source of truth

- Build behavior comes from `BUILD` and `MODULE.bazel`.
- Runtime layout and lookup come from `runtime/README.md` and
  `runtime/runtime.bzl`.
- Public dependencies come from
  [the API contract](../reference/api.md).
- Runnable example behavior comes from `examples/` source, BUILD, and smoke
  tests; `docs/examples/` owns the customer-facing procedure.
- C++ and Python signatures belong in generated API documentation.

Prefer links over copied signatures. Do not document internal implementation
targets as supported integrations.

## Review checklist

- A new user can identify the correct product and prerequisites.
- Every new command or target exists in the current source.
- The page distinguishes `//:core`, `//:core_deb`, Python wheels, and GPU
  runtimes when the distinction matters.
- Success and failure are observable.
- Existing pages are linked instead of duplicating a complete procedure.
- Relative links and anchors are valid.
- Compatibility claims describe tested or implemented boundaries only.

Build the site in strict mode from the repository root:

```bash
python3 -m pip install -r requirements-docs.txt
python3 -m mkdocs build --strict --clean
```

The build writes generated HTML to `site/`, which is ignored by Git.

For changes under `docs/doxy-docs/`, also build the generated reference:

```bash
cd docs/doxy-docs
make html
```

The Documentation workflow builds both deliverables and uploads separate
artifacts. API source, task guides, and public target names must change in the
same pull request.
