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

#include <algorithm>
#include <utility>

namespace apollo {
namespace cyber {
namespace transport {

GpuChannelSession::GpuChannelSession(uint64_t channel_id, NvSciBufPoolPtr pool,
                                     NvSciSyncEnginePtr sync_engine,
                                     uint64_t session_id)
    : channel_id_(channel_id),
      session_id_(session_id),
      pool_(std::move(pool)),
      sync_engine_(std::move(sync_engine)) {}

void GpuChannelSession::AttachMetrics(
    const std::shared_ptr<metrics::Endpoint>& metric) {
  std::lock_guard<std::mutex> lock(mutex_);
  metric_ = metric;
}

void GpuChannelSession::RecordError(metrics::TransportError error) {
  last_error_.store(error, std::memory_order_relaxed);
  if (error != metrics::TransportError::kOk && metric_) {
    metric_->RecordTransportError(error);
  }
}

GpuSessionStats GpuChannelSession::GetStats() const {
  std::lock_guard<std::mutex> lock(mutex_);
  GpuSessionStats stats;
  stats.consumers = consumers_.size();
  stats.in_flight_slots = in_flight_slots_.size();
  stats.quarantined_slots = quarantined_slots_.size();
  stats.pool_exhausted_events = pool_exhausted_events_;
  stats.no_consumer_drops = no_consumer_drops_;
  stats.cancel_rollbacks = cancel_rollbacks_;
  stats.consumer_lost_events = consumer_lost_events_;
  stats.quarantined_events = quarantined_events_;
  stats.stale_completions = stale_completions_;
  return stats;
}

int GpuChannelSession::AcquireSlot() {
  if (!pool_) {
    std::lock_guard<std::mutex> lock(mutex_);
    RecordError(metrics::TransportError::kNotEnabled);
    return -1;
  }
  for (size_t attempt = 0; attempt < pool_->GetSlotCount(); ++attempt) {
    const int slot_id = pool_->AcquireSlot();
    if (slot_id < 0) {
      std::lock_guard<std::mutex> lock(mutex_);
      ++pool_exhausted_events_;
      RecordError(metrics::TransportError::kPoolExhausted);
      return -1;
    }
    bool ready = true;
    if (sync_engine_) {
      for (const auto& fence : pool_->GetLastPostFences(slot_id)) {
        if (fence.IsValid() && !sync_engine_->IsFenceSignaled(fence)) {
          ready = false;
          break;
        }
      }
    }
    if (ready) {
      pool_->ClearPostFences(slot_id);
      last_error_.store(metrics::TransportError::kOk,
                        std::memory_order_relaxed);
      return slot_id;
    }
    pool_->ReleaseSlot(slot_id, NvSciSyncFence{});
  }
  std::lock_guard<std::mutex> lock(mutex_);
  ++pool_exhausted_events_;
  RecordError(metrics::TransportError::kPoolExhausted);
  return -1;
}

void* GpuChannelSession::GetDevicePtr(int slot_id) const {
  return pool_ ? pool_->GetDevicePtr(slot_id) : nullptr;
}

void GpuChannelSession::RegisterConsumer(uint64_t consumer_id) {
  std::lock_guard<std::mutex> lock(mutex_);
  consumers_.insert(consumer_id);
}

void GpuChannelSession::UnregisterConsumer(uint64_t consumer_id) {
  std::lock_guard<std::mutex> lock(mutex_);
  consumers_.erase(consumer_id);

  // Unregistration or lease expiry does not prove that the consumer's GPU
  // work has stopped. Preserve its ownership in quarantine until a completion
  // fence arrives; otherwise the slot must remain isolated.
  for (auto it = in_flight_slots_.begin(); it != in_flight_slots_.end();) {
    if (it->second.pending_consumers.count(consumer_id) == 0 || !pool_ ||
        !pool_->QuarantineSlot(it->first)) {
      ++it;
      continue;
    }
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    QuarantinedSlot quarantined;
    quarantined.slot_id = it->first;
    quarantined.seq_num = it->second.seq_num;
    quarantined.quarantine_timestamp_ns = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
    quarantined.pending_consumers = std::move(it->second.pending_consumers);
    quarantined_slots_.push_back(std::move(quarantined));
    ++consumer_lost_events_;
    ++quarantined_events_;
    if (metric_) {
      metric_->RecordGpuConsumerLost(1);
      metric_->RecordGpuQuarantine(1);
    }
    it = in_flight_slots_.erase(it);
  }
}

size_t GpuChannelSession::GetConsumerCount() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return consumers_.size();
}

bool GpuChannelSession::OnPublish(int slot_id, const NvSciSyncFence& prefence,
                                  GpuTransportPacket* out_packet,
                                  bool require_consumer) {
  if (!pool_ || slot_id < 0 || !out_packet) {
    std::lock_guard<std::mutex> lock(mutex_);
    RecordError(metrics::TransportError::kInvalidArgument);
    return false;
  }

  std::lock_guard<std::mutex> lock(mutex_);
  const auto now = std::chrono::steady_clock::now().time_since_epoch();
  const uint64_t now_ns = static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());

