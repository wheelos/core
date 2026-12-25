# Create a C++ application

This tutorial creates a separate Bazel project with its own protobuf message,
publisher, and subscriber. The two processes exchange messages through a
WheelOS channel. It uses only public targets from `wheelos_core`.

## Result

When you finish:

- your project builds without modifying the Core checkout;
- the publisher and subscriber share an application-defined message type;
- the subscriber prints messages written by the publisher;
- the project can be moved to a larger runtime using the same public API.

## 1. Create the project

Create the following directory next to the Core checkout:

```text
hello_wheelos/
├── .bazelversion
├── .bazelrc
├── MODULE.bazel
├── BUILD.bazel
└── app/
    ├── hello.proto
    ├── listener.cc
    ├── talker.cc
    └── BUILD.bazel
```

Create `.bazelversion`:

```text
8.8.1
```

Create `.bazelrc` to select the C++ standard, Core registries, and the Bazel
configuration expected by WheelOS:

```text
common --cxxopt=-std=c++17
common --registry=https://bcr.wheelos.cn/
common --registry=https://bcr.bazel.build/
```

Create `MODULE.bazel`:

```python
module(name = "hello_wheelos", version = "0.0.0")

bazel_dep(name = "wheelos_core", version = "1.0.6")
bazel_dep(name = "rules_cc", version = "0.2.26")
bazel_dep(name = "rules_proto", version = "7.1.0")
bazel_dep(
    name = "protobuf",
    version = "36.2",
    repo_name = "com_google_protobuf",
)
```

The direct protobuf dependency lets the project compile its own messages
without reaching into Core's implementation dependencies.

## 2. Define the message

Create `app/hello.proto`:

```protobuf
syntax = "proto2";

package hello;

message Ping {
  optional uint64 sequence = 1;
  optional string message = 2;
}
```

Create `app/BUILD.bazel`:

```python
load("@rules_cc//cc:defs.bzl", "cc_binary")
load(
    "@com_google_protobuf//bazel:proto_library.bzl",
    "proto_library",
)
load(
    "@com_google_protobuf//bazel:cc_proto_library.bzl",
    "cc_proto_library",
)

proto_library(
    name = "hello_proto",
    srcs = ["hello.proto"],
)

cc_proto_library(
    name = "hello_cc_proto",
    deps = [":hello_proto"],
)

cc_binary(
    name = "talker",
    srcs = ["talker.cc"],
    data = ["@wheelos_core//cyber:cyber_conf"],
    deps = [
        ":hello_cc_proto",
        "@wheelos_core//cyber:cyber",
    ],
)

cc_binary(
    name = "listener",
    srcs = ["listener.cc"],
    data = ["@wheelos_core//cyber:cyber_conf"],
    deps = [
        ":hello_cc_proto",
        "@wheelos_core//cyber:cyber",
    ],
)
```

## 3. Publish messages

Create `app/talker.cc`:

```cpp
#include <memory>

#include "app/hello.pb.h"
#include "cyber/cyber.h"
#include "cyber/time/rate.h"

int main(int argc, char* argv[]) {
  apollo::cyber::Init(argv[0]);
  auto node = apollo::cyber::CreateNode("hello_talker");
  auto writer = node->CreateWriter<hello::Ping>("hello/ping");
  apollo::cyber::Rate rate(1.0);

  uint64_t sequence = 0;
  while (apollo::cyber::OK()) {
    auto message = std::make_shared<hello::Ping>();
    message->set_sequence(sequence++);
    message->set_message("hello from wheelos_core");
    writer->Write(message);
    AINFO << "sent message " << message->sequence();
    rate.Sleep();
  }

  return 0;
}
```

`CreateWriter` declares the channel name and message type together. Both
processes must use compatible `hello.proto` definitions because the channel
carries serialized protobuf data.

## 4. Subscribe to messages

Create `app/listener.cc`:

```cpp
#include <memory>

#include "app/hello.pb.h"
#include "cyber/cyber.h"

void OnMessage(const std::shared_ptr<hello::Ping>& message) {
  AINFO << "received message " << message->sequence() << ": "
        << message->message();
}

int main(int argc, char* argv[]) {
  apollo::cyber::Init(argv[0]);
  auto node = apollo::cyber::CreateNode("hello_listener");
  auto reader =
      node->CreateReader<hello::Ping>("hello/ping", OnMessage);
  apollo::cyber::WaitForShutdown();
  return 0;
}
```

The reader callback runs while Cyber is running. `WaitForShutdown` keeps the
listener process alive until the runtime signals shutdown.

## 5. Build and run

From the `hello_wheelos` directory, build both programs using the local Core
checkout:

```bash
bazel build \
  --override_module=wheelos_core=/path/to/core \
  //app:talker \
  //app:listener
```

Start the listener:

```bash
bazel run \
  --override_module=wheelos_core=/path/to/core \
  //app:listener
```

In a second terminal, start the publisher:

```bash
bazel run \
  --override_module=wheelos_core=/path/to/core \
  //app:talker
```

The talker logs `sent message N` once per second. The listener logs
`received message N: hello from wheelos_core`. Stop both with Ctrl+C.

Once a released Core module is available in the configured registry, omit
`--override_module`; Bazel then resolves the version declared in `MODULE.bazel`.

## Verify the channel

Activate a Core development runtime and inspect the channel from another
terminal:

```bash
source /absolute/path/to/core/bazel-bin/core/bin/setup.bash
cyber_channel list
cyber_channel echo hello/ping
```

`cyber_channel list` should show `hello/ping`, and `cyber_channel echo` should
print messages while the talker is running.

## Common failures

- **The public header is missing:** depend on
  `@wheelos_core//cyber:cyber`. Do not depend on `cyber_core` or a transport
  implementation target.
- **The message cannot be decoded:** build both programs from the same schema
  and compatible protobuf versions. A matching channel name alone is not
  enough.
- **The listener receives nothing:** start the listener first, confirm both
  programs connect to the same runtime environment, and inspect `hello/ping`
  with `cyber_channel`.
- **Bazel resolves the wrong Core version:** add the local
  `--override_module=wheelos_core=/path/to/core` flags during development.

## Next steps

- [Define and generate custom messages](custom-messages.md)
- [Create a loadable component](component-development.md)
- [Package an application runtime](runtime-packaging.md)
