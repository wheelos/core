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

#include <unistd.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

#include "gtest/gtest.h"

#include "cyber/common/global_data.h"
#include "cyber/common/util.h"
#include "cyber/cyber.h"
#include "cyber/transport/message/pod_message.h"
#include "cyber/transport/transport.h"

namespace apollo {
namespace cyber {
namespace {

using transport::LoanedMessage;
using transport::MessageInfo;
using transport::OptionalMode;
using transport::PodChunkHeader;
using transport::PodMessage;
using transport::RoleAttributes;
using transport::Transport;

constexpr std::size_t kPayloadBytes = 1024U * 1024U;  // 1 MiB sensor frame

RoleAttributes MakeRole(const std::string& channel_name) {
  RoleAttributes attr;
  attr.set_host_name(common::GlobalData::Instance()->HostName());
  attr.set_host_ip(common::GlobalData::Instance()->HostIp());
  attr.set_process_id(common::GlobalData::Instance()->ProcessId());
  attr.set_channel_name(channel_name);
  attr.set_channel_id(common::Hash(channel_name));
  attr.mutable_qos_profile()->set_depth(8);
  return attr;
}

uint8_t PatternByte(uint64_t frame_id) {
  return static_cast<uint8_t>((frame_id * 31U + 0x5AU) & 0xFFU);
}

bool VerifySampledBytes(const uint8_t* payload, std::size_t size,
                        uint64_t frame_id) {
  if (payload == nullptr || size != kPayloadBytes) {
    return false;
  }
  const uint8_t expected = PatternByte(frame_id);
  return payload[0] == expected && payload[size / 2] == expected &&
         payload[size - 1] == expected;
}

bool PublishFrame(
    const std::shared_ptr<transport::Transmitter<PodMessage>>& transmitter,
    uint64_t frame_id) {
  LoanedMessage<PodMessage> loaned;
  if (!transmitter->Loan(transport::PodChunkTotalSize(kPayloadBytes),
                         &loaned)) {
    return false;
  }
  const PodChunkHeader header = transport::MakeImagePodChunkHeader(
      frame_id * 1000000ULL, frame_id, 1024, 1024, 1024, 1,
      static_cast<uint32_t>(kPayloadBytes));
  const std::size_t total = transport::PodChunkTotalSize(kPayloadBytes);
  if (loaned.capacity() < total) {
    return false;
  }
  auto* dst = static_cast<uint8_t*>(loaned.data());
  std::memcpy(dst, &header, sizeof(header));
  std::memset(dst + sizeof(header), PatternByte(frame_id), kPayloadBytes);
  return loaned.set_size(total) && transmitter->Publish(std::move(loaned));
}

TEST(PodZeroCopyStressTest, FanoutTwoReadersBorrowedZeroCopyIntegrity) {
  constexpr std::size_t kReaderCount = 2;
  constexpr uint64_t kFrameCount = 24;
  auto attr = MakeRole("pod_stress_fanout_" + std::to_string(::getpid()));
  attr.mutable_qos_profile()->set_depth(kFrameCount);

  struct ReaderState {
    std::unordered_set<uint64_t> frames;
    std::size_t duplicates = 0;
    std::size_t non_borrowed = 0;
    std::size_t corrupted = 0;
  };

  std::mutex mutex;
  std::condition_variable cv;
  std::vector<ReaderState> states(kReaderCount);
  std::vector<std::shared_ptr<transport::Receiver<PodMessage>>> receivers;
  receivers.reserve(kReaderCount);

  for (std::size_t idx = 0; idx < kReaderCount; ++idx) {
    auto receiver = Transport::Instance()->CreateReceiver<PodMessage>(
        attr,
        [&, idx](const std::shared_ptr<PodMessage>& message, const MessageInfo&,
                 const RoleAttributes&) {
          const auto view = message->View();
          const bool borrowed = message->is_borrowed();
          const bool ok = VerifySampledBytes(view.payload, view.payload_size,
                                             view.header.frame_id);
          std::lock_guard<std::mutex> lock(mutex);
          auto& state = states[idx];
          if (!borrowed) {
            ++state.non_borrowed;
          }
          if (!ok) {
            ++state.corrupted;
          }
          if (!state.frames.insert(view.header.frame_id).second) {
            ++state.duplicates;
          }
          if (state.frames.size() == 1 || state.frames.size() == kFrameCount) {
            cv.notify_all();
          }
        },
        OptionalMode::ICEORYX);
    ASSERT_NE(receiver, nullptr);
    receiver->Enable();
    receivers.emplace_back(std::move(receiver));
  }

  auto transmitter = Transport::Instance()->CreateTransmitter<PodMessage>(
      attr, OptionalMode::ICEORYX);
  ASSERT_NE(transmitter, nullptr);
  for (const auto& receiver : receivers) {
    transmitter->Enable(receiver->attributes());
  }

  ASSERT_TRUE(PublishFrame(transmitter, 0)) << "frame_id=0";
  {
    std::unique_lock<std::mutex> lock(mutex);
    ASSERT_TRUE(cv.wait_for(lock, std::chrono::seconds(3), [&]() {
      for (const auto& state : states) {
        if (state.frames.empty()) {
          return false;
        }
      }
      return true;
    }));
  }

  for (uint64_t frame_id = 1; frame_id < kFrameCount; ++frame_id) {
    ASSERT_TRUE(PublishFrame(transmitter, frame_id)) << "frame_id=" << frame_id;
  }

  std::unique_lock<std::mutex> lock(mutex);
  ASSERT_TRUE(cv.wait_for(lock, std::chrono::seconds(5), [&]() {
    for (const auto& state : states) {
      if (state.frames.size() < kFrameCount) {
        return false;
      }
    }
    return true;
  }));
  for (std::size_t idx = 0; idx < kReaderCount; ++idx) {
    SCOPED_TRACE("reader_" + std::to_string(idx));
    EXPECT_EQ(states[idx].frames.size(), kFrameCount);
    EXPECT_EQ(states[idx].duplicates, 0U);
    EXPECT_EQ(states[idx].non_borrowed, 0U);
    EXPECT_EQ(states[idx].corrupted, 0U);
  }
  lock.unlock();

  for (const auto& receiver : receivers) {
    transmitter->Disable(receiver->attributes());
    receiver->Disable();
  }
}

TEST(PodZeroCopyStressTest, SlowConsumerReclaimsLoanedChunksWithoutDeadlock) {
  constexpr uint64_t kBurstFrames = 24;
  auto slow_attr = MakeRole("pod_stress_slow_" + std::to_string(::getpid()));
  slow_attr.mutable_qos_profile()->set_depth(4);
  auto fast_attr = slow_attr;
  fast_attr.mutable_qos_profile()->set_depth(kBurstFrames);

  std::mutex fast_mutex;
  std::condition_variable fast_cv;
  std::size_t fast_count = 0;
  std::size_t fast_corrupted = 0;
  std::size_t fast_non_borrowed = 0;

  std::mutex gate_mutex;
  std::condition_variable gate_cv;
  bool slow_entered = false;
  bool release_slow = false;
  std::atomic<std::size_t> slow_started{0};
  std::atomic<std::size_t> slow_completed{0};

  auto fast_receiver = Transport::Instance()->CreateReceiver<PodMessage>(
      fast_attr,
      [&](const std::shared_ptr<PodMessage>& message, const MessageInfo&,
          const RoleAttributes&) {
        const auto view = message->View();
        const bool ok = VerifySampledBytes(view.payload, view.payload_size,
                                           view.header.frame_id);
        std::lock_guard<std::mutex> lock(fast_mutex);
        if (!message->is_borrowed()) {
          ++fast_non_borrowed;
        }
        if (!ok) {
          ++fast_corrupted;
        }
        ++fast_count;
        fast_cv.notify_all();
      },
      OptionalMode::ICEORYX);

  auto slow_receiver = Transport::Instance()->CreateReceiver<PodMessage>(
      slow_attr,
      [&](const std::shared_ptr<PodMessage>&, const MessageInfo&,
          const RoleAttributes&) {
        if (slow_started.fetch_add(1) == 0) {
          std::unique_lock<std::mutex> lock(gate_mutex);
          slow_entered = true;
          gate_cv.notify_all();
          gate_cv.wait_for(lock, std::chrono::seconds(2),
                           [&]() { return release_slow; });
        }
        slow_completed.fetch_add(1);
      },
      OptionalMode::ICEORYX);

  ASSERT_NE(fast_receiver, nullptr);
  ASSERT_NE(slow_receiver, nullptr);
  fast_receiver->Enable();
  slow_receiver->Enable();

  auto transmitter = Transport::Instance()->CreateTransmitter<PodMessage>(
      slow_attr, OptionalMode::ICEORYX);
  ASSERT_NE(transmitter, nullptr);
  transmitter->Enable(fast_receiver->attributes());
  transmitter->Enable(slow_receiver->attributes());

  ASSERT_TRUE(PublishFrame(transmitter, 0));
  {
    std::unique_lock<std::mutex> lock(gate_mutex);
    ASSERT_TRUE(gate_cv.wait_for(lock, std::chrono::seconds(3),
                                 [&]() { return slow_entered; }));
  }
  {
    std::unique_lock<std::mutex> lock(fast_mutex);
    ASSERT_TRUE(fast_cv.wait_for(lock, std::chrono::seconds(3),
                                 [&]() { return fast_count >= 1; }));
  }

  for (uint64_t frame_id = 1; frame_id < kBurstFrames; ++frame_id) {
    ASSERT_TRUE(PublishFrame(transmitter, frame_id)) << "frame_id=" << frame_id;
  }

  {
    std::unique_lock<std::mutex> lock(fast_mutex);
    EXPECT_TRUE(fast_cv.wait_for(lock, std::chrono::seconds(5),
                                 [&]() { return fast_count == kBurstFrames; }));
    EXPECT_EQ(fast_corrupted, 0U);
    EXPECT_EQ(fast_non_borrowed, 0U);
  }

  {
    std::lock_guard<std::mutex> lock(gate_mutex);
    release_slow = true;
  }
  gate_cv.notify_all();

  const auto drain_deadline =
      std::chrono::steady_clock::now() + std::chrono::seconds(5);
  while (slow_completed.load() == 0 &&
         std::chrono::steady_clock::now() < drain_deadline) {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  EXPECT_GT(slow_completed.load(), 0U);

  // Verify pool chunks remain usable (no leak) after the slow consumer resumes.
  bool loaned_after_recovery = false;
  const auto loan_deadline =
      std::chrono::steady_clock::now() + std::chrono::seconds(2);
  while (std::chrono::steady_clock::now() < loan_deadline) {
    LoanedMessage<PodMessage> probe;
    if (transmitter->Loan(transport::PodChunkTotalSize(kPayloadBytes),
                          &probe)) {
      loaned_after_recovery = true;
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  EXPECT_TRUE(loaned_after_recovery);

  transmitter->Disable(fast_receiver->attributes());
  transmitter->Disable(slow_receiver->attributes());
  fast_receiver->Disable();
  slow_receiver->Disable();
}

TEST(PodZeroCopyStressTest, PreservesMessageInfoAndReportsErrors) {
  const auto attr =
      MakeRole("pod_msginfo_errors_" + std::to_string(::getpid()));
  metrics::Registry::Instance().Configure(metrics::Mode::Basic);
  auto metric = metrics::Registry::Instance().RegisterWriter(
      attr.channel_name(), "pod_test_writer");
  ASSERT_TRUE(metric);

  std::mutex mutex;
  std::condition_variable cv;
  std::vector<MessageInfo> received_info;
  auto receiver = Transport::Instance()->CreateReceiver<PodMessage>(
      attr,
      [&](const std::shared_ptr<PodMessage>&, const MessageInfo& info,
          const RoleAttributes&) {
        std::lock_guard<std::mutex> lock(mutex);
        received_info.push_back(info);
        cv.notify_all();
      },
      OptionalMode::ICEORYX);
  ASSERT_NE(receiver, nullptr);
  receiver->Enable();

  auto transmitter = Transport::Instance()->CreateTransmitter<PodMessage>(
      attr, OptionalMode::ICEORYX);
  ASSERT_NE(transmitter, nullptr);
  transmitter->SetMetric(metric);
  transmitter->Enable(receiver->attributes());

  // 1) Loan/Publish preserves sender_id, channel_id, monotonic seq_num.
  ASSERT_TRUE(PublishFrame(transmitter, 10));
  ASSERT_TRUE(PublishFrame(transmitter, 11));

  // 2) Direct Transmit preserves caller MessageInfo.
  const PodChunkHeader header =
      transport::MakeImagePodChunkHeader(12ULL, 12ULL, 4, 4, 4, 1, 16);
  const std::vector<uint8_t> small_payload(16, 0x33);
  auto direct_msg = std::make_shared<PodMessage>(header, small_payload.data(),
                                                 small_payload.size());
  MessageInfo explicit_info(transmitter->id(), 77777ULL);
  explicit_info.set_channel_id(attr.channel_id());
  ASSERT_TRUE(transmitter->Transmit(direct_msg, explicit_info));

  // 3) Oversized loan fails with explicit error code + metric.
  LoanedMessage<PodMessage> oversized;
  EXPECT_FALSE(transmitter->Loan(transport::kIceoryxChunkPayloadCapacity + 1,
                                 &oversized));
  EXPECT_EQ(transmitter->last_error(),
            metrics::TransportError::kPayloadTooLarge);

  {
    std::unique_lock<std::mutex> lock(mutex);
    ASSERT_TRUE(cv.wait_for(lock, std::chrono::seconds(5),
                            [&]() { return received_info.size() == 3; }));
    EXPECT_EQ(received_info[0].sender_id(), transmitter->id());
    EXPECT_EQ(received_info[0].channel_id(), attr.channel_id());
    EXPECT_GT(received_info[0].seq_num(), 0U);
    EXPECT_EQ(received_info[1].sender_id(), transmitter->id());
    EXPECT_GT(received_info[1].seq_num(), received_info[0].seq_num());
    EXPECT_EQ(received_info[2].sender_id(), transmitter->id());
    EXPECT_EQ(received_info[2].channel_id(), attr.channel_id());
    EXPECT_EQ(received_info[2].seq_num(), 77777ULL);
  }

  const auto snap = metric->Snapshot();
  EXPECT_EQ(snap.transport_error_counts[static_cast<size_t>(
                metrics::TransportError::kPayloadTooLarge)],
            1U);
  EXPECT_EQ(snap.loan_ok_count, 2U);

  transmitter->Disable(receiver->attributes());
  receiver->Disable();
  metrics::Registry::Instance().Configure(metrics::Mode::Off);
}

TEST(PodZeroCopyStressTest, HybridLoanWithMixedReceiversReportsUnsupported) {
  const auto attr = MakeRole("pod_hybrid_mixed_" + std::to_string(::getpid()));
  auto transmitter = Transport::Instance()->CreateTransmitter<PodMessage>(
      attr, OptionalMode::HYBRID);
  ASSERT_NE(transmitter, nullptr);

  RoleAttributes same_proc_rx = attr;
  same_proc_rx.set_id(101);
  RoleAttributes diff_proc_rx = attr;
  diff_proc_rx.set_id(102);
  diff_proc_rx.set_process_id(attr.process_id() + 1);

  transmitter->Enable(same_proc_rx);
  transmitter->Enable(diff_proc_rx);

  LoanedMessage<PodMessage> loaned;
  EXPECT_FALSE(transmitter->Loan(128, &loaned));
  EXPECT_EQ(transmitter->last_error(), metrics::TransportError::kUnsupported);

  transmitter->Disable(same_proc_rx);
  transmitter->Disable(diff_proc_rx);
}

}  // namespace
}  // namespace cyber
}  // namespace apollo

int main(int argc, char** argv) {
  if (const char* test_tmpdir = std::getenv("TEST_TMPDIR")) {
    const auto lock_path =
        (std::filesystem::path(test_tmpdir) / "iceoryx_roudi.lock").string();
    std::ofstream lock_file(lock_path);
    if (!lock_file) {
      std::cerr << "failed to create iceoryx lock fixture: " << lock_path
                << '\n';
      return EXIT_FAILURE;
    }
    lock_file.close();
    std::filesystem::permissions(lock_path,
                                 std::filesystem::perms::owner_read |
                                     std::filesystem::perms::group_read |
                                     std::filesystem::perms::others_read);
    setenv("CYBER_ICEORYX_ROUDI_LOCK", lock_path.c_str(), 1);
  }
  // Size the 8 MiB Iceoryx mempool above the 24-frame burst queue plus pinned
  // slow-consumer and publisher loan chunks so bursts cannot exhaust the pool.
  setenv("CYBER_ICEORYX_MEMPOOL_CHUNK_COUNT", "32", 0);
  testing::InitGoogleTest(&argc, argv);
  apollo::cyber::Init(argv[0]);
  const int result = RUN_ALL_TESTS();
  apollo::cyber::Clear();
  return result;
}
