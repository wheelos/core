# Python messages

Python channel and service endpoints take generated protobuf classes, not
message instances or dictionaries.

## Generate a message module

Create an application-owned schema, for example `customer.proto`:

```protobuf
syntax = "proto3";

package customer;

message Chatter {
  string content = 1;
  uint64 seq = 2;
}
```

Generate it with a `protoc` release compatible with the installed `protobuf`
package:

```bash
protoc -I . --python_out=. customer.proto
```

Pass the generated class when creating an endpoint:

```python
from customer_pb2 import Chatter

writer = node.create_writer("/customer/chatter", Chatter)
reader = node.create_reader("/customer/chatter", Chatter, callback)
```

The endpoint serializes an instance before publishing and deserializes bytes
before invoking a typed reader callback. Writer, reader, client, and service
creation automatically register the message descriptor.

All communicating processes must agree on the protobuf package, type name,
field numbers, and field types. A matching channel or service name does not
convert an incompatible message.

## Python package boundary

Repository examples import test schemas such as
`cyber.proto.unit_test_pb2`. Those modules are not included in the `pycyber`
wheel. A deployed Python application must generate, package, and import its
own message modules.

The wheel declares `protobuf>=7.36.2,<8`. Keep the protobuf compiler, generated
Python code, and runtime on compatible versions.

For Bazel code generation, C++/Python interoperability, and record parsing
details, use the canonical [custom messages guide](../../development/custom-messages.md)
instead of maintaining a second cross-language recipe here.

## Raw payloads

Use `node.create_rawdata_reader(channel, callback)` only when the application
is intentionally consuming encoded bytes. Raw readers do not replace schema
compatibility between typed endpoints.

Record files store the type name and protobuf descriptor. Use
`RecordReader.get_protodesc(channel)` when a generic consumer needs to
reconstruct an unknown message type.

## Next

- [Write an application](write-an-application.md)
- [Read and write record files](record-files.md)
- [Custom messages for C++, Python, and Bazel](../../development/custom-messages.md)
- [Public API contract](../../reference/api.md#supported-public-surface)
