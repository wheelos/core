# Package an application runtime

A WheelOS deployment is a relocatable runtime directory. Application modules
contribute executables, shared libraries, configuration, DAGs, Launch files,
and assets; a product selects those modules and includes the Core tools once.

This page is the practical walkthrough. The authoritative rule fields, path
mapping, Bzlmod ownership, and resource lookup rules live in
[runtime composition](../reference/runtime-composition.md).

## Runtime declarations

Two Bazel rules define the boundary:

- `runtime_module` describes files owned by one module.
- `runtime_product` assembles Core tools and selected modules into one runtime.

Neither rule starts a process.

Load both rules from the public Bazel module:

```python
load(
    "@wheelos_core//runtime:runtime.bzl",
    "runtime_module",
    "runtime_product",
)
```

## Declare a module

An application module can contain executable processes, loadable components,
or both:

```python
runtime_module(
    name = "control",
    components = [":libcontroller.so"],
    executables = [":control_tool"],
    confs = glob(["conf/**"]),
    dags = glob(["dag/**"]),
    launches = glob(["launch/**"]),
    assets = glob(["assets/**"]),
)
```

Publish `runtime_module` targets from algorithm repositories. Keep
`runtime_product` in the top-level application repository so one product owner
chooses versions, modules, and product-specific files.

The input-to-directory mapping and exact-destination `files` field are defined
in the [runtime module reference](../reference/runtime-composition.md#runtime_module).

## Assemble a product

The product selects all modules that must be deployed together:

```python
runtime_product(
    name = "robot",
    modules = [
        ":control",
        "@perception//:perception",
        "@localization//:localization",
    ],
)
```

Building the target creates a complete runtime directory:

```bash
bazel build //:robot
```

For a target in the `apps/robot` package, Bazel writes the runtime under:

```text
bazel-bin/apps/robot/robot/
├── bin/
├── lib/
├── conf/
├── dag/
├── launch/
└── assets/
```

Activate the produced runtime before starting tools or processes:

```bash
source bazel-bin/apps/robot/robot/bin/setup.bash
cyber_launch start launch/control/control.launch
```

`setup.bash` discovers the runtime root from its own location and sets the
environment required for tools, shared libraries, and Python imports. Runtime
resource lookup is defined in the
[runtime composition reference](../reference/runtime-composition.md#how-runtime-resources-are-loaded).

## Run a component

A component is loaded by `mainboard` from a DAG. Its shared library must be
declared under `components`, and the DAG must name the same library:

```protobuf
module_config {
  module_library: "libcontroller.so"
  components {
    class_name: "ControllerComponent"
    config {
      name: "controller"
      config_file_path: "conf/control/controller.pb.txt"
    }
  }
}
```

Run one DAG directly:

```bash
mainboard -d dag/control/controller.dag
```

Or include it in a Launch file for process orchestration:

```xml
<cyber>
  <module>
    <name>controller</name>
    <dag_conf>dag/control/controller.dag</dag_conf>
    <process_name>controller</process_name>
  </module>
</cyber>
```

```bash
cyber_launch start launch/control/controller.launch
```

The [component development guide](component-development.md) provides
a complete shared-library, DAG, BUILD, and Launch walkthrough.

## Package the directory

The runtime directory can be moved, archived, or installed without changing
resource paths. If the release process needs an archive, create it from the
runtime artifact:

```python
load("@rules_pkg//pkg:tar.bzl", "pkg_tar")
load(
    "@wheelos_core//runtime:runtime.bzl",
    "runtime_archive",
)

runtime_archive(
    name = "robot_archive",
    runtime = ":robot",
)

pkg_tar(
    name = "robot_tar",
    deps = [":robot_archive"],
    extension = "tar.gz",
)
```

Build `//:robot_tar`. After extracting it, source the extracted
`bin/setup.bash`; no path rewriting is required.

Packaging creates files. Starting or restarting processes remains the
responsibility of the deployment environment.

## Development and production are different artifacts

Use the right target for the job:

| Target | Contents | Use |
| --- | --- | --- |
| `//:core` | Core tools and CPU examples | Development and validation |
| `//:core_deb` | Core tools only | Install a tools runtime |
| product `runtime_product` | Core tools plus selected customer modules | Application deployment |

Do not use example launch files to assume that a tools-only package contains
example binaries. A customer product must declare and assemble its own modules.

## Verify relocation

After building or extracting the product, copy it to a different absolute path
and activate that copy:

```bash
source /different/path/to/robot/bin/setup.bash
mainboard -d dag/control/controller.dag
```

The same command should start the component without editing DAG, Launch, or
configuration paths.

## Common failures

- **`mainboard` cannot load the component library:** confirm the library is
  listed in `runtime_module.components` and that `module_library` names it
  correctly.
- **The component class is not found:** verify the registered class name and
  DAG `class_name` match exactly.
- **A configuration or asset file is missing:** preserve the directory below
  `conf/` or `assets/`; relative runtime paths are not relative to the shell's
  working directory.
- **A product includes example binaries accidentally:** assemble the customer
  product from explicit module targets instead of using `//:core`.
- **Commands work in the build tree but fail after copying:** source
  `bin/setup.bash` from the copied runtime and rebuild if an external library
  was not declared as a Bazel dependency.

## Next steps

- [Component development](component-development.md)
- [Runtime composition reference](../reference/runtime-composition.md)
- [Runtime layout](https://github.com/wheelos/core/blob/main/runtime/README.md)
- [Public API contract](../reference/api.md)
