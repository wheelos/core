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

#include "cyber/tools/cyber_recorder/record/filters/qos_stateful_filter.h"

#include "gtest/gtest.h"

namespace apollo {
namespace cyber {
namespace record {
namespace {

TEST(QosStatefulFilterTest, AppliesRateModeWhenConfigured) {
  QosStatefulFilter filter;

  TopicPolicy policy;
  policy.drop_message_size_bytes = 100;
  policy.max_rate_hz = 5.0;
  policy.max_bandwidth_bytes_per_sec = 0;
  policy.compression = "none";

  const uint64_t kStartNs = 1000000000ULL;
  const auto first = filter.Evaluate("/camera/front", 128, kStartNs, policy);
  EXPECT_TRUE(first.should_record);
  EXPECT_FALSE(first.dropped_by_size);

  const auto second =
      filter.Evaluate("/camera/front", 64, kStartNs + 50000000ULL, policy);
  EXPECT_FALSE(second.should_record);
  EXPECT_TRUE(second.throttled_by_rate);
}

TEST(QosStatefulFilterTest, AppliesDropModeWhenRateDisabled) {
  QosStatefulFilter filter;

  TopicPolicy policy;
  policy.drop_message_size_bytes = 100;
  policy.max_rate_hz = 0.0;

  const auto dropped = filter.Evaluate("/camera/front", 128, 1000000000ULL, policy);
  EXPECT_FALSE(dropped.should_record);
  EXPECT_TRUE(dropped.dropped_by_size);
}

TEST(QosStatefulFilterTest, BypassesStateWhenNoLimitsConfiguredAndEnforcesBandwidth) {
  QosStatefulFilter filter;

  TopicPolicy unlimited;
  unlimited.compression = "none";
  const auto pass = filter.Evaluate("/imu", 4096, 1000000000ULL, unlimited);
  EXPECT_TRUE(pass.should_record);
  EXPECT_FALSE(pass.dropped_by_size);
  EXPECT_FALSE(pass.throttled_by_rate);
  EXPECT_FALSE(pass.throttled_by_bandwidth);

  TopicPolicy bw_limited;
  bw_limited.max_bandwidth_bytes_per_sec = 1000;
  const uint64_t t0 = 2000000000ULL;
  EXPECT_TRUE(filter.Evaluate("/radar", 600, t0, bw_limited).should_record);
  const auto throttled = filter.Evaluate("/radar", 600, t0 + 100000000ULL, bw_limited);
  EXPECT_FALSE(throttled.should_record);
  EXPECT_TRUE(throttled.throttled_by_bandwidth);
  EXPECT_TRUE(filter.Evaluate("/radar", 600, t0 + 1000000000ULL, bw_limited).should_record);
}

TEST(QosStatefulFilterTest, PerChannelLockFreeStateEnforcesRateDropAndBandwidth) {
  QosChannelState state;

  TopicPolicy rate_policy;
  rate_policy.max_rate_hz = 10.0;  // 100ms min interval
  const uint64_t t0 = 1000000000ULL;
  EXPECT_TRUE(QosStatefulFilter::EvaluateChannel(64, t0, rate_policy, &state)
                  .should_record);
  EXPECT_TRUE(QosStatefulFilter::EvaluateChannel(64, t0 + 50000000ULL,
                                                 rate_policy, &state)
                  .throttled_by_rate);
  EXPECT_TRUE(QosStatefulFilter::EvaluateChannel(64, t0 + 100000000ULL,
                                                 rate_policy, &state)
                  .should_record);

  QosChannelState bw_state;
  TopicPolicy bw_policy;
  bw_policy.max_bandwidth_bytes_per_sec = 500;
  EXPECT_TRUE(QosStatefulFilter::EvaluateChannel(300, t0, bw_policy, &bw_state)
                  .should_record);
  EXPECT_TRUE(QosStatefulFilter::EvaluateChannel(300, t0 + 100000000ULL,
                                                 bw_policy, &bw_state)
                  .throttled_by_bandwidth);
  EXPECT_TRUE(QosStatefulFilter::EvaluateChannel(300, t0 + 1000000000ULL,
                                                 bw_policy, &bw_state)
                  .should_record);
}

}  // namespace
}  // namespace record
}  // namespace cyber
}  // namespace apollo
