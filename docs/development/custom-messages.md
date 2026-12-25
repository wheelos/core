# Custom messages

WheelOS channels, services, and record files are typed at the application
level. Customer applications normally define their own protobuf schemas rather
than importing schemas from the repository tests.

## Define the schema

Create `command.proto` in your application's Bazel package. The examples below
assume it is named `command.proto`; keep that file name stable because Bazel
and `protoc` derive generated module names from it:

```protobuf
syntax = "proto2";

package robot.control;

message Command {
  optional uint64 sequence = 1;
  optional double steering_angle = 2;
  optional double acceleration = 3;
}
```

Keep the package and file name stable after deployment. The fully qualified
message name is stored in record files and used when matching message types.
Changing field names or numbers can make existing records harder to interpret
or incompatible with older readers.

## Generate C++ and Python bindings with Bazel

Declare the schema once and expose language-specific targets. This pattern is
used by the repository's own examples:

```python
load(
    "@com_google_protobuf//bazel:proto_library.bzl",
    "proto_library",
)
load(
    "@com_google_protobuf//bazel:cc_proto_library.bzl",
    "cc_proto_library",
)
load(
    "@com_google_protobuf//bazel:py_proto_library.bzl",
    "py_proto_library",
)

proto_library(
    name = "command_proto",
    srcs = ["command.proto"],
)

cc_proto_library(
    name = "command_cc_proto",
    deps = [":command_proto"],
)

py_proto_library(
    name = "command_py_pb2",
    deps = [":command_proto"],
)
```

When consuming Core as a Bazel module, declare protobuf directly so the schema
does not depend on another project's transitive dependencies:

```python
bazel_dep(
    name = "protobuf",
    version = "36.2",
    repo_name = "com_google_protobuf",
)
bazel_dep(name = "rules_cc", version = "0.2.26")
bazel_dep(name = "rules_python", version = "2.4.1")
```

Then connect the generated target to an application:

```python
load("@rules_cc//cc:defs.bzl", "cc_binary")
load("@rules_python//python:defs.bzl", "py_binary")

cc_binary(
    name = "command_client",
    srcs = ["command_client.cc"],
    deps = [
        ":command_cc_proto",
        "@wheelos_core//cyber:cyber",
    ],
)

py_binary(
    name = "command_producer",
    srcs = ["command_producer.py"],
    deps = [
        ":command_py_pb2",
        "@wheelos_core//cyber/python/pycyber:cyber",
    ],
)
```

Use the generated class when creating a communication endpoint:

```cpp
auto writer =
    node->CreateWriter<robot::control::Command>("robot/command");
```

```python
writer = node.create_writer("robot/command", command_pb2.Command)
```

The message type must match on both ends of the channel. A matching channel
name does not convert incompatible protobuf types.

## Generate Python bindings for a wheel application

A standalone `pycyber` wheel cannot import the repository's test protobufs.
Generate your own module with a `protoc` compatible with the protobuf runtime
installed with `pycyber`:

```bash
mkdir -p generated
protoc \
  --proto_path=. \
  --python_out=generated \
  command.proto
```

This writes `generated/command_pb2.py`. Make `generated` available as a normal
Python import path in your package or deployment:

```python
import command_pb2
from pycyber import cyber
```

For source-tree examples, `protoc` is supplied by the build environment. For
standalone deployments, manage the compiler and runtime together as part of
the application's build or packaging pipeline.

## Compatibility rules

The current build uses Protobuf 36.2, which generates Python code requiring
`protobuf>=7.36.2,<8`. The `pycyber` wheel declares the same runtime range.
Treat these conditions as one compatibility constraint:

- Do not allow a Python package resolver to upgrade protobuf beyond the range
  declared by `pycyber`.
- Regenerate Python bindings when the protobuf compiler or runtime changes
  outside the tested combination.
- Build C++ and Python applications with compatible schema versions before
  testing cross-language communication.
- Prefer Bazel-generated message targets when both languages are in the same
  Bazel workspace; this keeps their protobuf dependency graph coordinated.

## Read custom messages from record files

`RecordReader.read_messages()` yields the channel, raw payload, type name, and
timestamp. Use the type name to select the matching generated class:

```python
from pycyber import record

reader = record.RecordReader("capture.record")
for channel, data, data_type, timestamp in reader.read_messages():
    if data_type == "robot.control.Command":
        message = command_pb2.Command()
        message.ParseFromString(data)
        print(channel, timestamp, message.sequence)
```

The repository example in `examples/pycyber/record.py` demonstrates writing a
descriptor and reading both protobuf objects and raw bytes.

## Verify the schema

A schema is working end to end when:

1. a publisher and subscriber built from the same schema exchange messages;
2. `cyber_channel echo` displays the expected channel;
3. a record written by the publisher can be listed with
   `cyber_recorder info`;
4. a Python reader parses its payload into the generated class without a
   descriptor error.

## Next steps

- [Create a C++ application](cpp-application.md)
- [Create a Python application](../guides/python/index.md)
- [Public API contract](../reference/api.md)
