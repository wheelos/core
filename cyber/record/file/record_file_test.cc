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

#include <unistd.h>

#include <atomic>
#include <string>

#include "gtest/gtest.h"

#include "gflags/gflags.h"

#include "cyber/record/file/record_file_base.h"
#include "cyber/record/file/record_file_reader.h"
#include "cyber/record/file/record_file_writer.h"
#include "cyber/record/header_builder.h"

namespace apollo {
namespace cyber {
namespace record {

using apollo::cyber::proto::Channel;
using apollo::cyber::proto::ChunkBody;
using apollo::cyber::proto::ChunkHeader;
using apollo::cyber::proto::Header;
using apollo::cyber::proto::SectionType;
using apollo::cyber::proto::SingleMessage;

constexpr char kChan1[] = "/test1";
constexpr char kChan2[] = "/test2";
constexpr char kMsgType[] = "apollo.cyber.proto.Test";
constexpr char kStr10B[] = "1234567890";
constexpr char kTestFile1[] = "record_file_test_1.record";
constexpr char kTestFile2[] = "record_file_test_2.record";

TEST(ChunkTest, TestAll) {
  Chunk ck;
  ASSERT_EQ(0, ck.header_.begin_time());
  ASSERT_EQ(0, ck.header_.end_time());
  ASSERT_EQ(0, ck.header_.raw_size());
  ASSERT_EQ(0, ck.header_.message_number());
  ASSERT_TRUE(ck.empty());

  SingleMessage msg1;
  msg1.set_channel_name(kChan1);
  msg1.set_content(kStr10B);
  msg1.set_time(1e9);

  ck.add(msg1);
  ASSERT_EQ(1e9, ck.header_.begin_time());
  ASSERT_EQ(1e9, ck.header_.end_time());
  ASSERT_EQ(10, ck.header_.raw_size());
  ASSERT_EQ(1, ck.header_.message_number());
  ASSERT_FALSE(ck.empty());

  SingleMessage msg2;
  msg2.set_channel_name(kChan2);
  msg2.set_content(kStr10B);
  msg2.set_time(2e9);

  ck.add(msg2);
  ASSERT_EQ(1e9, ck.header_.begin_time());
  ASSERT_EQ(2e9, ck.header_.end_time());
  ASSERT_EQ(20, ck.header_.raw_size());
  ASSERT_EQ(2, ck.header_.message_number());
  ASSERT_FALSE(ck.empty());

  ck.clear();
  ASSERT_EQ(0, ck.header_.begin_time());
  ASSERT_EQ(0, ck.header_.end_time());
  ASSERT_EQ(0, ck.header_.raw_size());
  ASSERT_EQ(0, ck.header_.message_number());
  ASSERT_TRUE(ck.empty());
}

TEST(RecordFileTest, TestOneMessageFile) {
  // writer open one message file
  RecordFileWriter rfw;
  ASSERT_TRUE(rfw.Open(kTestFile1));
  ASSERT_EQ(kTestFile1, rfw.GetPath());

  // write header section
  Header hdr1 = HeaderBuilder::GetHeaderWithSegmentParams(0, 0);
  hdr1.set_chunk_interval(0);
  hdr1.set_chunk_raw_size(0);
  (*hdr1.mutable_metadata())["test.owner"] = "record_file_test";
  (*hdr1.mutable_metadata())["test.version"] = "v2";
  ASSERT_TRUE(rfw.WriteHeader(hdr1));
  ASSERT_FALSE(rfw.GetHeader().is_complete());

  // write channel section
  Channel chan1;
  chan1.set_name(kChan1);
  chan1.set_message_type(kMsgType);
  chan1.set_proto_desc(kStr10B);
  ASSERT_TRUE(rfw.WriteChannel(chan1));

  // write chunk section
  SingleMessage msg1;
  msg1.set_channel_name(chan1.name());
  msg1.set_content(kStr10B);
  msg1.set_time(1e9);
  ASSERT_TRUE(rfw.WriteMessage(msg1));
  ASSERT_EQ(1, rfw.GetMessageNumber(chan1.name()));

  // writer close one message file
  rfw.Close();
  ASSERT_TRUE(rfw.GetHeader().is_complete());
  ASSERT_EQ(1, rfw.GetHeader().chunk_number());
  ASSERT_EQ(1e9, rfw.GetHeader().begin_time());
  ASSERT_EQ(1e9, rfw.GetHeader().end_time());
  ASSERT_EQ(1, rfw.GetHeader().message_number());
  hdr1 = rfw.GetHeader();

  // header open one message file
  RecordFileReader rfr;
  ASSERT_TRUE(rfr.Open(kTestFile1));
  ASSERT_EQ(kTestFile1, rfr.GetPath());

  Section sec;

  // read header section
  Header hdr2 = rfr.GetHeader();
  ASSERT_EQ(hdr2.chunk_number(), hdr1.chunk_number());
  ASSERT_EQ(hdr2.begin_time(), hdr1.begin_time());
  ASSERT_EQ(hdr2.end_time(), hdr1.end_time());
  ASSERT_EQ(hdr2.message_number(), hdr1.message_number());
  ASSERT_EQ(hdr2.metadata().size(), 2);
  EXPECT_EQ(hdr2.metadata().at("test.owner"), "record_file_test");
  EXPECT_EQ(hdr2.metadata().at("test.version"), "v2");

  // read channel section
  ASSERT_TRUE(rfr.ReadSection(&sec));
  ASSERT_EQ(SectionType::SECTION_CHANNEL, sec.type);
  Channel chan2;
  ASSERT_TRUE(rfr.ReadSection<Channel>(sec.size, &chan2));
  ASSERT_EQ(chan2.name(), chan1.name());
  ASSERT_EQ(chan2.message_type(), chan1.message_type());
  ASSERT_EQ(chan2.proto_desc(), chan1.proto_desc());

  // read chunk header section
  ASSERT_TRUE(rfr.ReadSection(&sec));
  ASSERT_EQ(SectionType::SECTION_CHUNK_HEADER, sec.type);
  ChunkHeader ckh2;
  ASSERT_TRUE(rfr.ReadSection<ChunkHeader>(sec.size, &ckh2));
  ASSERT_EQ(ckh2.begin_time(), 1e9);
  ASSERT_EQ(ckh2.end_time(), 1e9);
  ASSERT_EQ(ckh2.raw_size(), 10);
  ASSERT_EQ(ckh2.message_number(), 1);

  // read chunk body section
  ASSERT_TRUE(rfr.ReadSection(&sec));
  ASSERT_EQ(SectionType::SECTION_CHUNK_BODY, sec.type);
  ChunkBody ckb2;
  ASSERT_TRUE(rfr.ReadSection<ChunkBody>(sec.size, &ckb2));
  ASSERT_EQ(ckb2.messages_size(), 1);
  ASSERT_EQ(ckb2.messages(0).channel_name(), ckb2.messages(0).channel_name());
  ASSERT_EQ(ckb2.messages(0).time(), ckb2.messages(0).time());
  ASSERT_EQ(ckb2.messages(0).content(), ckb2.messages(0).content());

  ASSERT_FALSE(remove(kTestFile1));
}

TEST(RecordFileTest, TestOneChunkFile) {
  RecordFileWriter rfw;

  ASSERT_TRUE(rfw.Open(kTestFile1));
  ASSERT_EQ(kTestFile1, rfw.GetPath());

  Header header = HeaderBuilder::GetHeaderWithChunkParams(0, 0);
  header.set_segment_interval(0);
  header.set_segment_raw_size(0);
  ASSERT_TRUE(rfw.WriteHeader(header));
  ASSERT_FALSE(rfw.GetHeader().is_complete());

  Channel chan1;
  chan1.set_name(kChan1);
  chan1.set_message_type(kMsgType);
  chan1.set_proto_desc(kStr10B);
  ASSERT_TRUE(rfw.WriteChannel(chan1));

  Channel chan2;
  chan2.set_name(kChan2);
  chan2.set_message_type(kMsgType);
  chan2.set_proto_desc(kStr10B);
  ASSERT_TRUE(rfw.WriteChannel(chan2));

  SingleMessage msg1;
  msg1.set_channel_name(chan1.name());
  msg1.set_content(kStr10B);
  msg1.set_time(1e9);
  ASSERT_TRUE(rfw.WriteMessage(msg1));
  ASSERT_EQ(1, rfw.GetMessageNumber(chan1.name()));

  SingleMessage msg2;
  msg2.set_channel_name(chan2.name());
  msg2.set_content(kStr10B);
  msg2.set_time(2e9);
  ASSERT_TRUE(rfw.WriteMessage(msg2));
  ASSERT_EQ(1, rfw.GetMessageNumber(chan2.name()));

  SingleMessage msg3;
  msg3.set_channel_name(chan1.name());
  msg3.set_content(kStr10B);
  msg3.set_time(3e9);
  ASSERT_TRUE(rfw.WriteMessage(msg3));
  ASSERT_EQ(2, rfw.GetMessageNumber(chan1.name()));

  rfw.Close();
  ASSERT_TRUE(rfw.GetHeader().is_complete());
  ASSERT_EQ(1, rfw.GetHeader().chunk_number());
  ASSERT_EQ(1e9, rfw.GetHeader().begin_time());
  ASSERT_EQ(3e9, rfw.GetHeader().end_time());
  ASSERT_EQ(3, rfw.GetHeader().message_number());

  ASSERT_FALSE(remove(kTestFile1));
}

TEST(RecordFileTest, TestChunkRawSizeRespected) {
  RecordFileWriter rfw;

  ASSERT_TRUE(rfw.Open(kTestFile1));
  Header header = HeaderBuilder::GetHeaderWithChunkParams(0, 8 * 1024 * 1024);
  header.set_segment_interval(0);
  header.set_segment_raw_size(0);
  ASSERT_TRUE(rfw.WriteHeader(header));

  Channel chan1;
  chan1.set_name(kChan1);
  chan1.set_message_type(kMsgType);
  chan1.set_proto_desc(kStr10B);
  ASSERT_TRUE(rfw.WriteChannel(chan1));

  const std::string payload(64 * 1024, 'x');
  for (int i = 0; i < 80; ++i) {
    SingleMessage message;
    message.set_channel_name(chan1.name());
    message.set_content(payload);
    message.set_time(i + 1);
    ASSERT_TRUE(rfw.WriteMessage(message));
  }

  rfw.Close();
  ASSERT_TRUE(rfw.GetHeader().is_complete());
  ASSERT_EQ(1, rfw.GetHeader().chunk_number());
  ASSERT_EQ(80, rfw.GetHeader().message_number());

  ASSERT_FALSE(remove(kTestFile1));
}

TEST(RecordFileTest, TestIndex) {
  {
    RecordFileWriter* rfw = new RecordFileWriter();

    ASSERT_TRUE(rfw->Open(kTestFile2));
    ASSERT_EQ(kTestFile2, rfw->GetPath());

    Header header = HeaderBuilder::GetHeaderWithChunkParams(0, 0);
    header.set_segment_interval(0);
    header.set_segment_raw_size(0);
    ASSERT_TRUE(rfw->WriteHeader(header));
    ASSERT_FALSE(rfw->GetHeader().is_complete());

    Channel chan1;
    chan1.set_name(kChan1);
    chan1.set_message_type(kMsgType);
    chan1.set_proto_desc(kStr10B);
    ASSERT_TRUE(rfw->WriteChannel(chan1));

    Channel chan2;
    chan2.set_name(kChan2);
    chan2.set_message_type(kMsgType);
    chan2.set_proto_desc(kStr10B);
    ASSERT_TRUE(rfw->WriteChannel(chan2));

    SingleMessage msg1;
    msg1.set_channel_name(chan1.name());
    msg1.set_content(kStr10B);
    msg1.set_time(1e9);
    ASSERT_TRUE(rfw->WriteMessage(msg1));
    ASSERT_EQ(1, rfw->GetMessageNumber(chan1.name()));

    SingleMessage msg2;
    msg2.set_channel_name(chan2.name());
    msg2.set_content(kStr10B);
    msg2.set_time(2e9);
    ASSERT_TRUE(rfw->WriteMessage(msg2));
    ASSERT_EQ(1, rfw->GetMessageNumber(chan2.name()));

    SingleMessage msg3;
    msg3.set_channel_name(chan1.name());
    msg3.set_content(kStr10B);
    msg3.set_time(3e9);
    ASSERT_TRUE(rfw->WriteMessage(msg3));
    ASSERT_EQ(2, rfw->GetMessageNumber(chan1.name()));

    rfw->Close();
    ASSERT_TRUE(rfw->GetHeader().is_complete());
    ASSERT_EQ(1, rfw->GetHeader().chunk_number());
    ASSERT_EQ(1e9, rfw->GetHeader().begin_time());
    ASSERT_EQ(3e9, rfw->GetHeader().end_time());
    ASSERT_EQ(3, rfw->GetHeader().message_number());
  }
  {
    RecordFileReader reader;
    reader.Open(kTestFile2);

    reader.ReadIndex();
    const auto& index = reader.GetIndex();

    // Walk through file the long way and check that the indexes match the
    // sections
    reader.Reset();
    Section section;
    for (uint64_t pos = reader.CurrentPosition();
         reader.ReadSection(&section) && reader.SkipSection(section.size);
         pos = reader.CurrentPosition()) {
      // Find index at position
      if (section.type != SectionType::SECTION_INDEX) {
        bool found = false;
        proto::SingleIndex match;
        for (const auto& row : index.indexes()) {
          if (row.position() == pos) {
            match = row;
            found = true;
            break;
          }
        }
        ASSERT_TRUE(found);
        EXPECT_EQ(match.position(), pos);
        EXPECT_EQ(match.type(), section.type);
      }
    }
  }
}

TEST(RecordFileTest, TestLightweightOpenAndDirectWrite) {
  const std::string path = "record_file_lightweight_test.record";
  {
    RecordFileWriter rfw;
    ASSERT_TRUE(rfw.Open(path));
    Header header = HeaderBuilder::GetHeaderWithChunkParams(0, 1024);
    header.set_segment_interval(0);
    header.set_segment_raw_size(0);
    ASSERT_TRUE(rfw.WriteHeader(header));

    Channel chan;
    chan.set_name(kChan1);
    chan.set_message_type(kMsgType);
    chan.set_proto_desc(kStr10B);
    ASSERT_TRUE(rfw.WriteChannel(chan));

    const std::string binary_payload("\x01\x00\x02\x00\xFF\x00\x03", 7);
    for (int i = 0; i < 64; ++i) {
      ASSERT_TRUE(rfw.WriteMessage(kChan1, static_cast<uint64_t>(1000 + i),
                                   binary_payload.data(),
                                   binary_payload.size()));
    }
    rfw.Close();
    ASSERT_TRUE(rfw.GetHeader().is_complete());
    EXPECT_EQ(64U, rfw.GetHeader().message_number());
  }

  RecordFileReader reader;
  ASSERT_TRUE(reader.Open(path, RecordFileReader::OpenMode::kLightweight));
  EXPECT_FALSE(reader.IsUsingIoUring());
  EXPECT_EQ(64U, reader.GetHeader().message_number());
  ASSERT_TRUE(reader.ReadIndex());
  EXPECT_GT(reader.GetIndex().indexes_size(), 0);

  Section sec;
  size_t read_messages = 0;
  const std::string expected_payload("\x01\x00\x02\x00\xFF\x00\x03", 7);
  while (!reader.EndOfFile() && reader.ReadSection(&sec)) {
    if (sec.type == SectionType::SECTION_INDEX) {
      break;
    }
    if (sec.type == SectionType::SECTION_CHUNK_BODY) {
      ChunkBody body;
      ASSERT_TRUE(reader.ReadSection<ChunkBody>(sec.size, &body));
      for (int i = 0; i < body.messages_size(); ++i) {
        EXPECT_EQ(expected_payload, body.messages(i).content());
        ++read_messages;
      }
    } else {
      ASSERT_TRUE(reader.SkipSection(sec.size));
    }
  }
  EXPECT_EQ(64U, read_messages);
  reader.Close();
  EXPECT_EQ(0, remove(path.c_str()));
}

TEST(RecordFileTest, TestMultiChunkFlushQueueIntegrity) {
  const std::string path = "record_file_multichunk_test.record";
  constexpr size_t kTotalMessages = 200;
  const std::string payload(512, 'Z');
  {
    RecordFileWriter rfw;
    ASSERT_TRUE(rfw.Open(path));
    Header header = HeaderBuilder::GetHeaderWithChunkParams(0, 2048);
    header.set_segment_interval(0);
    header.set_segment_raw_size(0);
    ASSERT_TRUE(rfw.WriteHeader(header));

    Channel chan;
    chan.set_name(kChan1);
    chan.set_message_type(kMsgType);
    chan.set_proto_desc(kStr10B);
    ASSERT_TRUE(rfw.WriteChannel(chan));

    for (size_t i = 0; i < kTotalMessages; ++i) {
      ASSERT_TRUE(rfw.WriteMessage(kChan1, static_cast<uint64_t>(10000 + i),
                                   payload.data(), payload.size()));
    }
    rfw.Close();
    EXPECT_TRUE(rfw.GetHeader().is_complete());
    EXPECT_GT(rfw.GetHeader().chunk_number(), 10U);
    EXPECT_EQ(kTotalMessages, rfw.GetHeader().message_number());
  }

  RecordFileReader reader;
  ASSERT_TRUE(reader.Open(path, RecordFileReader::OpenMode::kStreaming));
  Section sec;
  size_t count = 0;
  while (!reader.EndOfFile() && reader.ReadSection(&sec)) {
    if (sec.type == SectionType::SECTION_INDEX) {
      break;
    }
    if (sec.type == SectionType::SECTION_CHUNK_BODY) {
      ChunkBody body;
      ASSERT_TRUE(reader.ReadSection<ChunkBody>(sec.size, &body));
      for (int i = 0; i < body.messages_size(); ++i) {
        EXPECT_EQ(10000U + count, body.messages(i).time());
        EXPECT_EQ(payload.size(), body.messages(i).content().size());
        ++count;
      }
    } else {
      ASSERT_TRUE(reader.SkipSection(sec.size));
    }
  }
  EXPECT_EQ(kTotalMessages, count);
  reader.Close();
  EXPECT_EQ(0, remove(path.c_str()));
}

TEST(RecordFileTest, TestOversizedMessageCrossesSlotBoundaryWithNullBytes) {
  const std::string path = "record_file_oversized_test.record";
  constexpr size_t kLargeSize = 3 * 1024 * 1024 + 137;  // > 2 MiB io_uring slot
  std::string large_payload(kLargeSize, '\0');
  for (size_t i = 0; i < kLargeSize; i += 4096) {
    large_payload[i] = static_cast<char>((i / 4096) & 0x7F);
  }
  large_payload.back() = static_cast<char>(0x5A);

  {
    RecordFileWriter rfw;
    ASSERT_TRUE(rfw.Open(path));
    Header header = HeaderBuilder::GetHeaderWithChunkParams(0, 0);
    header.set_segment_interval(0);
    header.set_segment_raw_size(0);
    ASSERT_TRUE(rfw.WriteHeader(header));

    Channel chan;
    chan.set_name(kChan1);
    chan.set_message_type(kMsgType);
    chan.set_proto_desc(kStr10B);
    ASSERT_TRUE(rfw.WriteChannel(chan));
    ASSERT_TRUE(rfw.WriteMessage(kChan1, 123456789ULL, large_payload.data(),
                                 large_payload.size()));
    rfw.Close();
    EXPECT_TRUE(rfw.GetHeader().is_complete());
    EXPECT_EQ(1U, rfw.GetHeader().message_number());
  }

  for (const auto mode : {RecordFileReader::OpenMode::kStreaming,
                          RecordFileReader::OpenMode::kLightweight}) {
    RecordFileReader reader;
    ASSERT_TRUE(reader.Open(path, mode));
    Section sec;
    bool found = false;
    while (!reader.EndOfFile() && reader.ReadSection(&sec)) {
      if (sec.type == SectionType::SECTION_INDEX) {
        break;
      }
      if (sec.type == SectionType::SECTION_CHUNK_BODY) {
        ChunkBody body;
        ASSERT_TRUE(reader.ReadSection<ChunkBody>(sec.size, &body));
        ASSERT_EQ(1, body.messages_size());
        EXPECT_EQ(large_payload.size(), body.messages(0).content().size());
        EXPECT_EQ(large_payload, body.messages(0).content());
        found = true;
      } else {
        ASSERT_TRUE(reader.SkipSection(sec.size));
      }
    }
    EXPECT_TRUE(found);
    reader.Close();
  }
  EXPECT_EQ(0, remove(path.c_str()));
}

}  // namespace record
}  // namespace cyber
}  // namespace apollo

int main(int argc, char** argv) {
  testing::GTEST_FLAG(catch_exceptions) = 1;
  testing::InitGoogleTest(&argc, argv);
  google::InitGoogleLogging(argv[0]);
  FLAGS_logtostderr = true;
  const int ret_val = RUN_ALL_TESTS();
  google::protobuf::ShutdownProtobufLibrary();
  google::ShutDownCommandLineFlags();
  return ret_val;
}
