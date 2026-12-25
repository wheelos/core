# Inspect topology

Use these commands against a runtime that is already active. All discovery
commands sample live topology and may wait briefly for discovery to complete.

## `cyber_channel`

### Synopsis

```text
cyber_channel list
cyber_channel info [-a | CHANNEL]
cyber_channel type CHANNEL
cyber_channel find MESSAGE_TYPE
cyber_channel echo [--once | -n COUNT] [-r RATE] CHANNEL
cyber_channel hz [-w WINDOW] CHANNEL
cyber_channel bw [-w WINDOW] CHANNEL
```

| Command | Result |
| --- | --- |
| `list` | Sorted channel names |
| `info CHANNEL` | Registered readers and writers for one channel |
| `info --all` | Role information for every channel |
| `type CHANNEL` | Registered message type |
| `find MESSAGE_TYPE` | Channels advertising the message type |
| `echo` | Decode and print messages as text |
| `hz` | Publishing rate over the sample window |
| `bw` | Bandwidth, mean, minimum, and maximum message size |

`echo --once` exits after one message. `-n 0` and `-r 0` mean unlimited.
`-w` sets the statistics sample window in messages. `bw` defaults to 100,
`hz` defaults to 50000, and values outside 1–50000 fall back to those
defaults.

### Examples

```bash
cyber_channel list
cyber_channel type channel/chatter
cyber_channel echo --once channel/chatter
cyber_channel hz -w 100 channel/chatter
```

## `cyber_node`

### Synopsis

```text
cyber_node list
cyber_node info [-a | NODE_NAME ...]
```

`info` prints node identity plus reading and writing channels. `--all` cannot
be combined with node names.

```bash
cyber_node list
cyber_node info talker
```

## `cyber_service`

### Synopsis

```text
cyber_service list
cyber_service info [-a | SERVICE_NAME]
```

`info` prints the service name, process ID, node, and host. `--all` prints all
active services.

```bash
cyber_service list
cyber_service info server_01
```

## `cyber_monitor`

### Synopsis

```text
cyber_monitor [-c CHANNEL]
```

`cyber_monitor` is an interactive terminal UI. `-c` selects an initial channel.
Use `h` inside the UI for the complete key map. Common keys are:

- `q`, `Q`, or `Esc`: quit
- arrow keys or Enter: enter/leave channels and messages
- `a` or `A`: move back
- `PgDn`/`PgUp` or `Ctrl+d`/`Ctrl+u`: page through content
- `Backspace`: go back

Use the text commands above for scripts and reproducible terminal output.

## Related pages

- [Inspect the runtime](../../guides/tools/inspect-runtime.md)
- [Publish/subscribe basics](../../guides/pubsub-basics.md)
