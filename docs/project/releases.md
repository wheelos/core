# Releases and verification

Release artifacts are produced from the same runtime model used by source
builds. Before distributing an artifact, verify both the product boundary and
the target environment.

## Artifact types

| Artifact | Contents |
| --- | --- |
| `//:core` | Development runtime with Core tools and CPU examples |
| `//:core_deb` | Tools-only runtime package |
| `runtime_archive` | Relocatable application runtime assembled by an application repository |
| `pycyber` wheel | Python bindings and their runtime dependencies |
| GPU runtime | GPU-enabled product assembled with CUDA support |
| Documentation artifact | MkDocs user guide built with strict validation |
| API reference artifact | Doxygen/Sphinx C++ and Python reference |

The package target is not a substitute for an application product. Products
add their own component modules, configuration, DAG/launch files, and assets
through `runtime_module` and `runtime_product`.

## Release workflow

Use [release qualification](../validation/release-qualification.md) for:

- the mandatory validation gates;
- container-based clean builds;
- artifact checks;
- downstream SDK verification;
- release-script ownership and prerequisites.

Use the [validation overview](../validation/index.md) for performance,
stability, leak, and clean-container test procedures.

The Documentation workflow builds the user guide and generated API reference
from the same commit and uploads separate artifacts. Publish both artifacts
for a release so customer workflows and code-level signatures remain aligned.

Official prerequisites requiring Git and the test toolchain belong in the test
container rather than the non-root development container.

## Compatibility and migration

Platform and dependency commitments are collected in the
[compatibility matrix](../reference/compatibility.md). A release that changes
a supported public target, runtime layout, CLI behavior, message schema, or
Python compatibility must include a migration note in the release change
record.

Historical documentation should match its release tag. Avoid silently
changing an old release page to describe current `main` behavior.
