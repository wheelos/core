# Record file model

A Cyber record is a segmented file containing channel metadata, protobuf
descriptors, and timestamped message payloads. It records published messages;
it does not capture process state or reproduce application logic.

## Record workflow

Use `cyber_recorder` for operational capture and playback:

- `record` captures selected or all live channels;
- `info` reads file metadata and message counts;
- `play` publishes recorded messages back to the runtime;
- `split` selects channels or time ranges into another file;
- `recover` attempts to recover an interrupted file.

Follow [Record and replay data](tools/record-and-replay.md) for the complete
command workflow, expected results, and shutdown behavior.

## Application metadata

`proto::Header.metadata` is an optional string-to-string map for
application-owned recording identity. Pass a populated header to
`RecordWriter` or `Recorder`; the writer preserves it in each segment and when
finalizing the file. Read it through the record header, not from a channel.

Core does not interpret metadata keys. Applications should use namespaced
keys and must not store credentials or other secrets. Existing records have
an empty map, and older protobuf readers ignore the field.

## Programmatic access

Use `cyber/record` for C++ integrations and
[`pycyber.record`](python/record-files.md) for Python analysis or conversion.
Those APIs expose channel metadata and raw payloads; the application is
responsible for selecting the matching generated message class.

## Practices

- Record only channels needed to reproduce the issue or baseline.
- Use filters for high-volume sensor streams.
- Keep test fixtures small, immutable, and separate from temporary captures.
- Confirm file integrity with `cyber_recorder info` before relying on replay.
- Do not treat replay as a full system simulation when other inputs or clocks
  are not recorded.

## Next

- [Record and replay with tools](tools/record-and-replay.md)
- [Python record files](python/record-files.md)
- [Record and replay example](../examples/record-play.md)
