# Raw messages

`RawMessage` transports an application-owned byte sequence without a protobuf
schema. Use it for bridges, pre-encoded data, and diagnostics. Prefer generated
protobuf messages when the application controls both endpoints.

## Scope

`apollo::cyber::message::RawMessage` contains:

| Field | Purpose |
| --- | --- |
| `std::string message` | Opaque payload bytes |
| `uint64_t timestamp` | Local application metadata |

`SerializeToArray()`, `SerializeToString()`, `ParseFromArray()`, and
`ParseFromString()` treat `message` as an identity payload. The `timestamp`
field is not part of those serialization methods, so it is not preserved by
serializing transports. Put any required time or framing inside
`message` itself.

Publish:

```cpp
#include <cstdint>
#include <string>
#include <vector>

#include "cyber/cyber.h"
#include "cyber/message/raw_message.h"

using apollo::cyber::message::RawMessage;

int main(int argc, char** argv) {
  apollo::cyber::Init(argv[0]);
  auto node = apollo::cyber::CreateNode("raw_publisher");
  auto writer = node->CreateWriter<RawMessage>("/example/raw");

  std::vector<uint8_t> bytes{0x01, 0x02, 0x03, 0x04};
  RawMessage message;
  message.message.assign(
      reinterpret_cast<const char*>(bytes.data()), bytes.size());
  writer->Write(message);

  apollo::cyber::Clear();
  return 0;
}
```

Subscribe:

```cpp
#include <memory>

#include "cyber/cyber.h"
#include "cyber/message/raw_message.h"

void OnMessage(
    const std::shared_ptr<apollo::cyber::message::RawMessage>& message) {
  const std::string& payload = message->message;
  // Validate framing, version, and length before decoding.
}

int main(int argc, char** argv) {
  apollo::cyber::Init(argv[0]);
  auto node = apollo::cyber::CreateNode("raw_subscriber");
  auto reader = node->CreateReader<apollo::cyber::message::RawMessage>(
      "/example/raw", OnMessage);
  apollo::cyber::WaitForShutdown();
  apollo::cyber::Clear();
  return 0;
}
```

## Application framing

`RawMessage` adds no schema, version, type identifier, length prefix, or
alignment rules. A production payload should normally include:

1. a magic value or application protocol identifier;
2. a framing version;
3. a payload type and byte order;
4. a payload length;
5. the payload and optional checksum.

Validate the header and length before indexing or casting the payload. Do not
cast an unvalidated byte range to a C++ object; it may violate alignment,
lifetime, and endianness requirements.

`RawMessage::TypeName()` is
`apollo::cyber.message.RawMessage`. All endpoints on that channel must agree
that the bytes belong to the same application protocol.

## Record files

`RecordWriter` has a specialization for `RawMessage`: it records only
`message.message` as the payload. Record timestamps come from the timestamp
argument to `WriteMessage()`, not from `RawMessage::timestamp`.

## Verify

Run the focused tests:

```bash
bazel test --config=ci //cyber/message:raw_message_test
```

For an application test, publish at least two payloads with different length
and content, receive them in another process, and reject invalid headers
before decoding.

## Source references

- [`RawMessage`](https://github.com/wheelos/core/blob/main/cyber/message/raw_message.h)
- [Raw-message tests](https://github.com/wheelos/core/blob/main/cyber/message/raw_message_test.cc)
- [Record writer specialization](https://github.com/wheelos/core/blob/main/cyber/record/record_writer.h)

## Next

- [Custom protobuf messages](custom-messages.md)
- [QoS and reader behavior](../guides/qos-and-reader-behavior.md)
- [Record and replay](../examples/record-play.md)
