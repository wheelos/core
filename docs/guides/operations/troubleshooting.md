# Troubleshooting

## `cyber_launch` or `mainboard` is not found

Load the runtime environment before running the native tools:

```bash
source /opt/wheelos/core/bin/setup.bash
```

If you are running from a source checkout, build the runtime and source its setup:

```bash
bazel build //:core
source bazel-bin/core/bin/setup.bash   # automatic in dev container interactive shells
```

## Bazel build dependencies are missing

For source builds, enter the Core Ubuntu container as described in
[build-from-source guide](../../development/build-from-source.md). If a tool is
missing inside the container, check the container image and build output
before changing host dependencies.

## Example build fails

Build the single development runtime first:

```bash
bazel build //:core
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

- [Installation guide](../../getting-started/installation.md)
- [Quick start](../../getting-started/quickstart.md)
