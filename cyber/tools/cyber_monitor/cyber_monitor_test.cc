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
#include <cmath>
#include <cstdint>
#include <thread>
#include <vector>

#include "gtest/gtest.h"

#include "cyber/tools/cyber_monitor/general_channel_message.h"
#include "cyber/transport/message/pod_message.h"

namespace {

TEST(CyberMonitorTest, FrameRatioHandlesZeroIntervalAndNoMessages) {
  GeneralChannelMessage msg(nullptr, "test_node", nullptr);
  EXPECT_DOUBLE_EQ(0.0, msg.ComputeFrameRatio(1000000000ULL, true));

  // Simulate messages arriving with zero elapsed interval.
  msg.RecordMessageArrival(1000000000ULL);
  const double rate_zero = msg.ComputeFrameRatio(1000000000ULL, true);
  EXPECT_FALSE(std::isnan(rate_zero));
  EXPECT_FALSE(std::isinf(rate_zero));

  // Simulate 10 messages over 2 seconds on a clean instance.
  GeneralChannelMessage rate_msg(nullptr, "test_node", nullptr);
  const uint64_t t0 = 2000000000ULL;
  rate_msg.RecordMessageArrival(t0);
  EXPECT_DOUBLE_EQ(0.0, rate_msg.ComputeFrameRatio(t0, true));
  for (int i = 1; i < 10; ++i) {
    rate_msg.RecordMessageArrival(t0 + static_cast<uint64_t>(i) * 100000000ULL);
  }
  const double rate = rate_msg.ComputeFrameRatio(t0 + 2000000000ULL, true);
  EXPECT_GT(rate, 4.0);
  EXPECT_LT(rate, 6.0);
  EXPECT_FALSE(std::isnan(rate));
  EXPECT_FALSE(std::isinf(rate));
}

TEST(CyberMonitorTest, FrameRatioResetsToZeroWhenIdleWindowElapsed) {
  GeneralChannelMessage msg(nullptr, "test_node", nullptr);
  const uint64_t t0 = 1000000000ULL;
  msg.RecordMessageArrival(t0);
  // First call establishes baseline at t0.
  EXPECT_DOUBLE_EQ(0.0, msg.ComputeFrameRatio(t0, true));
  msg.RecordMessageArrival(t0 + 100000000ULL);
  EXPECT_GT(msg.ComputeFrameRatio(t0 + 2000000000ULL, true), 0.0);
  // Next 2 seconds with zero messages -> decays cleanly to 0.0.
  EXPECT_DOUBLE_EQ(0.0, msg.ComputeFrameRatio(t0 + 4000000000ULL, true));
}

TEST(CyberMonitorTest, ConcurrentArrivalsUpdateAtomicSequenceSafely) {
  GeneralChannelMessage msg(nullptr, "test_node", nullptr);
  constexpr int kThreads = 4;
  constexpr int kPerThread = 250;
  std::vector<std::thread> workers;
  for (int t = 0; t < kThreads; ++t) {
    workers.emplace_back([&msg, t]() {
      for (int i = 0; i < kPerThread; ++i) {
        msg.RecordMessageArrival(
            1000000000ULL + static_cast<uint64_t>(t * 1000 + i));
        (void)msg.has_message_come();
        (void)msg.msg_seq();
      }
    });
  }
  for (auto& w : workers) {
    w.join();
  }
  EXPECT_TRUE(msg.has_message_come());
  EXPECT_EQ(static_cast<uint64_t>(kThreads * kPerThread), msg.msg_seq());
}

TEST(CyberMonitorTest, MetadataAccessIsThreadSafeAndDetectsPodChannels) {
  GeneralChannelMessage msg(nullptr, "test_node", nullptr);
  EXPECT_FALSE(msg.IsPodChannel());

  msg.set_message_type(apollo::cyber::transport::PodMessage::TypeName());
  EXPECT_TRUE(msg.IsPodChannel());

  msg.set_message_type("apollo.test.Other");
  EXPECT_FALSE(msg.IsPodChannel());
  msg.set_proto_desc(apollo::cyber::transport::PodSchemaDescriptor());
  EXPECT_TRUE(msg.IsPodChannel());

  std::atomic<bool> done{false};
  std::thread writer([&]() {
    for (int i = 0; i < 500; ++i) {
      msg.set_message_type("apollo.test.Type_" + std::to_string(i));
    }
    done.store(true);
  });
  while (!done.load()) {
    const std::string copy = msg.message_type();
    EXPECT_FALSE(copy.empty());
  }
  writer.join();
}

}  // namespace
