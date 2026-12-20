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

#include "cyber/transport/nvsci/gpu_channel_session.h"

#include <gtest/gtest.h>

namespace apollo {
namespace cyber {
namespace transport {

TEST(GpuChannelSessionTest, FanoutAndCompletion) {
  NvSciBufPoolConfig config;
  config.slot_count = 2;
  config.slot_size = 1024;
  auto pool = std::make_shared<NvSciBufPool>(config);
  ASSERT_TRUE(pool->Initialize());

  auto sync_engine = std::make_shared<NvSciSyncEngine>(1);
  GpuChannelSession session(1001, pool, sync_engine);

  // Register 2 consumers (1:2 fanout)
  session.RegisterConsumer(201);
  session.RegisterConsumer(202);
  EXPECT_EQ(session.GetConsumerCount(), 2);

  int slot = pool->AcquireSlot();
  EXPECT_EQ(slot, 0);

  NvSciSyncFence prefence = sync_engine->GenerateSignalFence(nullptr);
  GpuTransportPacket packet;
  EXPECT_TRUE(session.OnPublish(slot, prefence, &packet));
  EXPECT_EQ(packet.channel_id, 1001);
  EXPECT_EQ(packet.slot_id, 0);
  EXPECT_EQ(pool->GetSlotState(0), SlotState::IN_USE);

  // First consumer completes
  GpuCompletionPacket comp1;
  comp1.channel_id = 1001;
  comp1.slot_id = 0;
  comp1.seq_num = packet.seq_num;
  comp1.consumer_id = 201;
  comp1.postfence = sync_engine->GenerateSignalFence(nullptr);

  EXPECT_TRUE(session.OnCompletion(comp1));
  // Slot should still be IN_USE because consumer 202 has not completed
  EXPECT_EQ(pool->GetSlotState(0), SlotState::IN_USE);

  // Second consumer completes
  GpuCompletionPacket comp2;
  comp2.channel_id = 1001;
  comp2.slot_id = 0;
  comp2.seq_num = packet.seq_num;
  comp2.consumer_id = 202;
  comp2.postfence = sync_engine->GenerateSignalFence(nullptr);

  EXPECT_TRUE(session.OnCompletion(comp2));
  // Now slot should return to FREE
  EXPECT_EQ(pool->GetSlotState(0), SlotState::FREE);
}

TEST(GpuChannelSessionTest, PublishCanRequireRegisteredConsumer) {
  NvSciBufPoolConfig config;
  config.slot_count = 1;
  config.slot_size = 1024;
  auto pool = std::make_shared<NvSciBufPool>(config);
  ASSERT_TRUE(pool->Initialize());

  auto sync_engine = std::make_shared<NvSciSyncEngine>(20);
  GpuChannelSession session(1007, pool, sync_engine);
  GpuTransportPacket packet;

  int slot = session.AcquireSlot();
  ASSERT_EQ(slot, 0);
  const auto producer_fence = sync_engine->GenerateSignalFence(nullptr);
  ASSERT_TRUE(producer_fence.IsValid());
  EXPECT_FALSE(session.OnPublish(slot, producer_fence, &packet, true));
  EXPECT_EQ(pool->GetSlotState(slot), SlotState::LOANED);
  ASSERT_TRUE(pool->ReleaseSlot(slot, producer_fence));
  sync_engine->MarkFenceCompleted(producer_fence.fence_id);

  slot = session.AcquireSlot();
  ASSERT_EQ(slot, 0);
  EXPECT_TRUE(session.OnPublish(slot, producer_fence, &packet));
  EXPECT_EQ(pool->GetSlotState(slot), SlotState::FREE);

  session.RegisterConsumer(800);
  session.UnregisterConsumer(800);
  slot = session.AcquireSlot();
  ASSERT_EQ(slot, 0);
  EXPECT_FALSE(session.OnPublish(slot, producer_fence, &packet, true));
  ASSERT_TRUE(pool->ReleaseSlot(slot, NvSciSyncFence{}));

  session.RegisterConsumer(801);
  slot = session.AcquireSlot();
  ASSERT_EQ(slot, 0);
  ASSERT_TRUE(session.OnPublish(slot, producer_fence, &packet, true));
  EXPECT_EQ(pool->GetSlotState(slot), SlotState::IN_USE);

  GpuCompletionPacket completion;
  completion.channel_id = session.channel_id();
  completion.slot_id = static_cast<uint32_t>(slot);
  completion.seq_num = packet.seq_num;
  completion.consumer_id = 801;
  completion.postfence = sync_engine->GenerateSignalFence(nullptr);
  ASSERT_TRUE(session.OnCompletion(completion));
  EXPECT_EQ(pool->GetSlotState(slot), SlotState::FREE);
}

TEST(GpuChannelSessionTest, DelayedFanoutCompletionsGateMultipleSlots) {
  NvSciBufPoolConfig config;
  config.slot_count = 2;
  config.slot_size = 1024;
  auto pool = std::make_shared<NvSciBufPool>(config);
  ASSERT_TRUE(pool->Initialize());

  auto sync_engine = std::make_shared<NvSciSyncEngine>(21);
  GpuChannelSession session(1008, pool, sync_engine);
  session.RegisterConsumer(901);
  session.RegisterConsumer(902);

  const int first_slot = session.AcquireSlot();
  const int second_slot = session.AcquireSlot();
  ASSERT_EQ(first_slot, 0);
  ASSERT_EQ(second_slot, 1);
  GpuTransportPacket first_packet;
  GpuTransportPacket second_packet;
  ASSERT_TRUE(session.OnPublish(
      first_slot, sync_engine->GenerateSignalFence(nullptr), &first_packet));
  ASSERT_TRUE(session.OnPublish(
      second_slot, sync_engine->GenerateSignalFence(nullptr), &second_packet));
  EXPECT_EQ(session.AcquireSlot(), -1);

  auto complete_for = [&](const GpuTransportPacket& packet,
                          uint64_t consumer_id, NvSciSyncFence* postfence) {
    GpuCompletionPacket completion;
    completion.channel_id = session.channel_id();
    completion.slot_id = packet.slot_id;
    completion.seq_num = packet.seq_num;
    completion.consumer_id = consumer_id;
    completion.postfence = sync_engine->GenerateSignalFence(nullptr);
    *postfence = completion.postfence;
    return session.OnCompletion(completion);
  };

  NvSciSyncFence first_reader_first_slot;
  NvSciSyncFence first_reader_second_slot;
  EXPECT_TRUE(complete_for(first_packet, 901, &first_reader_first_slot));
  EXPECT_TRUE(complete_for(second_packet, 901, &first_reader_second_slot));
  EXPECT_EQ(pool->GetSlotState(first_slot), SlotState::IN_USE);
  EXPECT_EQ(pool->GetSlotState(second_slot), SlotState::IN_USE);

  NvSciSyncFence second_reader_first_slot;
  EXPECT_TRUE(complete_for(first_packet, 902, &second_reader_first_slot));
  EXPECT_EQ(pool->GetSlotState(first_slot), SlotState::FREE);
  EXPECT_EQ(pool->GetSlotState(second_slot), SlotState::IN_USE);
  EXPECT_EQ(session.AcquireSlot(), -1);

  sync_engine->MarkFenceCompleted(first_reader_first_slot.fence_id);
  sync_engine->MarkFenceCompleted(second_reader_first_slot.fence_id);
  const int first_reused_slot = session.AcquireSlot();
  ASSERT_EQ(first_reused_slot, first_slot);

  NvSciSyncFence second_reader_second_slot;
  EXPECT_TRUE(complete_for(second_packet, 902, &second_reader_second_slot));
  EXPECT_EQ(pool->GetSlotState(second_slot), SlotState::FREE);
  EXPECT_EQ(session.AcquireSlot(), -1);

  sync_engine->MarkFenceCompleted(first_reader_second_slot.fence_id);
  sync_engine->MarkFenceCompleted(second_reader_second_slot.fence_id);
  const int second_reused_slot = session.AcquireSlot();
  ASSERT_EQ(second_reused_slot, second_slot);
  ASSERT_TRUE(pool->ReleaseSlot(first_reused_slot, NvSciSyncFence{}));
  ASSERT_TRUE(pool->ReleaseSlot(second_reused_slot, NvSciSyncFence{}));
}

TEST(GpuChannelSessionTest, ReapHungConsumer) {
  NvSciBufPoolConfig config;
  config.slot_count = 1;
  config.slot_size = 1024;
  auto pool = std::make_shared<NvSciBufPool>(config);
  ASSERT_TRUE(pool->Initialize());

  auto sync_engine = std::make_shared<NvSciSyncEngine>(1);
  GpuChannelSession session(1002, pool, sync_engine);

  session.RegisterConsumer(301);
  int slot = pool->AcquireSlot();
  EXPECT_EQ(slot, 0);

  GpuTransportPacket packet;
  NvSciSyncFence prefence = sync_engine->GenerateSignalFence(nullptr);
  EXPECT_TRUE(session.OnPublish(slot, prefence, &packet));
  EXPECT_EQ(pool->GetSlotState(0), SlotState::IN_USE);

  // Immediate reap with 10s timeout should reap 0 slots
  EXPECT_EQ(session.ReapHungSlots(10000000000ULL), 0);
  EXPECT_EQ(pool->GetSlotState(0), SlotState::IN_USE);

  // Reap with 0 timeout (immediate expiration) -> slot is quarantined safely
  EXPECT_EQ(session.ReapHungSlots(0), 1);
  EXPECT_EQ(pool->GetSlotState(0), SlotState::QUARANTINED);

  // Before fence completion, slot cannot be recovered
  EXPECT_EQ(session.RecoverQuarantinedSlots(), 0);
  EXPECT_EQ(pool->GetSlotState(0), SlotState::QUARANTINED);

  // A producer fence does not prove that the consumer stopped reading.
  sync_engine->MarkFenceCompleted(prefence.fence_id);
  EXPECT_EQ(session.RecoverQuarantinedSlots(), 0);

  GpuCompletionPacket completion;
  completion.channel_id = session.channel_id();
  completion.slot_id = static_cast<uint32_t>(slot);
  completion.seq_num = packet.seq_num;
  completion.consumer_id = 301;
  completion.postfence = sync_engine->GenerateSignalFence(nullptr);
  ASSERT_TRUE(session.OnCompletion(completion));
  sync_engine->MarkFenceCompleted(completion.postfence.fence_id);

  // Recover only after the consumer completion fence is signaled.
  EXPECT_EQ(session.RecoverQuarantinedSlots(), 1);
  EXPECT_EQ(pool->GetSlotState(0), SlotState::FREE);
}

TEST(GpuChannelSessionTest, StrictSequenceMatchingRejectsStaleCompletions) {
  NvSciBufPoolConfig config;
  config.slot_count = 1;
  config.slot_size = 1024;
  auto pool = std::make_shared<NvSciBufPool>(config);
  ASSERT_TRUE(pool->Initialize());

  auto sync_engine = std::make_shared<NvSciSyncEngine>(1);
  GpuChannelSession session(1003, pool, sync_engine);

  session.RegisterConsumer(401);
  int slot = pool->AcquireSlot();
  EXPECT_EQ(slot, 0);

  GpuTransportPacket packet;
  NvSciSyncFence prefence = sync_engine->GenerateSignalFence(nullptr);
  EXPECT_TRUE(session.OnPublish(slot, prefence, &packet));
  EXPECT_GT(packet.seq_num, 0);

  // Stale completion with seq_num = 0 or old seq_num must be rejected
  GpuCompletionPacket stale_comp;
  stale_comp.channel_id = 1003;
  stale_comp.slot_id = 0;
  stale_comp.seq_num = 0;  // zero / uninitialized seq_num
  stale_comp.consumer_id = 401;
  EXPECT_FALSE(session.OnCompletion(stale_comp));
  EXPECT_EQ(pool->GetSlotState(0), SlotState::IN_USE);

  stale_comp.seq_num = packet.seq_num + 999;  // wrong seq_num
  EXPECT_FALSE(session.OnCompletion(stale_comp));
  EXPECT_EQ(pool->GetSlotState(0), SlotState::IN_USE);

  // Correct seq_num completes normally
  stale_comp.seq_num = packet.seq_num;
  stale_comp.postfence = sync_engine->GenerateSignalFence(nullptr);
  EXPECT_TRUE(session.OnCompletion(stale_comp));
  EXPECT_EQ(pool->GetSlotState(0), SlotState::FREE);
}

TEST(GpuChannelSessionTest, CancelPublishReleasesEveryConsumerReference) {
  NvSciBufPoolConfig config;
  config.slot_count = 1;
  config.slot_size = 1024;
  auto pool = std::make_shared<NvSciBufPool>(config);
  ASSERT_TRUE(pool->Initialize());

  auto sync_engine = std::make_shared<NvSciSyncEngine>(1);
  GpuChannelSession session(1004, pool, sync_engine);
  session.RegisterConsumer(501);
  session.RegisterConsumer(502);

  const int slot = session.AcquireSlot();
  ASSERT_EQ(slot, 0);
  GpuTransportPacket packet;
  ASSERT_TRUE(session.OnPublish(slot, sync_engine->GenerateSignalFence(nullptr),
                                &packet));
  ASSERT_EQ(pool->GetSlotState(slot), SlotState::IN_USE);

  EXPECT_TRUE(session.CancelPublish(slot, packet.seq_num));
  EXPECT_EQ(pool->GetSlotState(slot), SlotState::FREE);
  EXPECT_FALSE(session.CancelPublish(slot, packet.seq_num));
}

TEST(GpuChannelSessionTest, ReusesSlotOnlyAfterPostFenceCompletes) {
  NvSciBufPoolConfig config;
  config.slot_count = 1;
  config.slot_size = 1024;
  auto pool = std::make_shared<NvSciBufPool>(config);
  ASSERT_TRUE(pool->Initialize());

  auto sync_engine = std::make_shared<NvSciSyncEngine>(18);
  GpuChannelSession session(1006, pool, sync_engine);
  session.RegisterConsumer(701);

  const int slot = session.AcquireSlot();
  ASSERT_EQ(slot, 0);
  GpuTransportPacket packet;
  ASSERT_TRUE(session.OnPublish(
      slot, sync_engine->GenerateSignalFence(nullptr), &packet));

  GpuCompletionPacket completion;
  completion.channel_id = session.channel_id();
  completion.slot_id = static_cast<uint32_t>(slot);
  completion.seq_num = packet.seq_num;
  completion.consumer_id = 701;
  completion.postfence = sync_engine->GenerateSignalFence(nullptr);
  ASSERT_TRUE(session.OnCompletion(completion));
  ASSERT_EQ(pool->GetSlotState(slot), SlotState::FREE);

  EXPECT_EQ(session.AcquireSlot(), -1);
  sync_engine->MarkFenceCompleted(completion.postfence.fence_id);
  EXPECT_EQ(session.AcquireSlot(), slot);
}

TEST(GpuChannelSessionTest, ConsumerUnregisterQuarantinesInFlightSlot) {
  NvSciBufPoolConfig config;
  config.slot_count = 1;
  config.slot_size = 1024;
  auto pool = std::make_shared<NvSciBufPool>(config);
  ASSERT_TRUE(pool->Initialize());
  auto sync_engine = std::make_shared<NvSciSyncEngine>(17);
  GpuChannelSession session(1005, pool, sync_engine);

  session.RegisterConsumer(601);
  const int first_slot = session.AcquireSlot();
  ASSERT_EQ(first_slot, 0);
  GpuTransportPacket first_packet;
  ASSERT_TRUE(session.OnPublish(
      first_slot, sync_engine->GenerateSignalFence(nullptr), &first_packet));

  // Unregister/lease expiry alone cannot prove the consumer GPU stopped.
  session.UnregisterConsumer(601);
  EXPECT_EQ(pool->GetSlotState(first_slot), SlotState::QUARANTINED);
  EXPECT_EQ(session.AcquireSlot(), -1);

  GpuCompletionPacket completion;
  completion.channel_id = session.channel_id();
  completion.slot_id = 0;
  completion.seq_num = first_packet.seq_num;
  completion.consumer_id = 601;
  completion.postfence = sync_engine->GenerateSignalFence(nullptr);
  ASSERT_TRUE(session.OnCompletion(completion));
  sync_engine->MarkFenceCompleted(completion.postfence.fence_id);
  EXPECT_EQ(session.RecoverQuarantinedSlots(), 1);
  EXPECT_EQ(pool->GetSlotState(0), SlotState::FREE);
}

TEST(GpuChannelSessionTest, ExportsErrorsStatsAndMetrics) {
  metrics::Registry::Instance().Configure(metrics::Mode::Basic);
  auto metric =
      metrics::Registry::Instance().RegisterWriter("/gpu/stats", "gpu_node");
  ASSERT_TRUE(metric);

  NvSciBufPoolConfig config;
  config.slot_count = 1;
  config.slot_size = 1024;
  auto pool = std::make_shared<NvSciBufPool>(config);
  ASSERT_TRUE(pool->Initialize());
  auto sync_engine = std::make_shared<NvSciSyncEngine>(31);
  GpuChannelSession session(2001, pool, sync_engine);
  session.AttachMetrics(metric);

  // Pool exhaustion on second acquire.
  const int slot = session.AcquireSlot();
  ASSERT_EQ(slot, 0);
  EXPECT_EQ(session.AcquireSlot(), -1);
  EXPECT_EQ(session.last_error(), metrics::TransportError::kPoolExhausted);

  // require_consumer rejects publish cleanly.
  GpuTransportPacket packet;
  const auto prefence = sync_engine->GenerateSignalFence(nullptr);
  EXPECT_FALSE(session.OnPublish(slot, prefence, &packet, true));
  EXPECT_EQ(session.last_error(), metrics::TransportError::kNoConsumer);

  // Register consumer, publish, cancel publish.
  session.RegisterConsumer(901);
  ASSERT_TRUE(session.OnPublish(slot, prefence, &packet, true));
  EXPECT_TRUE(session.CancelPublish(slot, packet.seq_num));
  // Mark the rollback fence signaled before re-acquiring the slot.
  sync_engine->MarkFenceCompleted(prefence.fence_id);

  // Unregister consumer while in-flight triggers quarantine + consumer_lost.
  const int slot2 = session.AcquireSlot();
  ASSERT_EQ(slot2, 0);
  ASSERT_TRUE(session.OnPublish(slot2, prefence, &packet, true));
  session.UnregisterConsumer(901);

  const auto stats = session.GetStats();
  EXPECT_EQ(stats.no_consumer_drops, 1U);
  EXPECT_EQ(stats.pool_exhausted_events, 1U);
  EXPECT_EQ(stats.cancel_rollbacks, 1U);
  EXPECT_EQ(stats.consumer_lost_events, 1U);
  EXPECT_EQ(stats.quarantined_events, 1U);
  EXPECT_EQ(stats.quarantined_slots, 1U);

  const auto snap = metric->Snapshot();
  EXPECT_EQ(snap.transport_error_counts[static_cast<size_t>(
                metrics::TransportError::kNoConsumer)],
            1U);
  EXPECT_EQ(snap.transport_error_counts[static_cast<size_t>(
                metrics::TransportError::kPoolExhausted)],
            1U);
  EXPECT_EQ(snap.gpu_publish_rollback_count, 1U);
  EXPECT_EQ(snap.gpu_consumer_lost_count, 1U);
  EXPECT_EQ(snap.gpu_quarantine_count, 1U);
  metrics::Registry::Instance().Configure(metrics::Mode::Off);
}

}  // namespace transport
}  // namespace cyber
}  // namespace apollo
