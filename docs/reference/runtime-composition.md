# Runtime modules and products

`cc_binary` compiles a component or executable. A DAG selects components and
their inputs; a Launch file selects processes and DAGs. `runtime_module`
declares what one module contributes, while `runtime_product` selects modules
and assembles one relocatable runtime. Neither declaration starts a process.

For a complete runnable first component, start with
[component development](../guides/component-development.md). The existing
[examples BUILD](../../examples/BUILD) composes separate C++ sub-example
modules and Python into one CPU product and keeps the GPU product separate.

## `runtime_module`

Load `runtime_module` from `//runtime:runtime.bzl` inside Core, or from the
configured Core repository in a downstream workspace. `name` is required and is
used directly as the module's runtime namespace; the contribution fields default
to empty.

| Field | Meaning |
| --- | --- |
| `name` | Bazel target name and runtime namespace, such as `hello`; one safe path segment and unique within a product. |
| `components` | Labels of component libraries. Their outputs go under `lib/components/<name>/`; declared runfiles and shared-library dependencies are collected. Explicit empty targets fail analysis. A DAG still selects what to load. |
| `executables` | Executable targets, such as tools or Python launchers. They go under `bin/modules/<name>/` with runtime wrappers and declared runfiles. They are not started automatically. |
| `confs` | Configuration file targets placed under `conf/<name>/` by basename. |
| `dags` | DAG file targets placed under `dag/<name>/` by basename. |
| `launches` | Launch file targets placed under `launch/<name>/` by basename. |
| `files` | Explicit mapping of labels to runtime-relative destinations for nested subtrees, renames, or other module-owned assets. |
| `resources` | `runtime_resources` targets containing classified multi-directory resource trees for this module. |

The standard Bazel attributes `visibility`, `testonly`, and `tags` also apply.
Private attributes such as `_empty_file` are implementation details.

For most modules, `confs`, `dags`, and `launches` avoid repeating paths or
filenames. Use `files` when preserving subdirectories or renaming targets:

```starlark
files = {
    ":hello_tree": "conf/hello/profiles/",
    ":custom.yaml": "conf/hello/renamed.yaml",
}
```

For `files`, an exact destination requires one output file; a destination ending
in `/` retains each ordinary output's basename. Directory artifacts preserve
their subtrees.

Module-owned destinations include `conf/<module>/`, `dag/<module>/`,
`launch/<module>/`, `share/<module>/`, `lib/components/<module>/`,
`bin/modules/<module>/`, `assets/<module>/`, and `assets/models/<module>/`.
The shared Cyber configuration belongs to the product layout, not a module.
Unsafe paths and conflicting destinations fail.

### `runtime_resources`

This separate rule classifies explicitly declared `files` by recognized source
path segments such as `conf`, `dag`, `launch`, `models`, `assets`, `tools`,
and `share`. It retains the path after the recognized segment within the
module namespace; unclassified files become assets. Its `module_name` must
match the owning `runtime_module`'s `name`. Optional `namespace` defaults to
`module_name` and must equal it or be beneath it. `legacy_models` currently
defaults to `True`, adding a `models/` compatibility copy as well as
`assets/models/`; new modules can set it to `False`. Classification does not
replace declaring the actual inputs.

## `runtime_product`

Load `runtime_product` from `//runtime:product.bzl` inside Core, or from the
configured Core repository downstream.

| Field | Meaning |
| --- | --- |
| `name` | Required Bazel target name and prefix for generated targets. |
| `modules` | Required list of `runtime_module` targets; an empty list creates a Core tools-only product. |
| `files` | Product-owned label-to-destination mappings, such as product-wide Launch and configuration. Exact matching `conf/`, `dag/`, or `launch/` module files can be overridden. Reserved Core destinations and other conflicts are not silently replaced. |
| `default_dag` | Optional runtime-relative default DAG key. |
| `default_launch` | Optional runtime-relative default Launch key. It is mutually exclusive with `default_dag`. With neither default, pass `--dag` or `--launch` when running. |
| `cyber_conf` | Optional replacement for Core's shared Cyber configuration file group. Omitting it uses Core's default; a replacement must provide the necessary configuration files, including `cyber.pb.conf`. |
| `required_assets` | Asset-root-relative keys mapped to reviewed SHA-256 digests. Files must exist and match before mainboard starts. This does not download assets. |
| `required_configs` | Keys required in explicitly configured external `WHEELOS_CONFIG_ROOT` directories; a runtime-bundled default cannot satisfy this requirement. |
| `package_file_name` | Optional tar.gz name; defaults to `<name>.tar.gz`. |
| `visibility` | Optional Bazel visibility, applied to all generated targets. |
| `testonly` | Defaults to `False`; marks the generated targets as test-only. |
| `tags` | Defaults to `[]`; applied to the generated targets. |

For `name = "runtime"`, the macro declares `:runtime` (runtime tree),
`:runtime_run`, `:runtime_files` (via `runtime_package_files`, package inputs),
`:runtime_package` (tar.gz), and `:runtime_install`. Bazel executes the
requested target and its dependencies; it does not automatically run, package,
or install the product. The installed and extracted tree uses the same layout as
the source-built runtime.

Each product gets one Core tool set and shared configuration, plus its selected
module contributions. Compose modules rather than nesting products. A module
may contain multiple components, and a product may use multiple processes.
Multiple processes still need coordinated Cyber configuration, domain, and
transport settings.

## Required deployment inputs

`required_assets` keys are relative to `WHEELOS_ASSET_ROOT`, which defaults to
`<runtime>/assets`. For example, `models/hello/model.onnx` selects
`<runtime>/assets/models/hello/model.onnx` by default. `required_configs` keys
are relative to the ordered external directories in `WHEELOS_CONFIG_ROOT`.
The product records these requirements during assembly; the final mainboard
environment is checked before starting. Launch uses that check for mainboard
children, while ordinary module executables, recorder, and monitor do not
automatically enforce it.

For overlay precedence, detailed runtime layout, relocation, and cross-product
constraints, see the [runtime contract](../../runtime/README.md).
