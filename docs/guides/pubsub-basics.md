# Publish/subscribe basics

A publisher writes typed messages to a named channel. Every reader subscribed
to that channel receives the messages. Writers and readers can live in one
process or in separate processes.

Use channels for continuous data such as sensor frames, vehicle state, and
planner output. Use [services](service-client.md) when the caller needs one
request and one response.

## Application flow

A minimal process follows this sequence:

1. Initialize the Cyber runtime.
2. Create a named node.
3. Create a typed writer or reader for a channel.
4. Publish messages or process them in the reader callback.
5. Keep the process alive while callbacks are needed.
6. Stop producing and release resources before shutdown.

The channel name connects endpoints. The message type must match on both ends.
A matching name does not convert an incompatible protobuf message.

## Run the C++ example

Build and activate the development runtime once:

```bash
bazel build //:core
source bazel-bin/core/bin/setup.bash
```

Start the subscriber in a second terminal:

```bash
bash docker/enter_container.sh
source bazel-bin/core/bin/setup.bash
"$WHEELOS_RUNTIME_ROOT/bin/examples/listener"
```

Start the publisher:

```bash
"$WHEELOS_RUNTIME_ROOT/bin/examples/talker"
```

The subscriber prints the received sequence number and `Hello, apollo!`.
The publisher usually logs before publication; the received message is the
success criterion. Stop both processes with `Ctrl+C`.

Inspect the channel while the publisher runs:

```bash
cyber_channel list
cyber_channel echo --once channel/chatter
```

## Other examples

- [C++ publish/subscribe walkthrough](../examples/cpp-pubsub.md)
- [Python publish/subscribe examples](../examples/python.md)
- [Common component with two inputs](../examples/common-component.md)
- [Communication model](../concepts/communication.md)

## Practices

- Keep channel and message schemas stable after deployment.
- Bound callback work so a slow consumer does not block processing.
- Keep the node and endpoint objects alive for the whole callback lifetime.
- Use raw-data readers only when encoded bytes are the intended interface.
- Record short intervals when reproducing timing-dependent behavior.

## Next

- [Service and client](service-client.md)
- [Inspect channels](tools/inspect-runtime.md)
- [Define application messages](../development/custom-messages.md)
