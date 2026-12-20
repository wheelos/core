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

#include "cyber/transport/iceoryx_chunk.h"

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "gtest/gtest.h"

#include "cyber/message/raw_message.h"
#include "cyber/transport/message/message_info.h"
#include "cyber/transport/message/pod_message.h"

namespace apollo {
namespace cyber {
namespace transport {
namespace {

using message::RawMessage;

TEST(IceoryxChunkTest, PreservesMessageInfoRoundTrip) {
  auto chunk = std::make_unique<IceoryxByteChunk>();
  Identity sender(false);
  Identity spare(false);
  sender.set_data("ABCDEFGH");
  spare.set_data("12345678");
  MessageInfo tx_info(sender, 424242ULL, spare);
  tx_info.set_channel_id(987654321ULL);

  SetIceoryxChunkMessageInfo(tx_info, chunk.get());
  MessageInfo rx_info;
  EXPECT_TRUE(GetIceoryxChunkMessageInfo(*chunk, &rx_info));
  EXPECT_EQ(rx_info.sender_id(), sender);
  EXPECT_EQ(rx_info.spare_id(), spare);
  EXPECT_EQ(rx_info.channel_id(), 987654321ULL);
  EXPECT_EQ(rx_info.seq_num(), 424242ULL);
}

TEST(IceoryxChunkTest, DirectEncodePreservesEmbeddedNullBytes) {
  auto chunk = std::make_unique<IceoryxByteChunk>();
  const std::string payload("ab\0cd\0\0ef", 9);
  RawMessage tx_msg(payload);
  ASSERT_TRUE(EncodeMessageToIceoryxChunk(tx_msg, chunk.get()));
  EXPECT_EQ(chunk->payload_size, payload.size());

  RawMessage rx_msg;
  ASSERT_TRUE(DecodeMessageFromIceoryxChunk(*chunk, &rx_msg));
  EXPECT_EQ(rx_msg.message, payload);
}

TEST(IceoryxChunkTest, DirectEncodePreservesEmptyRawMessage) {
  auto chunk = std::make_unique<IceoryxByteChunk>();
  RawMessage tx_msg("");
  ASSERT_TRUE(EncodeMessageToIceoryxChunk(tx_msg, chunk.get()));
  EXPECT_EQ(chunk->payload_size, 0U);

  RawMessage rx_msg("stale");
  ASSERT_TRUE(DecodeMessageFromIceoryxChunk(*chunk, &rx_msg));
  EXPECT_TRUE(rx_msg.message.empty());
}

TEST(IceoryxChunkTest, RejectsOversizedPayloadWithExplicitError) {
  auto chunk = std::make_unique<IceoryxByteChunk>();
  std::string huge(kIceoryxChunkPayloadCapacity + 1, 'x');
  RawMessage tx_msg(huge);
  EXPECT_FALSE(EncodeMessageToIceoryxChunk(tx_msg, chunk.get()));
}

TEST(IceoryxChunkTest, PodBorrowPreservesHeaderAndPayloadZeroCopy) {
  auto chunk = std::make_unique<IceoryxByteChunk>();
  const std::vector<uint8_t> bytes = {0x10, 0x00, 0x20, 0xFF};
  const PodChunkHeader header = MakeImagePodChunkHeader(
      12345ULL, 77ULL, 2, 2, 2, 1, static_cast<uint32_t>(bytes.size()));
  PodMessage tx_pod(header, bytes.data(), bytes.size());
  ASSERT_TRUE(EncodeMessageToIceoryxChunk(tx_pod, chunk.get()));

  auto owner = std::shared_ptr<void>(chunk.get(), [](void*) {});
  PodMessage rx_pod;
  ASSERT_TRUE(DecodeMessageFromIceoryxChunk(*chunk, owner, &rx_pod));
  EXPECT_TRUE(rx_pod.is_borrowed());
  const auto view = rx_pod.View();
  EXPECT_EQ(view.header.frame_id, 77ULL);
  EXPECT_EQ(view.header.timestamp_ns, 12345ULL);
  ASSERT_EQ(view.payload_size, bytes.size());
  EXPECT_EQ(0, std::memcmp(view.payload, bytes.data(), bytes.size()));
}

TEST(IceoryxChunkTest, ChunkRemainsWithinEightMiBMempoolBudget) {
  EXPECT_LE(sizeof(IceoryxByteChunk), 8u * 1024u * 1024u);
}

}  // namespace
}  // namespace transport
}  // namespace cyber
}  // namespace apollo
