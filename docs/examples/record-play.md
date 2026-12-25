# Record and replay

Use `cyber_recorder` to capture live channels, inspect the resulting record
file, and publish its messages again. The repository also contains a POD
round-trip example for throughput-oriented record workflows.

## Before you start

Build and activate `//:core`:

```bash
bazel build //:core
source bazel-bin/core/bin/setup.bash
```

## Record live messages

Terminal 1 starts a message source:

```bash
cyber_launch start launch/timer_component_example/timer.launch
```

Terminal 2 records all channels to a temporary file:

```bash
cyber_recorder record --all --output /tmp/timer.record \
  --segment-interval 0 --segment-size 0
```

Wait for several timer messages, then stop the recorder with `Ctrl+C`.
The zero segment limits keep the exact `/tmp/timer.record` filename; otherwise
the default writer uses a `.00000` segment suffix.

## Inspect and replay

Inspect the channel list and metadata:

```bash
cyber_recorder info /tmp/timer.record
```

A successful record contains the timer output channel and at least one message.
Replay all recorded channels in a new terminal:

```bash
cyber_recorder play --all --file /tmp/timer.record
```

Start a listener on the recorded channel before replaying when you need to
observe the restored messages. Stop replay and the timer with `Ctrl+C`.

## Advanced POD example

The `record_play` module validates borrowed POD reads and a publish/replay round
trip over image and point-cloud channels. It is intended for implementation and
throughput work rather than as the first recorder example.

Its runtime executables are:

```text
$WHEELOS_RUNTIME_ROOT/bin/record_play/record_play_example
$WHEELOS_RUNTIME_ROOT/bin/record_play/record_play_tool_example
$WHEELOS_RUNTIME_ROOT/bin/record_play/record_play_channels_dump
```

The example requires an existing record that contains supported POD channels.
See the source for the available modes and arguments.

## Source

- [Recorder tool](https://github.com/wheelos/core/blob/main/cyber/tools/cyber_recorder/main.cc)
- [POD round-trip example](https://github.com/wheelos/core/blob/main/examples/record_play/record_play.cc)
- [POD record conversion tool](https://github.com/wheelos/core/blob/main/examples/record_play/record_play_tool.cc)
- [Record and replay guide](../guides/record-and-replay.md)
- [Python Record examples](python.md#record-examples)

## Next

Continue to [zero-copy and GPU](zero-copy-gpu.md) for borrowed-memory transport
examples.
