# Record file commands

`cyber_recorder` manages Cyber record files.

## Synopsis

```text
cyber_recorder info [--json] FILE
cyber_recorder record [options]
cyber_recorder play [options]
cyber_recorder split [options]
cyber_recorder recover [options]
```

Channel selectors use repeated `-c CHANNEL` to include channels or repeated
`-k CHANNEL` to exclude channels. `-a` selects all channels. The exact flag
combination is validated by each subcommand.

## `info`

```text
cyber_recorder info [--json] FILE
```

Reads channel metadata, message counts, time range, and header information
without starting Cyber. `--json` emits machine-readable output.

## `record`

```text
cyber_recorder record [-o FILE] [-a | -c CHANNEL | -k CHANNEL ...]
                      [-i SECONDS] [-m MB]
                      [--config YAML]
                      [--drop-size BYTES] [--min-free-mb MB]
```

| Option | Meaning |
| --- | --- |
| `-o FILE` | Output record path |
| `-a` | Record all channels |
| `-c CHANNEL` | Include one channel; repeatable |
| `-k CHANNEL` | Exclude one channel; repeatable |
| `-i SECONDS` | Split segments by time interval |
| `-m MB` | Split segments by size |
| `--config YAML` | Load the recorder pipeline configuration |
| `--drop-size BYTES` | Drop messages at or above this payload size |
| `--min-free-mb MB` | Stop before free disk space falls below this value |

## `play`

```text
cyber_recorder play [-f FILE ...] [-a | -c CHANNEL | -k CHANNEL ...]
                    [-l] [-r FACTOR] [-b START] [-e END]
                    [-s SECONDS] [-d SECONDS] [-p SECONDS] [--clock]
```

Multiple `-f` inputs are accepted. `-l` loops, `-r` multiplies playback rate,
and `-b`/`-e` select a time range using the record timestamp format shown by
`--help`. `-s`, `-d`, and `-p` control start offset, delay, and preload.
`--clock` publishes playback timestamps on `/clock`.

## `split`

```text
cyber_recorder split -f FILE -o FILE
                      [-c CHANNEL | -k CHANNEL ...]
                      [-b START] [-e END]
```

Copies selected channels and optional time bounds into a new record.

## `recover`

```text
cyber_recorder recover -f FILE [-o FILE]
```

Attempts to recover an interrupted record. When `-o` is omitted, the command
uses `INPUT.recover` beside the input filename.

## Related pages

- [Record and replay data](../../guides/tools/record-and-replay.md)
- [Record file model](../../guides/record-and-replay.md)
- [Record and replay example](../../examples/record-play.md)
