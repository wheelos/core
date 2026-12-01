# Component development

This walkthrough creates a timer component in the Core checkout. It runs in a
single process and prints a message once a second; no publisher or device is
required. Enter the [Core Ubuntu container](source-build-and-run.md) first.

## What goes where

`cc_binary` compiles the component into a shared library. A DAG names that
library and the registered component class. `runtime_module` declares the
library and DAG to deliver; `runtime_product` selects modules and an optional
default entry point. A Launch file is optional for this single-DAG example.

## Create the component

Inside the Core checkout, create `hello_component/hello_component.cc`:

```cpp
#include "cyber/common/log.h"
#include "cyber/component/component.h"
#include "cyber/component/timer_component.h"

class HelloComponent : public apollo::cyber::TimerComponent {
 public:
  bool Init() override { return true; }
  bool Proc() override {
    AINFO << "Hello from Core!";
    return true;
  }
};
CYBER_REGISTER_COMPONENT(HelloComponent)
```

Core calls `Init()` once and `Proc()` on each timer event. Registration makes
the class available to the loader; the component does not define `main()`.

Create `hello_component/hello.dag`:

```protobuf
module_config {
  module_library: "libhello_component.so"
  timer_components {
    class_name: "HelloComponent"
    config {
      name: "hello"
      interval: 1000
    }
  }
}
```

`interval` is in milliseconds. The class name must match registration.
`mainboard` resolves `"libhello_component.so"` under `lib/components/*/`
automatically when unique (or use `"hello/libhello_component.so"` to
disambiguate duplicate filenames across modules).

Create `hello_component/BUILD`:

```starlark
load("@rules_cc//cc:defs.bzl", "cc_binary")
load("//runtime:product.bzl", "runtime_product")
load("//runtime:runtime.bzl", "runtime_module")

cc_binary(
    name = "libhello_component.so",
    srcs = ["hello_component.cc"],
    linkshared = True,
    linkstatic = False,
    deps = ["//cyber"],
)

runtime_module(
    name = "hello",
    components = [":libhello_component.so"],
    dags = [":hello.dag"],
)

runtime_product(
    name = "runtime",
    modules = [":hello"],
    default_dag = "dag/hello/hello.dag",
)
```

Here `:hello` is both the Bazel target name and the runtime namespace (`//hello_component`
or `//hello_component:hello`). Business modules normally export `runtime_module`
only and let a product package assemble `runtime_product`; this walkthrough
adds `:runtime` so you can test the component standalone. Downstream
repositories must load rules from their configured Core Bzlmod repository name.

## Build and run

From the Core checkout inside the container:

```bash
# Activate the assembled runtime once (persists across container shells).
use-runtime //hello_component:runtime

# Start the component directly with standard Cyber commands.
mainboard -d dag/hello/hello.dag
```

Look for repeated `Hello from Core!` messages, then stop with Ctrl+C.
Every other terminal opened via `bash docker/enter_container.sh` automatically
inherits the active runtime without re-sourcing `setup.bash`.

For a single-command CI or quick smoke run without activating the shell:

```bash
bazel run --config=ci //hello_component:runtime_run
```

To package or install the same runtime:

```bash
bazel build --config=ci //hello_component:runtime_package
bazel run --config=ci //hello_component:runtime_install -- --destdir=/tmp/hello-runtime
```

The installed runtime can be loaded with
`source /tmp/hello-runtime/bin/setup.bash`, activated inside the container
with `use-runtime --path /tmp/hello-runtime`, or started directly with
`<destination>/bin/run`; installation itself does not start it.

## When to add a Launch file

A Launch file selects one or more processes and their DAGs. For example, an
optional `hello.launch` for the component above is:

```xml
<cyber>
  <module>
    <name>hello</name>
    <dag_conf>dag/hello/hello.dag</dag_conf>
    <process_name>hello</process_name>
  </module>
</cyber>
```

Declare it in `runtime_module` as `launches = [":hello.launch"]` and run it
with:

```bash
cyber_launch start launch/hello/hello.launch
```

To make it the product's default for `bin/run` or `:runtime_run`, replace
`default_dag` with `default_launch = "launch/hello/hello.launch"`; the two
defaults are mutually exclusive.

For message-triggered components, use `Component<T...>` and the `components`
section of the DAG instead of `timer_components`. The reader count and order
must match the component's input types. The existing
[common component example](../../examples/common_component_example/README.md)
requires both example writers to publish before `Proc()` runs.

## Troubleshooting

- If the library cannot be loaded, check the `components` label and `module_library`
  name. If two modules in one product ship the same `.so` filename, qualify it
  in the DAG as `<module>/libname.so`. Compiling a `.so` alone does not put
  it in a runtime.
- If the class cannot be created, check that `class_name` exactly matches the
  registered class.
- Without `runtime_module`, a compiled library is not automatically contributed
  to a product. Without a local `runtime_product`, an existing product can
  still select the module, but no local `:runtime` assembly or delivery targets
  are created by this example.
- If a product has no default entry point, pass a DAG/launch to `mainboard` /
  `cyber_launch` (or `--dag` / `--launch` to `bin/run`). Installing a product
  does not start it.

See the [runtime assembly reference](../reference/runtime-composition.md) for
all module and product fields, resource ownership, and multi-module products.
