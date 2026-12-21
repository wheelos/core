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

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "gtest/gtest.h"

#include "cyber/cyber.h"
#include "cyber/proto/clock.pb.h"
#include "cyber/record/record_writer.h"
#include "cyber/tools/cyber_recorder/play/play_param.h"
#include "cyber/tools/cyber_recorder/play/player.h"
#include "cyber/transport/message/pod_message.h"

namespace apollo {
namespace cyber {
namespace record {
namespace {

using transport::PodChunkHeader;
using transport::PodMessage;
using transport::PodPayloadKind;

TEST(PodPlayIntegrationTest, ReplaysMultiFramePodRecordWithBinaryIntegrity) {
  const char* tmpdir_env = std::getenv("TEST_TMPDIR");
  const std::filesystem::path dir =
      tmpdir_env != nullptr ? tmpdir_env : std::filesystem::temp_directory_path();
  const std::string record_path =
      (dir / ("pod_play_multi_" + std::to_string(::getpid()) + ".record"))
          .string();
  const std::string channel =
      "/test/pod_play_multi_" + std::to_string(::getpid());

  constexpr uint32_t kFrameCount = 5;
  constexpr uint64_t kBaseTimeNs = 1700000000000000000ULL;
  constexpr uint64_t kStepNs = 100000000ULL;  // 100 ms spacing
  const std::vector<uint8_t> kExpectedBytes = {0x11, 0x00, 0x22, 0x00,
                                               0x33, 0xFF, 0x00, 0x44};

  RecordWriter writer;
  writer.SetSizeOfFileSegmentation(0);
  writer.SetIntervalOfFileSegmentation(0);
  ASSERT_TRUE(writer.Open(record_path));
  ASSERT_TRUE(writer.WriteChannel(channel, PodMessage::TypeName(),
                                  transport::PodSchemaDescriptor()));
  for (uint32_t i = 0; i < kFrameCount; ++i) {
    std::vector<uint8_t> payload = kExpectedBytes;
    payload[0] = static_cast<uint8_t>(0x10 + i);
    const PodChunkHeader header = transport::MakeImagePodChunkHeader(
        kBaseTimeNs + i * kStepNs, 100 + i, 2, 2, 4, 0,
        static_cast<uint32_t>(payload.size()));
    PodMessage pod(header, payload.data(), payload.size());
    std::string encoded;
    ASSERT_TRUE(pod.SerializeToString(&encoded));
    ASSERT_TRUE(
        writer.WriteMessage(channel, encoded, kBaseTimeNs + i * kStepNs));
  }
  writer.Close();

  auto node = CreateNode("pod_play_sub_" + std::to_string(::getpid()));
  ASSERT_NE(node, nullptr);

  std::mutex mtx;
  std::condition_variable cv;
  std::vector<std::pair<uint64_t, std::vector<uint8_t>>> received;
  ReaderConfig reader_cfg;
  reader_cfg.channel_name = channel;
  reader_cfg.pending_queue_size = 32;
  auto reader = node->CreateReader<PodMessage>(
      reader_cfg, [&](const std::shared_ptr<PodMessage>& msg) {
        if (msg == nullptr || msg->header() == nullptr) {
          return;
        }
        const auto view = msg->View();
        std::vector<uint8_t> copy(view.payload,
                                  view.payload + view.payload_size);
        {
          std::lock_guard<std::mutex> lock(mtx);
          received.emplace_back(msg->header()->frame_id, std::move(copy));
        }
        cv.notify_all();
      });
  ASSERT_NE(reader, nullptr);

  // Brief settle so TopologyManager discovers reader before playback starts.
  std::this_thread::sleep_for(std::chrono::milliseconds(300));

  PlayParam param;
  param.is_play_all_channels = true;
  param.is_loop_playback = false;
  param.play_rate = 4.0;
  param.preload_time_s = 1;
  param.files_to_play.insert(record_path);
  param.channels_to_play.insert(channel);

  Player player(param);
  ASSERT_TRUE(player.Init());
  ASSERT_TRUE(player.Start());

  {
    std::unique_lock<std::mutex> lock(mtx);
    cv.wait_for(lock, std::chrono::seconds(5),
                [&]() { return received.size() >= kFrameCount; });
  }
  player.Stop();
  reader.reset();
  node.reset();
  std::filesystem::remove(record_path);

  std::lock_guard<std::mutex> lock(mtx);
  ASSERT_EQ(received.size(), kFrameCount);
  for (uint32_t i = 0; i < kFrameCount; ++i) {
    EXPECT_EQ(received[i].first, 100U + i);
    std::vector<uint8_t> expected = kExpectedBytes;
    expected[0] = static_cast<uint8_t>(0x10 + i);
    EXPECT_EQ(received[i].second, expected);
  }
}

TEST(PodPlayIntegrationTest, PlayClockPublishesMonotonicTimestamps) {
  const char* tmpdir_env = std::getenv("TEST_TMPDIR");
  const std::filesystem::path dir =
      tmpdir_env != nullptr ? tmpdir_env : std::filesystem::temp_directory_path();
  const std::string record_path =
      (dir / ("play_clock_" + std::to_string(::getpid()) + ".record")).string();
  const std::string channel =
      "/test/play_clock_src_" + std::to_string(::getpid());
  const std::string clock_channel =
      "/test/play_clock_out_" + std::to_string(::getpid());

  constexpr uint32_t kFrameCount = 5;
  constexpr uint64_t kBaseTimeNs = 1700000001000000000ULL;
  constexpr uint64_t kStepNs = 50000000ULL;  // 50 ms spacing

  RecordWriter writer;
  writer.SetSizeOfFileSegmentation(0);
  writer.SetIntervalOfFileSegmentation(0);
  ASSERT_TRUE(writer.Open(record_path));
  ASSERT_TRUE(writer.WriteChannel(channel, "apollo.cyber.message.RawMessage", ""));
  for (uint32_t i = 0; i < kFrameCount; ++i) {
    ASSERT_TRUE(writer.WriteMessage(channel, "tick_" + std::to_string(i),
                                    kBaseTimeNs + i * kStepNs));
  }
  writer.Close();

  auto node = CreateNode("play_clock_sub_" + std::to_string(::getpid()));
  ASSERT_NE(node, nullptr);
  std::mutex mtx;
  std::condition_variable cv;
  std::vector<uint64_t> clocks;
  auto reader = node->CreateReader<proto::Clock>(
      clock_channel, [&](const std::shared_ptr<proto::Clock>& msg) {
        if (msg == nullptr) {
          return;
        }
        {
          std::lock_guard<std::mutex> lock(mtx);
          clocks.push_back(msg->clock());
        }
        cv.notify_all();
      });
  ASSERT_NE(reader, nullptr);
  std::this_thread::sleep_for(std::chrono::milliseconds(300));

  PlayParam param;
  param.is_play_all_channels = true;
  param.publish_clock = true;
  param.clock_channel = clock_channel;
  param.play_rate = 4.0;
  param.preload_time_s = 1;
  param.files_to_play.insert(record_path);
  Player player(param);
  ASSERT_TRUE(player.Init());
  ASSERT_TRUE(player.Start());

  {
    std::unique_lock<std::mutex> lock(mtx);
    cv.wait_for(lock, std::chrono::seconds(5),
                [&]() { return clocks.size() >= kFrameCount; });
  }
  player.Stop();
  reader.reset();
  node.reset();
  std::filesystem::remove(record_path);

  std::lock_guard<std::mutex> lock(mtx);
  ASSERT_EQ(clocks.size(), kFrameCount);
  for (uint32_t i = 0; i < kFrameCount; ++i) {
    EXPECT_EQ(clocks[i], kBaseTimeNs + i * kStepNs);
  }
}

}  // namespace
}  // namespace record
}  // namespace cyber
}  // namespace apollo

int main(int argc, char** argv) {
  testing::InitGoogleTest(&argc, argv);
  apollo::cyber::Init(argv[0]);
  const int res = RUN_ALL_TESTS();
  apollo::cyber::Clear();
  return res;
}