  const int32_t consumer_count = static_cast<int32_t>(consumers_.size());
  if (require_consumer && consumer_count == 0) {
    ++no_consumer_drops_;
    RecordError(metrics::TransportError::kNoConsumer);
    return false;
  }
  // If no consumers registered, mark ref_count = 1 so slot can be released
  // immediately
  const int32_t effective_ref = (consumer_count > 0) ? consumer_count : 1;

  if (!pool_->MarkInUse(slot_id, effective_ref)) {
    RecordError(metrics::TransportError::kInvalidArgument);
    return false;
  }
  last_error_.store(metrics::TransportError::kOk, std::memory_order_relaxed);

  seq_num_++;
  out_packet->channel_id = channel_id_;
  out_packet->session_id = session_id_;
  out_packet->slot_id = static_cast<uint32_t>(slot_id);
  out_packet->seq_num = seq_num_;
  out_packet->timestamp_ns = now_ns;
  out_packet->prefence = prefence;

  if (consumer_count == 0) {
    // No consumer waiting, immediately release the slot back to pool
    pool_->ReleaseSlot(slot_id, prefence);
    return true;
  }

  InFlightSlot flight;
  flight.slot_id = slot_id;
  flight.seq_num = seq_num_;
  flight.publish_timestamp_ns = now_ns;
  flight.pending_consumers = consumers_;
  flight.last_post_fence = prefence;
  in_flight_slots_[slot_id] = std::move(flight);

