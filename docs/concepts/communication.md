# Communication model

Cyber RT applications create a `Node` and use it to create communication
endpoints. A node owns its readers, writers, services, clients, and timers.

## Publish and subscribe

A writer publishes typed messages to a named channel. Readers subscribe to the
same channel and receive a callback for each message.

```text
Writer<Message>  ── channel/chatter ──>  Reader<Message>
```

The channel name is the connection point. Writers and readers can live in the
same process or in separate processes and discover each other through the
runtime topology.

Use publish/subscribe for streams such as sensor data, vehicle state, and
planner output. See [Publish/subscribe basics](../guides/pubsub-basics.md) and
the runnable [C++ subscribe example](../examples/cpp-pubsub.md).

## Service and client

A service handles request/response calls by name. A client sends a request and
waits for a response from the matching service.

```text
Client<Request, Response>  ── service name ──>  Service<Request, Response>
```

Use services for commands and queries where the caller needs a result.
Streaming state belongs on a channel instead. See
[Service and client](../guides/service-client.md).

## Parameters

A parameter server stores named values that a process can read or update at
runtime. A parameter client operates on a named server.

Use parameters for small configuration values such as limits, tunables, and
active mode selection. Large data and high-frequency updates belong on
channels.

## Message types

Readers, writers, services, and clients use generated message classes from
Protobuf schemas. The message type must match at both endpoints of a channel or
service.

The package schemas under `cyber/proto` define runtime configuration and record
formats. Application messages are owned by the application. For Python
applications, see [defining custom messages](../guides/python/messages.md).

## Process lifetime

Create communication endpoints after runtime initialization. Keep the owning
objects alive while they can receive callbacks. Wait for shutdown in
long-running readers or components, and release writers, readers, and user
objects before clearing the runtime.

The exact submission, queue, ordering, and shutdown boundaries are defined in
[Delivery and shutdown semantics](../reference/delivery-semantics.md).

The examples demonstrate the smallest working lifecycle:

- [C++ publish/subscribe](../examples/cpp-pubsub.md)
- [C++ service and parameter](../examples/cpp-service-parameter.md)
- [Python examples](../examples/python.md)
- [Record and replay](../examples/record-play.md)
