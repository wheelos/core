# Read and write record files

The `pycyber.record` module reads and creates Cyber record files. It is a
Python API over the same record format used by `cyber_recorder`.

## Inspect a record

Use the native tool when you only need channel metadata or a quick check:

```bash
cyber_recorder info /tmp/example.record
```

Use Python when the record is an input to analysis, conversion, or validation.

## Read messages

`RecordReader` yields `(topic, data, data_type, timestamp)` entries in file
order. Parse `data` with the message class named by `data_type`:

```python
from customer_pb2 import Chatter
from pycyber import record


with record.RecordReader("example.record") as reader:
    for topic, data, data_type, timestamp in reader.read_messages():
        if data_type != Chatter.DESCRIPTOR.full_name:
            continue
        message = Chatter()
        message.ParseFromString(data)
        print(timestamp, topic, message)
```

Useful metadata methods are:

| Method | Result |
| --- | --- |
| `get_channellist()` | Channel names in the file |
| `get_messagenumber(channel)` | Message count for a channel |
| `get_messagetype(channel)` | Full protobuf type name |
| `get_protodesc(channel)` | Encoded protobuf file descriptor |
| `get_headerstring()` | Serialized record header |

The reader returns `bytes` for message payloads. A generic tool should inspect
`data_type`, then use the stored descriptor to obtain or construct the correct
message parser.

## Write messages

The repository contains a complete writer and reader example:

```bash
bazel run //examples/pycyber:record
```

The documented entry point creates a temporary record, writes protobuf
messages, and reads them back. It depends on repository test protobufs, so use
it as a behavioral reference rather than importing its message modules into a
standalone application.

The public writer flow is:

1. Open a `RecordWriter` context.
2. Call `open(path)` and check the returned boolean.
3. Register each channel with `write_channel(channel, type_name, descriptor)`.
4. Call `write_message` with a timestamp in nanoseconds.
5. Close the writer so the record is finalized.

Use `set_size_fileseg` and `set_intervaltime_fileseg` before opening the writer
when the application needs segmented output. Use the repository example for
the exact protobuf-descriptor serialization sequence compatible with the
current release.

## Choose the tool

Use `cyber_recorder` to capture live channels, replay data, split, or recover
record files. Use `pycyber.record` to integrate record processing into a Python
application. See [Record and replay](../tools/record-and-replay.md) for the
command-line workflow.
