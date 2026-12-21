/******************************************************************************
 * Copyright 2018 The Apollo Authors. All Rights Reserved.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *****************************************************************************/

#include "cyber/record/record_reader.h"

#include <string>
#include <vector>

#include "gtest/gtest.h"

#include "cyber/record/record_writer.h"
#include "cyber/transport/message/pod_message.h"

namespace apollo {
namespace cyber {
namespace record {

using apollo::cyber::message::RawMessage;
using apollo::cyber::transport::BuildPodChunk;
using apollo::cyber::transport::MakeImagePodChunkHeader;
using apollo::cyber::transport::ParsePodChunk;
using apollo::cyber::transport::PodChunkHeader;
using apollo::cyber::transport::PodChunkView;
using apollo::cyber::transport::PodMessage;

constexpr char kChannelName1[] = "/test/channel1";
constexpr char kMessageType1[] = "apollo.cyber.proto.Test";
constexpr char kProtoDesc[] = "1234567890";
constexpr char kStr10B[] = "1234567890";
constexpr char kTestFile[] = "record_reader_test.record";
constexpr char kPodChannelName[] = "/test/channel_pod";
constexpr char kPodTestFile[] = "record_reader_pod_test.record";
constexpr uint32_t kMessageNum = 16;

TEST(RecordTest, TestSingleRecordFile) {
  RecordWriter writer;
  writer.SetSizeOfFileSegmentation(0);
  writer.SetIntervalOfFileSegmentation(0);
  writer.Open(kTestFile);
  writer.WriteChannel(kChannelName1, kMessageType1, kProtoDesc);
  for (uint32_t i = 0; i < kMessageNum; ++i) {
    auto msg = std::make_shared<RawMessage>(std::to_string(i));
    writer.WriteMessage(kChannelName1, msg, i);
  }
  ASSERT_EQ(kMessageNum, writer.GetMessageNumber(kChannelName1));
  ASSERT_EQ(kMessageType1, writer.GetMessageType(kChannelName1));
  ASSERT_EQ(kProtoDesc, writer.GetProtoDesc(kChannelName1));
  writer.Close();

  RecordReader reader(kTestFile);
  RecordMessage message;
  ASSERT_EQ(kMessageNum, reader.GetMessageNumber(kChannelName1));
  ASSERT_EQ(kMessageType1, reader.GetMessageType(kChannelName1));
  ASSERT_EQ(kProtoDesc, reader.GetProtoDesc(kChannelName1));

  // read all message
  uint32_t i = 0;
  for (i = 0; i < kMessageNum; ++i) {
    ASSERT_TRUE(reader.ReadMessage(&message));
    ASSERT_EQ(kChannelName1, message.channel_name);
    ASSERT_EQ(std::to_string(i), message.content);
    ASSERT_EQ(i, message.time);
  }
  ASSERT_FALSE(reader.ReadMessage(&message));

  // skip first message
  reader.Reset();
  for (i = 0; i < kMessageNum - 1; ++i) {
    ASSERT_TRUE(reader.ReadMessage(&message, 1));
    ASSERT_EQ(kChannelName1, message.channel_name);
    ASSERT_EQ(std::to_string(i + 1), message.content);
    ASSERT_EQ(i + 1, message.time);
  }
  ASSERT_FALSE(reader.ReadMessage(&message, 1));

  // skip last message
  reader.Reset();
  for (i = 0; i < kMessageNum - 1; ++i) {
    ASSERT_TRUE(reader.ReadMessage(&message, 0, kMessageNum - 2));
    ASSERT_EQ(kChannelName1, message.channel_name);
    ASSERT_EQ(std::to_string(i), message.content);
    ASSERT_EQ(i, message.time);
  }
  ASSERT_FALSE(reader.ReadMessage(&message, 0, kMessageNum - 2));
  ASSERT_FALSE(remove(kTestFile));
}

TEST(RecordTest, TestPodMessageBinaryRecordRoundtrip) {
  const std::vector<uint8_t> payload = {1, 2, 3, 4, 5, 0, 7, 8};
  const auto header = MakeImagePodChunkHeader(
      /*timestamp_ns=*/987654321, /*frame_id=*/77, /*width=*/640,
      /*height=*/480, /*stride_bytes=*/1920, /*pixel_format=*/24,
      static_cast<uint32_t>(payload.size()), /*schema_hash=*/0x11223344);

  std::vector<uint8_t> chunk(sizeof(header) + payload.size());
  std::size_t written = 0;
  ASSERT_TRUE(BuildPodChunk(header, payload.data(), payload.size(),
                            chunk.data(), chunk.size(), &written));

  PodMessage pod_message;
  ASSERT_TRUE(pod_message.ParseFromArray(chunk.data(), static_cast<int>(chunk.size())));

  RecordWriter writer;
  writer.SetSizeOfFileSegmentation(0);
  writer.SetIntervalOfFileSegmentation(0);
  writer.Open(kPodTestFile);
  ASSERT_TRUE(writer.WriteMessage(kPodChannelName, pod_message, 987654321u));
  writer.Close();

  RecordReader reader(kPodTestFile);
  RecordMessage record_message;
  ASSERT_TRUE(reader.ReadMessage(&record_message));
  EXPECT_EQ(kPodChannelName, record_message.channel_name);
  EXPECT_EQ(987654321u, record_message.time);

  PodMessage decoded;
  ASSERT_TRUE(decoded.ParseFromString(record_message.content));
  ASSERT_NE(decoded.header(), nullptr);
  EXPECT_EQ(decoded.header()->magic, PodChunkHeader::kMagic);
  EXPECT_EQ(decoded.header()->frame_id, 77u);
  PodChunkView view = decoded.View();
  ASSERT_NE(view.payload, nullptr);
  EXPECT_EQ(0, std::memcmp(view.payload, payload.data(), payload.size()));
  ASSERT_FALSE(reader.ReadMessage(&record_message));
  ASSERT_FALSE(remove(kPodTestFile));
}

TEST(RecordTest, TestReaderOrder) {
  RecordWriter writer;
  writer.SetSizeOfFileSegmentation(0);
  writer.SetIntervalOfFileSegmentation(0);
  writer.Open(kTestFile);
  writer.WriteChannel(kChannelName1, kMessageType1, kProtoDesc);

  for (uint32_t i = kMessageNum; i > 0; --i) {
    auto msg = std::make_shared<RawMessage>(std::to_string(i));
    writer.WriteMessage(kChannelName1, msg, i * 100);
  }
  ASSERT_EQ(kMessageNum, writer.GetMessageNumber(kChannelName1));
  ASSERT_EQ(kMessageType1, writer.GetMessageType(kChannelName1));
  ASSERT_EQ(kProtoDesc, writer.GetProtoDesc(kChannelName1));
  writer.Close();

  RecordReader reader(kTestFile);
  RecordMessage message;
  ASSERT_EQ(kMessageNum, reader.GetMessageNumber(kChannelName1));
  ASSERT_EQ(kMessageType1, reader.GetMessageType(kChannelName1));
  ASSERT_EQ(kProtoDesc, reader.GetProtoDesc(kChannelName1));

  // read all message
  for (uint32_t i = 1; i <= kMessageNum; ++i) {
    ASSERT_TRUE(reader.ReadMessage(&message));
    ASSERT_EQ(kChannelName1, message.channel_name);
    ASSERT_NE(std::to_string(i), message.content);
    ASSERT_NE(i * 100, message.time);
  }

  ASSERT_FALSE(reader.ReadMessage(&message));
  ASSERT_FALSE(remove(kTestFile));
}

TEST(RecordTest, TestIndexSeekToLateChunkAndReset) {
  const std::string seek_file = "record_reader_seek_test.record";
  constexpr uint64_t kBaseNs = 10000000000ULL;
  constexpr uint64_t kStepNs = 100000000ULL;  // 100ms
  constexpr uint32_t kTotalMsgs = 60;
  const std::string payload(512, 'S');
  {
    proto::Header hdr =
        HeaderBuilder::GetHeaderWithChunkParams(1000000000ULL, 1024);
    hdr.set_segment_interval(0);
    hdr.set_segment_raw_size(0);
    RecordWriter writer(hdr);
    ASSERT_TRUE(writer.Open(seek_file));
    ASSERT_TRUE(writer.WriteChannel(kChannelName1, kMessageType1, kProtoDesc));
    for (uint32_t i = 0; i < kTotalMsgs; ++i) {
      ASSERT_TRUE(writer.WriteMessage(
          kChannelName1, payload + std::to_string(i), kBaseNs + i * kStepNs));
    }
    writer.Close();
  }

  RecordReader reader(seek_file);
  ASSERT_TRUE(reader.IsValid());
  ASSERT_GT(reader.ChunkIndexSize(), 5U);
  EXPECT_TRUE(reader.IsChunkIndexSorted());

  const uint64_t seek_begin = kBaseNs + 55 * kStepNs;
  RecordMessage msg;
  uint32_t got = 0;
  while (reader.ReadMessage(&msg, seek_begin)) {
    EXPECT_EQ(kBaseNs + (55 + got) * kStepNs, msg.time);
    EXPECT_EQ(payload + std::to_string(55 + got), msg.content);
    ++got;
  }
  EXPECT_EQ(5U, got);
  EXPECT_TRUE(reader.UsedIndexSeek());

  // Reset and seek to a different window cleanly.
  reader.Reset();
  const uint64_t mid_begin = kBaseNs + 20 * kStepNs;
  const uint64_t mid_end = kBaseNs + 22 * kStepNs;
  got = 0;
  while (reader.ReadMessage(&msg, mid_begin, mid_end)) {
    EXPECT_EQ(kBaseNs + (20 + got) * kStepNs, msg.time);
    ++got;
  }
  EXPECT_EQ(3U, got);
  EXPECT_EQ(0, remove(seek_file.c_str()));
}

}  // namespace record
}  // namespace cyber
}  // namespace apollo
