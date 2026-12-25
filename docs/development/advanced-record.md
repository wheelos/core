# Advanced record APIs

Most applications should use `RecordReader` for reading and `RecordWriter` or
the `cyber_recorder` command for capture. The following public APIs cover
structured replay, file segmentation, low-level diagnostics, and embedded
capture.

## Choose the API

| Need | API |
| --- | --- |
| Read one file in stored order with an optional time range | `RecordReader` |
| Merge multiple readers and channels in timestamp order | `RecordViewer` |
| Choose segment or chunk limits | `HeaderBuilder` and `RecordWriter` |
| Inspect sections or indexes for format tooling | `RecordFileReader` |
| Capture live channels inside an application | embedded `Recorder` |

The corresponding public Bazel targets are under
`@wheelos_core//cyber/record` and
`@wheelos_core//cyber/tools/cyber_recorder:recorder`.

## Time-ordered multi-file view

`RecordViewer` merges one or more `RecordReader` instances, filters by
nanosecond time range and channel set, and yields `RecordMessage` entries in
timestamp order:

```cpp
#include <limits>
#include <memory>

#include "cyber/record/record_reader.h"
#include "cyber/record/record_viewer.h"

using apollo::cyber::record::RecordReader;
using apollo::cyber::record::RecordViewer;

int main() {
  auto reader = std::make_shared<RecordReader>(
      "/data/capture.record.00000");
  if (!reader->IsValid()) {
    return 1;
  }

  RecordViewer viewer(
      reader, 0, std::numeric_limits<uint64_t>::max(), {"/sensor/image"});
  if (!viewer.IsValid()) {
    return 1;
  }

  for (const auto& message : viewer) {
    // message.channel_name, message.content, and message.time
  }
  return 0;
}
```

For multiple segments, pass
`std::vector<std::shared_ptr<RecordReader>>` to the other constructor. The
viewer buffers messages across readers so output is ordered by timestamp
rather than by input file.

## Record headers and segmentation

`HeaderBuilder::GetHeader()` returns the normal header. The helper methods set
chunk or segment limits independently:

- `GetHeaderWithChunkParams(interval_ns, raw_bytes)`
- `GetHeaderWithSegmentParams(interval_ns, raw_bytes)`

Change both chunk and segment settings on the protobuf header when an
application needs a combined policy:

```cpp
#include "cyber/proto/record.pb.h"
#include "cyber/record/header_builder.h"
#include "cyber/record/record_writer.h"

using apollo::cyber::record::HeaderBuilder;
using apollo::cyber::record::RecordWriter;

bool WriteRecord() {
  auto header = HeaderBuilder::GetHeader();
  header.set_chunk_interval(1ULL * 1000 * 1000 * 1000);     // 1 s
  header.set_chunk_raw_size(16ULL * 1024 * 1024);            // 16 MiB
  header.set_segment_interval(60ULL * 1000 * 1000 * 1000);  // 60 s
  header.set_segment_raw_size(512ULL * 1024 * 1024);         // 512 MiB

  RecordWriter writer(header);
  if (!writer.Open("/data/capture.record")) {
    return false;
  }
  // Register channels and call WriteMessage().
  writer.Close();
  return true;
}
```

A positive segment interval or size causes segment suffixes:

```text
/data/capture.record.00000
/data/capture.record.00001
```

The default header has positive segment limits, so a default `RecordWriter`
uses the same suffix behavior. If both segment limits are set to `0`, the
writer uses the exact configured path. Pass the final segment path to record
tools and readers.

`RecordWriter` uses `WriteChannel(channel, type_name, descriptor)` before the
first message on a new channel. Use the generated protobuf descriptor for
typed messages, or an application-owned type identifier for raw payloads.

## Low-level file reader

`RecordFileReader` is for format inspection or recovery tools:

```cpp
#include "cyber/record/file/record_file_reader.h"

using apollo::cyber::record::RecordFileReader;

int main() {
  RecordFileReader reader;
  if (!reader.Open(
          "/data/capture.record.00000",
          RecordFileReader::OpenMode::kLightweight)) {
    return 1;
  }

  const auto& header = reader.GetHeader();
  const auto& index = reader.GetIndex();
  // SeekTo(), ReadSection(), and ReadIndex() are available for tooling.
  reader.Close();
  return 0;
}
```

`kLightweight` reduces read-ahead for metadata inspection. `kStreaming` is the
default mode used by higher-level readers. Record files are an internal
on-disk format owned by the runtime; use higher-level readers when application
code only needs messages.

## Embed a recorder

The public `Recorder` class starts channel discovery and capture in the
current initialized Cyber process:

```cpp
#include <memory>
#include <string>
#include <vector>

#include "cyber/cyber.h"
#include "cyber/tools/cyber_recorder/record/core/recorder.h"

using apollo::cyber::record::Recorder;

bool RunCaptureSession() {
  auto recorder = std::make_shared<Recorder>(
      "/data/capture.record",
      false,                   // do not capture all channels
      std::vector<std::string>{"/sensor/image"},
      std::vector<std::string>{});

  if (!recorder->Start()) {
    return false;
  }
  // Run the application while capture is active.
  return recorder->Stop();
}
```

Call `cyber::Init()` before `Start()` and `Stop()` before
`cyber::Clear()`. `Start()` returns false when the output cannot be opened, a
node cannot be created, or readers cannot be initialized. The destructor
calls `Stop()` as a fallback, but explicit stop preserves the application's
shutdown order.

The embedded constructor supports all-channel, white-list, and black-list
selection, custom headers, and a minimum free-disk threshold through
`SetMinFreeDiskMB()`. Complex filter and policy configuration belongs to the
`cyber_recorder` command workflow and is not part of the supported embedded
extension described by the public API contract.

## Verify

Run focused record tests:

```bash
bazel test --config=ci \
  //cyber/record:record_reader_test \
  //cyber/record:record_viewer_test
```

Application verification should check that:

1. output segment names match the configured header;
2. the selected channel and time range contain the expected messages;
3. payloads parse with the recorded message descriptor;
4. the final file is closed before another tool reads it.

## Source references

- [RecordViewer](https://github.com/wheelos/core/blob/main/cyber/record/record_viewer.h)
- [HeaderBuilder](https://github.com/wheelos/core/blob/main/cyber/record/header_builder.h)
- [RecordWriter](https://github.com/wheelos/core/blob/main/cyber/record/record_writer.h)
- [RecordFileReader](https://github.com/wheelos/core/blob/main/cyber/record/file/record_file_reader.h)
- [Embedded Recorder](https://github.com/wheelos/core/blob/main/cyber/tools/cyber_recorder/record/core/recorder.h)

## Next

- [Record and replay with tools](../guides/tools/record-and-replay.md)
- [Record file model](../guides/record-and-replay.md)
- [Raw messages](raw-messages.md)
- [Public API contract](../reference/api.md)
