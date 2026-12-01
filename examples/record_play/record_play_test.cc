// Copyright 2026 WheelOS. All Rights Reserved.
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

#include "examples/record_play/record_play.h"

#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "gtest/gtest.h"

#include "cyber/cyber.h"
#include "cyber/record/record_writer.h"

namespace apollo {
namespace cyber {
namespace examples {
namespace record_play {
namespace {

using WriterMap =
    std::unordered_map<std::string,
                       std::shared_ptr<Writer<transport::PodMessage>>>;

constexpr uint64_t kWarmupTag = 0x5741524d55503031ULL;

struct ChannelRuntimeState {
  std::size_t next_index = 0;
  std::size_t mismatches = 0;
  std::size_t duplicates = 0;
  bool warmed_up = false;
};

template <typename CallbackCheck>
bool WarmupChannels(
    const std::vector<std::string>& channels,
    const std::vector<std::shared_ptr<Writer<transport::PodMessage>>>& writers,
    CallbackCheck all_warmed) {
  const uint8_t dummy = 0;
  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::seconds(10);
  while (std::chrono::steady_clock::now() < deadline) {
    if (all_warmed()) {
      return true;
    }
    for (std::size_t i = 0; i < channels.size(); ++i) {
      transport::PodChunkHeader header{};
      header.payload_kind =
          static_cast<uint32_t>(PayloadKindForChannel(channels[i]));
      header.payload_size = sizeof(dummy);
      header.reserved[0] = kWarmupTag;
      auto msg = std::make_shared<transport::PodMessage>(header, &dummy,
                                                         sizeof(dummy));
      writers[i]->Write(msg);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  return all_warmed();
}

bool WriteDeterministicFixture(const std::string& path) {
  record::RecordWriter writer;
  if (!writer.SetSizeOfFileSegmentation(0) ||
      !writer.SetIntervalOfFileSegmentation(0) || !writer.Open(path)) {
    return false;
  }

  const std::vector<std::string> channels = {kImageFront6mm, kImageFront12mm,
                                             kPointCloud64};
  constexpr std::size_t kMessagesPerChannel = 4;
  constexpr std::size_t kPayloadSize = 128 * 1024;
  for (std::size_t channel_index = 0; channel_index < channels.size();
       ++channel_index) {
    const auto& channel = channels[channel_index];
    if (!writer.WriteChannel(channel, transport::PodMessage::TypeName(),
                             transport::PodSchemaDescriptor())) {
      writer.Close();
      return false;
    }
    for (std::size_t message_index = 0; message_index < kMessagesPerChannel;
         ++message_index) {
      std::vector<uint8_t> payload(kPayloadSize);
      for (std::size_t i = 0; i < payload.size(); ++i) {
        payload[i] = static_cast<uint8_t>(
            (channel_index * 53 + message_index * 17 + i * 31) & 0xff);
      }
      payload[payload.size() / 2] = 0;

      transport::PodChunkHeader header{};
      header.magic = transport::PodChunkHeader::kMagic;
      header.version = transport::PodChunkHeader::kVersion;
      header.header_size = sizeof(header);
      header.payload_kind =
          static_cast<uint32_t>(PayloadKindForChannel(channel));
      header.timestamp_ns =
          1000000000ULL + channel_index * 100000ULL + message_index;
      header.frame_id = channel_index * 100 + message_index;
      header.width = channel == kPointCloud64 ? kPayloadSize / 24 : 256;
      header.height = channel == kPointCloud64 ? 1 : 128;
      header.stride_bytes = channel == kPointCloud64 ? 24 : 1024;
      header.pixel_format = static_cast<uint32_t>(channel_index + 1);
      header.payload_size = static_cast<uint32_t>(payload.size());
      header.schema_hash =
          static_cast<uint32_t>(HashBytes(payload.data(), payload.size()));

      transport::PodMessage message(header, payload.data(), payload.size());
      std::string encoded;
      if (!message.SerializeToString(&encoded) ||
          !writer.WriteMessage(channel, encoded, header.timestamp_ns)) {
        writer.Close();
        return false;
      }
    }
  }
  writer.Close();
  return true;
}

class RecordPlayTest : public ::testing::Test {
 protected:
  void SetUp() override {
    const char* fixture = std::getenv("CYBER_RECORD_PLAY_FIXTURE");
    std::string record_path;
    if (fixture != nullptr) {
      ASSERT_NE(fixture[0], '\0')
          << "CYBER_RECORD_PLAY_FIXTURE must name a record file";
      record_path = fixture;
      ASSERT_TRUE(std::filesystem::is_regular_file(record_path))
          << "configured CYBER_RECORD_PLAY_FIXTURE not found: " << record_path;
    } else {
      const char* tmp_dir = std::getenv("TEST_TMPDIR");
      const std::filesystem::path base_dir =
          (tmp_dir != nullptr && tmp_dir[0] != '\0')
              ? std::filesystem::path(tmp_dir)
              : std::filesystem::current_path();
      generated_record_path_ =
          (base_dir /
           ("record_play_fixture_" + std::to_string(::getpid()) + "_" +
            SanitizeName(::testing::UnitTest::GetInstance()
                             ->current_test_info()
                             ->name()) +
            ".record"))
              .string();
      ASSERT_TRUE(WriteDeterministicFixture(generated_record_path_));
      record_path = generated_record_path_;
    }
    ASSERT_TRUE(
        LoadRecordPlayItems(record_path, /*max_per_channel=*/16, &items_));
    schedule_ = ExpandRecordPlaySchedule(items_, /*repeat=*/2);
    expected_by_channel_.clear();
    for (const auto& item : schedule_) {
      expected_by_channel_[item.channel_name].push_back(item);
    }
  }

  void TearDown() override {
    if (!generated_record_path_.empty()) {
      std::error_code error;
      std::filesystem::remove(generated_record_path_, error);
    }
  }

  std::string generated_record_path_;
  RecordPlayItems items_;
  RecordPlaySchedule schedule_;
  ChannelItems expected_by_channel_;
};

TEST_F(RecordPlayTest, RoundTripBaseline) {
  std::mutex mutex;
  std::condition_variable cv;
  std::unordered_map<std::string, ChannelRuntimeState> runtime;
  RecordPlayStats stats;
  const auto channels =
      std::vector<std::string>{kImageFront6mm, kImageFront12mm, kPointCloud64};

  std::size_t warmed_channels = 0;
  std::vector<std::shared_ptr<Node>> reader_nodes;
  std::vector<std::shared_ptr<Reader<transport::PodMessage>>> readers;
  for (const auto& channel : channels) {
    auto attr = MakePodRoleAttr(channel);
    attr.mutable_qos_profile()->set_depth(
        static_cast<uint32_t>(expected_by_channel_[channel].size() * 2 + 8));
    auto node = CreateNode(MakeNodeName("record_play_reader", channel));
    auto reader = node->CreateReader<transport::PodMessage>(
        attr, [&, channel](const std::shared_ptr<transport::PodMessage>& msg) {
          std::lock_guard<std::mutex> lock(mutex);
          auto& state = runtime[channel];
          if (msg->header() != nullptr &&
              msg->header()->reserved[0] == kWarmupTag) {
            if (!state.warmed_up) {
              state.warmed_up = true;
              ++warmed_channels;
              cv.notify_one();
            }
            return;
          }
          auto& expected = expected_by_channel_[channel];
          if (state.next_index >= expected.size()) {
            ++state.duplicates;
            ++stats.duplicates;
            return;
          }
          const auto& item = expected[state.next_index];
          if (!ValidateChunk(*msg, item)) {
            ++state.mismatches;
            ++stats.mismatches;
          } else {
            ++stats.total_messages;
            stats.total_bytes +=
                item.payload.size() + sizeof(transport::PodChunkHeader);
          }
          ++state.next_index;
          cv.notify_one();
        });
    ASSERT_NE(reader, nullptr);
    reader_nodes.emplace_back(std::move(node));
    readers.emplace_back(std::move(reader));
  }

  std::vector<std::shared_ptr<Node>> writer_nodes;
  std::vector<std::shared_ptr<Writer<transport::PodMessage>>> writers;
  for (const auto& channel : channels) {
    auto attr = MakePodRoleAttr(channel);
    attr.mutable_qos_profile()->set_depth(
        static_cast<uint32_t>(expected_by_channel_[channel].size() * 2 + 8));
    auto node = CreateNode(MakeNodeName("record_play_writer", channel));
    auto writer = node->CreateWriter<transport::PodMessage>(attr);
    ASSERT_NE(writer, nullptr);
    writer_nodes.emplace_back(std::move(node));
    writers.emplace_back(std::move(writer));
  }

  ASSERT_TRUE(WaitFor(
      [&]() {
        for (const auto& writer : writers) {
          if (!writer->HasReader()) {
            return false;
          }
        }
        for (const auto& reader : readers) {
          if (!reader->HasWriter()) {
            return false;
          }
        }
        return true;
      },
      std::chrono::seconds(10)));

  ASSERT_TRUE(WarmupChannels(channels, writers, [&]() {
    std::lock_guard<std::mutex> lock(mutex);
    return warmed_channels == channels.size();
  }));
  const auto start = std::chrono::steady_clock::now();
  WriterMap writer_map = {
      {kImageFront6mm, writers[0]},
      {kImageFront12mm, writers[1]},
      {kPointCloud64, writers[2]},
  };
  ASSERT_TRUE(
      PublishSchedule(schedule_, writer_map, std::chrono::milliseconds(1)));

  ASSERT_TRUE(WaitFor(
      [&]() {
        std::lock_guard<std::mutex> lock(mutex);
        return stats.total_messages == schedule_.size();
      },
      std::chrono::seconds(30)))
      << "received=" << stats.total_messages << " expected=" << schedule_.size()
      << " mismatches=" << stats.mismatches
      << " duplicates=" << stats.duplicates;
  const auto end = std::chrono::steady_clock::now();

  const double elapsed_s =
      std::chrono::duration_cast<std::chrono::duration<double>>(end - start)
          .count();
  stats.throughput_mb_s =
      (static_cast<double>(stats.total_bytes) / (1024.0 * 1024.0)) /
      std::max(0.001, elapsed_s);
  stats.throughput_msg_s =
      static_cast<double>(stats.total_messages) / std::max(0.001, elapsed_s);

  EXPECT_EQ(stats.mismatches, 0U);
  EXPECT_EQ(stats.duplicates, 0U);
  EXPECT_GT(stats.throughput_mb_s, 1.0);
  EXPECT_GT(stats.throughput_msg_s, 1.0);
}

TEST_F(RecordPlayTest, BurstStressNoLoss) {
  const auto stress_schedule = ExpandRecordPlaySchedule(items_, /*repeat=*/3);
  ChannelItems stress_expected_by_channel;
  for (const auto& item : stress_schedule) {
    stress_expected_by_channel[item.channel_name].push_back(item);
  }
  std::mutex mutex;
  std::condition_variable cv;
  std::unordered_map<std::string, ChannelRuntimeState> runtime;
  RecordPlayStats stats;
  const auto channels =
      std::vector<std::string>{kImageFront6mm, kImageFront12mm, kPointCloud64};

  std::size_t warmed_channels = 0;
  std::vector<std::shared_ptr<Node>> reader_nodes;
  std::vector<std::shared_ptr<Reader<transport::PodMessage>>> readers;
  for (const auto& channel : channels) {
    auto attr = MakePodRoleAttr(channel);
    attr.mutable_qos_profile()->set_depth(static_cast<uint32_t>(
        stress_expected_by_channel[channel].size() * 2 + 8));
    auto node = CreateNode(MakeNodeName("record_play_burst_reader", channel));
    auto reader = node->CreateReader<transport::PodMessage>(
        attr, [&, channel](const std::shared_ptr<transport::PodMessage>& msg) {
          std::lock_guard<std::mutex> lock(mutex);
          auto& state = runtime[channel];
          if (msg->header() != nullptr &&
              msg->header()->reserved[0] == kWarmupTag) {
            if (!state.warmed_up) {
              state.warmed_up = true;
              ++warmed_channels;
              cv.notify_one();
            }
            return;
          }
          auto& expected = stress_expected_by_channel[channel];
          if (state.next_index >= expected.size()) {
            ++state.duplicates;
            ++stats.duplicates;
            return;
          }
          const auto& item = expected[state.next_index];
          if (!ValidateChunk(*msg, item)) {
            ++state.mismatches;
            ++stats.mismatches;
          } else {
            ++stats.total_messages;
            stats.total_bytes +=
                item.payload.size() + sizeof(transport::PodChunkHeader);
          }
          ++state.next_index;
          cv.notify_one();
        });
    ASSERT_NE(reader, nullptr);
    reader_nodes.emplace_back(std::move(node));
    readers.emplace_back(std::move(reader));
  }

  std::vector<std::shared_ptr<Node>> writer_nodes;
  std::vector<std::shared_ptr<Writer<transport::PodMessage>>> writers;
  for (const auto& channel : channels) {
    auto attr = MakePodRoleAttr(channel);
    attr.mutable_qos_profile()->set_depth(static_cast<uint32_t>(
        stress_expected_by_channel[channel].size() * 2 + 8));
    auto node = CreateNode(MakeNodeName("record_play_burst_writer", channel));
    auto writer = node->CreateWriter<transport::PodMessage>(attr);
    ASSERT_NE(writer, nullptr);
    writer_nodes.emplace_back(std::move(node));
    writers.emplace_back(std::move(writer));
  }

  ASSERT_TRUE(WaitFor(
      [&]() {
        for (const auto& writer : writers) {
          if (!writer->HasReader()) {
            return false;
          }
        }
        for (const auto& reader : readers) {
          if (!reader->HasWriter()) {
            return false;
          }
        }
        return true;
      },
      std::chrono::seconds(10)));

  ASSERT_TRUE(WarmupChannels(channels, writers, [&]() {
    std::lock_guard<std::mutex> lock(mutex);
    return warmed_channels == channels.size();
  }));
  const auto start = std::chrono::steady_clock::now();
  WriterMap writer_map = {
      {kImageFront6mm, writers[0]},
      {kImageFront12mm, writers[1]},
      {kPointCloud64, writers[2]},
  };
  ASSERT_TRUE(PublishSchedule(stress_schedule, writer_map,
                              std::chrono::milliseconds(1)));

  ASSERT_TRUE(WaitFor(
      [&]() {
        std::lock_guard<std::mutex> lock(mutex);
        return stats.total_messages == stress_schedule.size();
      },
      std::chrono::seconds(120)))
      << "received=" << stats.total_messages
      << " expected=" << stress_schedule.size()
      << " mismatches=" << stats.mismatches
      << " duplicates=" << stats.duplicates;
  const auto end = std::chrono::steady_clock::now();

  const double elapsed_s =
      std::chrono::duration_cast<std::chrono::duration<double>>(end - start)
          .count();
  stats.throughput_mb_s =
      (static_cast<double>(stats.total_bytes) / (1024.0 * 1024.0)) /
      std::max(0.001, elapsed_s);
  stats.throughput_msg_s =
      static_cast<double>(stats.total_messages) / std::max(0.001, elapsed_s);

  EXPECT_EQ(stats.mismatches, 0U);
  EXPECT_EQ(stats.duplicates, 0U);
  EXPECT_GT(stats.throughput_mb_s, 1.0);
  EXPECT_GT(stats.throughput_msg_s, 1.0);
}

}  // namespace
}  // namespace record_play
}  // namespace examples
}  // namespace cyber
}  // namespace apollo

int main(int argc, char** argv) {
  const char* test_srcdir = std::getenv("TEST_SRCDIR");
  const char* test_workspace = std::getenv("TEST_WORKSPACE");
  if (test_srcdir != nullptr && test_workspace != nullptr) {
    const std::filesystem::path conf_path =
        std::filesystem::path(test_srcdir) / test_workspace /
        "examples/record_play/testdata/cyber/conf/cyber.pb.conf";
    std::error_code ec;
    const auto canonical_conf = std::filesystem::canonical(conf_path, ec);
    const std::filesystem::path runtime_root =
        !ec ? canonical_conf.parent_path().parent_path()
            : conf_path.parent_path().parent_path();
    setenv("WHEELOS_RUNTIME_ROOT", runtime_root.c_str(), 1);
  }
  if (std::getenv("CYBER_DOMAIN_ID") == nullptr) {
    const std::string domain = std::to_string(40 + (::getpid() % 180));
    setenv("CYBER_DOMAIN_ID", domain.c_str(), 1);
  }
  testing::InitGoogleTest(&argc, argv);
  apollo::cyber::Init(argv[0]);
  const int ret = RUN_ALL_TESTS();
  apollo::cyber::AsyncShutdown();
  apollo::cyber::WaitForShutdown();
  return ret;
}
