# Record and replay data

`cyber_recorder` captures published messages into a record file and republishes
them later. Use a short recording to reproduce a failure or verify a subscriber
offline.

## Activate a runtime

```bash
bazel build //:core
source bazel-bin/core/bin/setup.bash
```

## Produce traffic

Use the C++ talker as a predictable source in one terminal:

```bash
"$WHEELOS_RUNTIME_ROOT/bin/examples/talker"
```

The talker publishes on a chatter channel once per second.

## Record messages

In another terminal, record all discovered channels to a temporary file:

```bash
cyber_recorder record -a -o /tmp/chatter.record \
  --segment-interval 0 --segment-size 0
```

Wait until the publisher has sent at least one message, then stop the recorder
with `Ctrl+C`. The recorder finalizes the file during shutdown.

Setting both segment limits to `0` makes this tutorial use the exact requested
filename. With the default positive segment limits, the writer creates
`/tmp/chatter.record.00000` and later segments instead.

To restrict a recording to selected channels, replace `-a` with one or more
`-c` options, for example `-c channel/chatter`. Use the exact names reported
by `cyber_channel list`.

## Inspect a record

Inspect channel and message metadata without starting a publisher:

```bash
cyber_recorder info /tmp/chatter.record
```

Use `--json` when another tool will consume the output:

```bash
cyber_recorder info --json /tmp/chatter.record
```

## Replay a record

Start a listener in one terminal:

```bash
"$WHEELOS_RUNTIME_ROOT/bin/examples/listener"
```

Replay the file from another terminal:

```bash
cyber_recorder play -f /tmp/chatter.record
```

The listener should print received sequence numbers and message content. Stop
the listener with `Ctrl+C` after verification.

Use `cyber_recorder play --help` for filtering, rate control, loop playback,
time ranges, and `/clock` publication. Use `record --help` for segmented files,
filter configuration, and disk-space limits.

## Verify the workflow

The record workflow is complete when:

1. `cyber_recorder info` reports the expected channel.
2. The reported message count is non-zero.
3. Replaying the file causes the listener to print messages.

Keep recordings used for regression tests separate from temporary debugging
files. Avoid recording sensitive or high-volume channels unless they are
needed to reproduce the issue.
