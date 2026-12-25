# Develop a component

This walkthrough creates a timer component in the Core checkout. It runs in a
single process and prints a message once a second; no publisher or device is
required. Enter the [Core Ubuntu container](build-from-source.md)
first.

## What goes where

`cc_binary` compiles the component into a shared library. A DAG names that
library and the registered component class. `runtime_module` declares module
inputs, and `runtime_product` assembles the application directory. A Launch file
is optional for this single-DAG example.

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
`mainboard` resolves `"libhello_component.so"` under the runtime's
`lib/` directory. Component library filenames should be unique in a product.

Create `hello_component/BUILD`:

```starlark
load("@rules_cc//cc:defs.bzl", "cc_binary")
load("@wheelos_core//runtime:runtime.bzl", "runtime_module", "runtime_product")

cc_binary(
    name = "libhello_component.so",
    srcs = ["hello_component.cc"],
    linkshared = True,
    linkstatic = False,
    deps = ["@wheelos_core//cyber"],
)

runtime_module(
    name = "hello",
    components = [":libhello_component.so"],
    dags = [":hello.dag"],
)

runtime_product(
    name = "robot",
    modules = [":hello"],
)
```

Business modules normally export `runtime_module` only and let the application
repository assemble `runtime_product`. Downstream repositories load rules from
their configured Core Bzlmod repository name.

## Build and run

From the Core checkout inside the container:

```bash
bazel build //hello_component:robot
source bazel-bin/hello_component/robot/bin/setup.bash
mainboard -d dag/hello/hello.dag
```

Look for repeated `Hello from Core!` messages, then stop with Ctrl+C.
An installed runtime uses the same commands after sourcing its own
`bin/setup.bash`.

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

For message-triggered components, use `Component<T...>` and the `components`
section of the DAG instead of `timer_components`. The reader count and order
must match the component's input types. The existing
[common component example](https://github.com/wheelos/core/blob/main/examples/components/common_component_example/README.md)
requires both example writers to publish before `Proc()` runs.

## Troubleshooting

- If the library cannot be loaded, check the `components` label and `module_library`
  name. Compiling a `.so` alone does not place it in a runtime.
- If the class cannot be created, check that `class_name` exactly matches the
  registered class.
- Without `runtime_module`, a compiled library is not automatically contributed
  to a runtime. The application repository controls which module declarations
  are selected by `runtime_product`.
- Pass a DAG or Launch path directly to `mainboard` or `cyber_launch`.

See the [runtime assembly reference](../reference/runtime-composition.md) for
all module and product fields, resource ownership, and multi-module products.
