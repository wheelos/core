/******************************************************************************
 * Copyright 2025 WheelOS. All Rights Reserved.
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

#ifndef CYBER_TRANSPORT_ICEORYX_CHUNK_H_
#define CYBER_TRANSPORT_ICEORYX_CHUNK_H_

#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>

#include "cyber/message/message_traits.h"
#include "cyber/transport/message/message_info.h"
#include "cyber/transport/message/pod_message.h"

namespace apollo {
namespace cyber {
namespace transport {

// Keep 256 bytes of headroom so the full struct fits within the 8 MiB pool.
constexpr std::size_t kIceoryxChunkPayloadCapacity =
    (8u * 1024u * 1024u) - 256u;

struct alignas(8) IceoryxByteChunk {
  uint32_t payload_size;
  uint32_t has_message_info;
  uint64_t channel_id;
  uint64_t seq_num;
  char sender_id[ID_SIZE];
  char spare_id[ID_SIZE];
  std::array<uint8_t, kIceoryxChunkPayloadCapacity> payload;

  // Avoid zero-filling the entire 8 MiB payload on every Iceoryx loan().
  IceoryxByteChunk() noexcept
      : payload_size(0),
        has_message_info(0),
        channel_id(0),
        seq_num(0),
        sender_id{},
        spare_id{} {}
};

static_assert(std::is_trivially_copyable<IceoryxByteChunk>::value,
              "IceoryxByteChunk must stay trivially copyable");
static_assert(sizeof(IceoryxByteChunk) <= 8u * 1024u * 1024u,
              "IceoryxByteChunk must fit in the 8 MiB Iceoryx mempool");

inline void SetIceoryxChunkMessageInfo(const MessageInfo& info,
                                       IceoryxByteChunk* chunk) {
  if (chunk == nullptr) {
    return;
  }
  chunk->has_message_info = 1;
  chunk->channel_id = info.channel_id();
  chunk->seq_num = info.seq_num();
  std::memcpy(chunk->sender_id, info.sender_id().data(), ID_SIZE);
  std::memcpy(chunk->spare_id, info.spare_id().data(), ID_SIZE);
}

inline bool GetIceoryxChunkMessageInfo(const IceoryxByteChunk& chunk,
                                      MessageInfo* info) {
  if (info == nullptr || chunk.has_message_info == 0) {
    return false;
  }
  Identity sender(false);
  sender.set_data(chunk.sender_id);
  Identity spare(false);
  spare.set_data(chunk.spare_id);
  info->set_sender_id(sender);
  info->set_spare_id(spare);
  info->set_channel_id(chunk.channel_id);
  info->set_seq_num(chunk.seq_num);
  return true;
}

template <typename M>
inline bool EncodeMessageToIceoryxChunk(const M& message,
                                        IceoryxByteChunk* chunk) {
  if (chunk == nullptr) {
    return false;
  }
  const int byte_size = message::ByteSize(message);
  if (byte_size < 0 ||
      static_cast<std::size_t>(byte_size) > chunk->payload.size()) {
    return false;
  }
  if (byte_size > 0 &&
      !message::SerializeToArray(message, chunk->payload.data(), byte_size)) {
    return false;
  }
  chunk->payload_size = static_cast<uint32_t>(byte_size);
  return true;
}

inline bool EncodeMessageToIceoryxChunk(const PodMessage& message,
                                        IceoryxByteChunk* chunk) {
  if (chunk == nullptr || message.data() == nullptr ||
      message.size() > chunk->payload.size()) {
    return false;
  }
  chunk->payload_size = static_cast<uint32_t>(message.size());
  if (message.size() > 0) {
    std::memcpy(chunk->payload.data(), message.data(), message.size());
  }
  return true;
}

template <typename M>
inline bool DecodeMessageFromIceoryxChunk(const IceoryxByteChunk& chunk,
                                          M* message) {
  if (message == nullptr || chunk.payload_size > chunk.payload.size()) {
    return false;
  }
  if (chunk.payload_size == 0) {
    // RawMessage/PyMessageWrap::ParseFromArray reject size <= 0; use empty
    // ParseFromString (no heap allocation) so zero-length payloads round-trip.
    return message::ParseFromString(std::string(), message);
  }
  return message::ParseFromArray(chunk.payload.data(),
                                 static_cast<int>(chunk.payload_size), message);
}

template <typename M>
inline bool DecodeMessageFromIceoryxChunk(const IceoryxByteChunk& chunk,
                                          std::shared_ptr<void> owner,
                                          M* message) {
  (void)owner;
  return DecodeMessageFromIceoryxChunk(chunk, message);
}

inline bool DecodeMessageFromIceoryxChunk(const IceoryxByteChunk& chunk,
                                          std::shared_ptr<void> owner,
                                          PodMessage* message) {
  if (message == nullptr || chunk.payload_size > chunk.payload.size()) {
    return false;
  }
  return message->BorrowFromArray(chunk.payload.data(), chunk.payload_size,
                                  std::move(owner));
}

}  // namespace transport
}  // namespace cyber
}  // namespace apollo

#endif  // CYBER_TRANSPORT_ICEORYX_CHUNK_H_
