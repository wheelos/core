// Copyright 2026 WheelOS All Rights Reserved.
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "gtest/gtest.h"

#include "cyber/proto/record.pb.h"
#include "cyber/record/header_builder.h"
#include "cyber/record/record_reader.h"
#include "cyber/record/record_viewer.h"
#include "cyber/record/record_writer.h"
#include "cyber/tools/cyber_recorder/info/info.h"
#include "cyber/tools/cyber_recorder/play/play_task_buffer.h"
#include "cyber/tools/cyber_recorder/play/play_task_consumer.h"
#include "cyber/tools/cyber_recorder/recover/recoverer.h"
#include "cyber/tools/cyber_recorder/split/spliter.h"

namespace apollo {
namespace cyber {
namespace record {
namespace {

std::filesystem::path TestTempDir() {
  const char* tmpdir_env = std::getenv("TEST_TMPDIR");
  return tmpdir_env != nullptr ? std::filesystem::path(tmpdir_env)
                               : std::filesystem::temp_directory_path();
}

void WriteSampleRecord(const std::string& path) {
  Header header = HeaderBuilder::GetHeaderWithChunkParams(0, 128);
  header.set_segment_interval(0);
  header.set_segment_raw_size(0);
  RecordWriter writer(header);
  ASSERT_TRUE(writer.Open(path));
  ASSERT_TRUE(writer.WriteChannel("/alpha", "apollo.test.Alpha", "desc_a"));
  ASSERT_TRUE(writer.WriteChannel("/beta", "apollo.test.Beta", "desc_b"));
  ASSERT_TRUE(writer.WriteChannel("/gamma", "apollo.test.Gamma", "desc_c"));
  for (uint64_t i = 0; i < 6; ++i) {
    const std::string ch = (i % 3 == 0) ? "/alpha"
                           : (i % 3 == 1) ? "/beta"
                                          : "/gamma";
    const std::string payload = std::string("msg_") + std::to_string(i);
    ASSERT_TRUE(writer.WriteMessage(ch, payload, 1000000000ULL + i * 100000000ULL));
  }
  writer.Close();
}

TEST(RecorderToolsTest, InfoDisplaysAccurateCountsWithoutMutatingNonChannelIndex) {
  const std::string path =
      (TestTempDir() / ("info_test_" + std::to_string(::getpid()) + ".record"))
          .string();
  WriteSampleRecord(path);

  std::ostringstream captured;
  auto* old_buf = std::cout.rdbuf(captured.rdbuf());
  Info info;
  const bool ok = info.Display(path);
  std::cout.rdbuf(old_buf);
  ASSERT_TRUE(ok);

  const std::string out = captured.str();
  EXPECT_NE(std::string::npos, out.find("message_number: 6"));
  EXPECT_NE(std::string::npos, out.find("channel_number: 3"));
  EXPECT_NE(std::string::npos, out.find("/alpha"));
  EXPECT_NE(std::string::npos, out.find("/beta"));
  EXPECT_NE(std::string::npos, out.find("/gamma"));
  std::filesystem::remove(path);
}

TEST(RecorderToolsTest, SpliterFiltersChannelsAndTimeRange) {
  const std::string in_path =
      (TestTempDir() / ("split_in_" + std::to_string(::getpid()) + ".record"))
          .string();
  const std::string out_path =
      (TestTempDir() / ("split_out_" + std::to_string(::getpid()) + ".record"))
          .string();
  WriteSampleRecord(in_path);

  Spliter spliter(in_path, out_path, {"/alpha", "/beta"}, {"/beta"},
                  1000000000ULL, 1400000000ULL);
  EXPECT_FALSE(spliter.Proc());

  Spliter valid_spliter(in_path, out_path, {"/alpha", "/gamma"}, {},
                        1000000000ULL, 1400000000ULL);
  ASSERT_TRUE(valid_spliter.Proc());

  RecordReader reader(out_path);
  ASSERT_TRUE(reader.IsValid());
  RecordMessage msg;
  size_t count = 0;
  while (reader.ReadMessage(&msg)) {
    EXPECT_NE("/beta", msg.channel_name);
    EXPECT_GE(msg.time, 1000000000ULL);
    EXPECT_LE(msg.time, 1400000000ULL);
    ++count;
  }
  EXPECT_EQ(3U, count);  // /alpha @ 1.0s, /gamma @ 1.2s, /alpha @ 1.3s
  std::filesystem::remove(in_path);
  std::filesystem::remove(out_path);
}

TEST(RecorderToolsTest, RecovererTerminatesOnTruncatedFileAndRecoversMessages) {
  const std::string in_path =
      (TestTempDir() / ("recover_in_" + std::to_string(::getpid()) + ".record"))
          .string();
  const std::string out_path =
      (TestTempDir() / ("recover_out_" + std::to_string(::getpid()) + ".record"))
          .string();
  WriteSampleRecord(in_path);

  // Truncate the tail (drops index and potentially part of last chunk).
  const auto orig_size = std::filesystem::file_size(in_path);
  ASSERT_GT(orig_size, 32U);
  std::filesystem::resize_file(in_path, orig_size - 24);

  Recoverer recoverer(in_path, out_path);
  ASSERT_TRUE(recoverer.Proc());

  RecordReader reader(out_path);
  ASSERT_TRUE(reader.IsValid());
  EXPECT_TRUE(reader.GetHeader().is_complete());
  EXPECT_GT(reader.GetHeader().message_number(), 0U);
  std::filesystem::remove(in_path);
  std::filesystem::remove(out_path);
}

TEST(RecorderToolsTest, RecordViewerPopulatesChannelListWhenPlayAll) {
  const std::string path =
      (TestTempDir() / ("viewer_all_" + std::to_string(::getpid()) + ".record"))
          .string();
  WriteSampleRecord(path);
  auto reader = std::make_shared<RecordReader>(path);
  RecordViewer viewer(reader);
  const auto channels = viewer.GetChannelList();
  EXPECT_EQ(3U, channels.size());
  EXPECT_EQ(1U, channels.count("/alpha"));
  EXPECT_EQ(1U, channels.count("/beta"));
  EXPECT_EQ(1U, channels.count("/gamma"));
  std::filesystem::remove(path);
}

TEST(RecorderToolsTest, PlayTaskBufferOrdersOutOfOrderAndWakesOnPushAndClose) {
  PlayTaskBuffer buffer;
  auto make_task = [](uint64_t t) {
    return std::make_shared<PlayTask>(
        std::shared_ptr<message::RawMessage>(nullptr),
        PlayTask::WriterPtr(nullptr), t, t);
  };
  buffer.Push(make_task(300));
  buffer.Push(make_task(100));
  buffer.Push(make_task(200));
  buffer.Push(make_task(200));
  ASSERT_EQ(4U, buffer.Size());
  EXPECT_EQ(100U, buffer.Front()->msg_play_time_ns());
  buffer.PopFront();
  EXPECT_EQ(200U, buffer.Front()->msg_play_time_ns());
  buffer.PopFront();
  EXPECT_EQ(200U, buffer.Front()->msg_play_time_ns());
  buffer.PopFront();
  EXPECT_EQ(300U, buffer.Front()->msg_play_time_ns());
  buffer.PopFront();
  EXPECT_TRUE(buffer.Empty());

  std::atomic<bool> woke{false};
  std::thread consumer([&]() {
    auto task = buffer.WaitForFront(std::chrono::seconds(2));
    EXPECT_NE(nullptr, task);
    if (task != nullptr) {
      EXPECT_EQ(42U, task->msg_play_time_ns());
      woke.store(true);
    }
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  buffer.Push(make_task(42));
  consumer.join();
  EXPECT_TRUE(woke.load());
  buffer.PopFront();

  buffer.Close();
  EXPECT_EQ(nullptr, buffer.WaitForFront(std::chrono::seconds(2)));
}

TEST(RecorderToolsTest, PlayTaskConsumerPauseAndInstantResume) {
  auto buffer = std::make_shared<PlayTaskBuffer>();
  PlayTaskConsumer consumer(buffer, 1.0);
  consumer.Start(1000000000ULL);
  consumer.Pause();
  std::this_thread::sleep_for(std::chrono::milliseconds(100));

  auto task = std::make_shared<PlayTask>(
      std::shared_ptr<message::RawMessage>(nullptr),
      PlayTask::WriterPtr(nullptr), 1000000000ULL, 1000000000ULL);
  buffer->Push(task);
  // While paused, task must remain unconsumed.
  std::this_thread::sleep_for(std::chrono::milliseconds(60));
  EXPECT_EQ(1U, buffer->Size());

  // Resuming wakes immediately via CV and consumes the task.
  const auto resume_start = std::chrono::steady_clock::now();
  consumer.Continue();
  ASSERT_TRUE(buffer->WaitForSpace(0, std::chrono::milliseconds(500)));
  const auto resume_ms =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now() - resume_start)
          .count();
  EXPECT_LT(resume_ms, 200);
  consumer.Stop();
}

TEST(RecorderToolsTest, InfoJsonOutputContainsCompleteStructuredMetadata) {
  const std::string path =
      (TestTempDir() / ("info_json_" + std::to_string(::getpid()) + ".record"))
          .string();
  WriteSampleRecord(path);

  std::ostringstream captured;
  auto* old_buf = std::cout.rdbuf(captured.rdbuf());
  Info info;
  const bool ok = info.Display(path, /*json_output=*/true);
  std::cout.rdbuf(old_buf);
  ASSERT_TRUE(ok);

  const std::string out = captured.str();
  EXPECT_NE(std::string::npos, out.find("\"is_complete\": true"));
  EXPECT_NE(std::string::npos, out.find("\"message_number\": 6"));
  EXPECT_NE(std::string::npos, out.find("\"channel_number\": 3"));
  EXPECT_NE(std::string::npos, out.find("\"name\": \"/alpha\""));
  EXPECT_NE(std::string::npos, out.find("\"name\": \"/beta\""));
  EXPECT_NE(std::string::npos, out.find("\"name\": \"/gamma\""));
  std::filesystem::remove(path);
}

TEST(RecorderToolsTest, SegmentRolloverPreservesAllMessagesAcrossFiles) {
  const std::string base_path =
      (TestTempDir() / ("segment_roll_" + std::to_string(::getpid()) + ".record"))
          .string();
  constexpr size_t kTotalMsgs = 30;
  const std::string payload(1024, 'R');
  {
    Header header = HeaderBuilder::GetHeaderWithChunkParams(0, 2048);
    header.set_segment_interval(0);
    header.set_segment_raw_size(8 * 1024);  // force rollover every ~8 KiB
    RecordWriter writer(header);
    ASSERT_TRUE(writer.Open(base_path));
    ASSERT_TRUE(writer.WriteChannel("/seg/ch", "apollo.test.Seg", "desc"));
    for (size_t i = 0; i < kTotalMsgs; ++i) {
      ASSERT_TRUE(writer.WriteMessage("/seg/ch", payload + std::to_string(i),
                                      1000000000ULL + i * 10000000ULL));
    }
    writer.Close();
  }

  size_t segment_count = 0;
  size_t total_read = 0;
  for (size_t seg = 0; seg < 20; ++seg) {
    char suffix[16];
    std::snprintf(suffix, sizeof(suffix), ".%05zu", seg);
    const std::string seg_path = base_path + suffix;
    if (!std::filesystem::exists(seg_path)) {
      break;
    }
    ++segment_count;
    RecordReader reader(seg_path);
    ASSERT_TRUE(reader.IsValid());
    EXPECT_TRUE(reader.GetHeader().is_complete());
    RecordMessage msg;
    while (reader.ReadMessage(&msg)) {
      EXPECT_EQ("/seg/ch", msg.channel_name);
      EXPECT_EQ(payload + std::to_string(total_read), msg.content);
      ++total_read;
    }
    std::filesystem::remove(seg_path);
  }
  EXPECT_GE(segment_count, 3U);
  EXPECT_EQ(kTotalMsgs, total_read);
}

TEST(RecorderToolsTest, SustainedMultiChunkWriteAndIndexedSeekPerf) {
  const std::string path =
      (TestTempDir() / ("perf_seek_" + std::to_string(::getpid()) + ".record"))
          .string();
  constexpr size_t kTotalMsgs = 2000;
  constexpr uint64_t kBaseNs = 10000000000ULL;
  constexpr uint64_t kStepNs = 10000000ULL;  // 10ms -> 20s total
  const std::string payload(512, 'P');

  const auto write_start = std::chrono::steady_clock::now();
  {
    Header header = HeaderBuilder::GetHeaderWithChunkParams(1000000000ULL, 16 * 1024);
    header.set_segment_interval(0);
    header.set_segment_raw_size(0);
    RecordWriter writer(header);
    ASSERT_TRUE(writer.Open(path));
    ASSERT_TRUE(writer.WriteChannel("/perf/ch", "apollo.test.Perf", "desc"));
    for (size_t i = 0; i < kTotalMsgs; ++i) {
      ASSERT_TRUE(writer.WriteMessage("/perf/ch", payload,
                                      kBaseNs + i * kStepNs));
    }
    writer.Close();
  }
  const auto write_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - write_start)
                            .count();
  EXPECT_LT(write_ms, 5000);

  RecordReader reader(path);
  ASSERT_TRUE(reader.IsValid());
  ASSERT_TRUE(reader.IsChunkIndexSorted());
  ASSERT_GE(reader.ChunkIndexSize(), 10U);

  const uint64_t late_begin = kBaseNs + 1950 * kStepNs;
  RecordMessage msg;
  size_t count = 0;
  while (reader.ReadMessage(&msg, late_begin)) {
    ++count;
  }
  EXPECT_EQ(50U, count);
  EXPECT_TRUE(reader.UsedIndexSeek());
  std::filesystem::remove(path);
}

}  // namespace
}  // namespace record
}  // namespace cyber
}  // namespace apollo