  return true;
}

bool GpuChannelSession::CancelPublish(int slot_id, uint64_t seq_num) {
  if (!pool_ || slot_id < 0 || seq_num == 0) {
    return false;
  }

  std::lock_guard<std::mutex> lock(mutex_);
  auto it = in_flight_slots_.find(slot_id);
  if (it == in_flight_slots_.end() || it->second.seq_num != seq_num) {
    return false;
  }

  const NvSciSyncFence rollback_fence = it->second.last_post_fence;
  for (size_t i = 0; i < it->second.pending_consumers.size(); ++i) {
    pool_->ReleaseSlot(slot_id, rollback_fence);
  }
  in_flight_slots_.erase(it);
  ++cancel_rollbacks_;
  if (metric_) {
    metric_->RecordGpuPublishRollback(1);
  }
  return true;
}

bool GpuChannelSession::OnCompletion(const GpuCompletionPacket& packet) {
  if (!pool_ || packet.channel_id != channel_id_ ||
      packet.session_id != session_id_ ||
      !packet.postfence.IsValid()) {
    std::lock_guard<std::mutex> lock(mutex_);
    ++stale_completions_;
    return false;
  }

  std::lock_guard<std::mutex> lock(mutex_);
  const int slot_id = static_cast<int>(packet.slot_id);
  auto it = in_flight_slots_.find(slot_id);
  if (it == in_flight_slots_.end()) {
    for (auto& quarantined : quarantined_slots_) {
      if (quarantined.slot_id == slot_id &&
          quarantined.seq_num == packet.seq_num &&
          quarantined.pending_consumers.erase(packet.consumer_id) > 0) {
        pool_->AddPostFence(slot_id, packet.postfence);
        return true;
      }
    }
    ++stale_completions_;
    return false;
  }

  // Enforce strict non-zero sequence matching to prevent race conditions
  if (packet.seq_num == 0 || it->second.seq_num == 0 ||
      packet.seq_num != it->second.seq_num) {
    ++stale_completions_;
    return false;
  }

  if (it->second.pending_consumers.erase(packet.consumer_id) == 0) {
    ++stale_completions_;
    return false;  // Already completed or unknown consumer
  }

  if (packet.postfence.IsValid()) {
    it->second.last_post_fence = packet.postfence;
    it->second.has_consumer_post_fence = true;
  }

  // Release one consumer reference on the underlying pool
  pool_->ReleaseSlot(slot_id, packet.postfence);

  if (it->second.pending_consumers.empty()) {
    in_flight_slots_.erase(it);
  }

  return true;
}

size_t GpuChannelSession::ReapHungSlots(uint64_t timeout_ns) {
  std::lock_guard<std::mutex> lock(mutex_);
  const auto now = std::chrono::steady_clock::now().time_since_epoch();
  const uint64_t now_ns = static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());

  size_t reaped = 0;
  for (auto it = in_flight_slots_.begin(); it != in_flight_slots_.end();) {
    if (now_ns > it->second.publish_timestamp_ns &&
        (now_ns - it->second.publish_timestamp_ns) >= timeout_ns) {
      if (!pool_ || !pool_->QuarantineSlot(it->first)) {
        ++it;
        continue;
      }
      QuarantinedSlot q;
      q.slot_id = it->first;
      q.seq_num = it->second.seq_num;
      q.quarantine_timestamp_ns = now_ns;
      q.pending_consumers = std::move(it->second.pending_consumers);
      quarantined_slots_.push_back(std::move(q));

      it = in_flight_slots_.erase(it);
      ++reaped;
      ++quarantined_events_;
      if (metric_) {
        metric_->RecordGpuQuarantine(1);
        metric_->RecordGpuFenceTimeout(1);
        metric_->RecordTransportError(metrics::TransportError::kFenceTimeout);
      }
    } else {
      ++it;
    }
  }
  return reaped;
}

size_t GpuChannelSession::RecoverQuarantinedSlots() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (!pool_) {
    return 0;
  }

  const auto now = std::chrono::steady_clock::now().time_since_epoch();
  const uint64_t now_ns = static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());

  size_t recovered = 0;
  for (auto it = quarantined_slots_.begin(); it != quarantined_slots_.end();) {
    bool safe_to_free = false;
    const bool grace_passed =
        (quarantine_grace_period_ns_ == 0) ||
        (now_ns >= it->quarantine_timestamp_ns &&
         (now_ns - it->quarantine_timestamp_ns) >= quarantine_grace_period_ns_);

    if (grace_passed && it->pending_consumers.empty() && sync_engine_) {
      safe_to_free = true;
      for (const auto& fence : pool_->GetLastPostFences(it->slot_id)) {
        if (!fence.IsValid() || !sync_engine_->IsFenceSignaled(fence)) {
          safe_to_free = false;
          break;
        }
      }
    }

    if (safe_to_free) {
      pool_->UnquarantineSlot(it->slot_id);
      it = quarantined_slots_.erase(it);
      ++recovered;
    } else {
      ++it;
    }
  }
  return recovered;
}

}  // namespace transport
}  // namespace cyber
}  // namespace apollo
