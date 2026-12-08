# Common issues

## `cyber_launch` or `mainboard` is not found

Load the runtime environment before running the native tools:

```bash
source /opt/wheelos/core/bin/setup.bash
```

If you are running from a source checkout, build a runtime and source its setup:

```bash
bazel build //:robot
source bazel-bin/robot/bin/setup.bash
```

## Bazel build dependencies are missing

For source builds, enter the Core Ubuntu container as described in
[source build and run](../guides/source-build-and-run.md). If a tool is
missing inside the container, check the container image and build output
before changing host dependencies.

## Example build fails

Build the specific product first:

```bash
bazel build --config=ci //:robot
```

## The component does not start or cannot find the shared library

The DAG loads component libraries from the runtime's flat `lib/` directory.
Confirm the runtime environment is active:

```bash
source /path/to/runtime/bin/setup.bash
ls "$WHEELOS_RUNTIME_ROOT/lib"
```

Use unique component library filenames in a product. `module_library` should
match the filename visible under `lib/`, for example
`module_library: "libcommon_component_example.so"`.

## Logger output is missing

Set the log environment before starting the example:

```bash
export GLOG_alsologtostderr=1
```

## Related guides

- [Installation guide](../getting-started/installation.md)
- [Quick start](../getting-started/quickstart.md)
