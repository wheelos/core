// Copyright 2025 WheelOS. All Rights Reserved.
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

#ifndef CYBER_TRANSPORT_TRANSMITTER_ICEORYX_TRANSMITTER_H_
#define CYBER_TRANSPORT_TRANSMITTER_ICEORYX_TRANSMITTER_H_

#include <functional>
#include <algorithm>
#include <memory>
#include <mutex>
#include <string>
#include <type_traits>
#include <utility>

#include "cyber/common/global_data.h"
#include "cyber/common/log.h"
#include "cyber/common/util.h"
#include "cyber/message/message_traits.h"
#include "cyber/transport/iceoryx_chunk.h"
#include "cyber/proto/transport_conf.pb.h"
#include "cyber/transport/iceoryx_runtime.h"
#include "cyber/transport/shm/profile.h"
#include "cyber/transport/transmitter/transmitter.h"
#include "iceoryx_posh/capro/service_description.hpp"
#include "iceoryx_posh/popo/publisher.hpp"
#include "iceoryx_posh/popo/publisher_options.hpp"

namespace apollo {
namespace cyber {
namespace transport {

namespace {

inline iox::capro::ServiceDescription MakeIceoryxTxServiceDescription(
    const RoleAttributes& attr) {
  const iox::capro::IdString_t service{iox::TruncateToCapacity,
                                       std::to_string(attr.channel_id()).c_str()};
  const iox::capro::IdString_t instance{iox::TruncateToCapacity, "cyber"};
  const iox::capro::IdString_t event{
      iox::TruncateToCapacity,
      std::to_string(common::Hash(attr.channel_name())).c_str()};
  return {service, instance, event};
}

inline iox::popo::PublisherOptions BuildPublisherOptions(
    const RoleAttributes& attr) {
  iox::popo::PublisherOptions options;
  const auto depth = static_cast<uint64_t>(
      std::max<int64_t>(1, attr.qos_profile().depth()));
  const bool transient_local =
      attr.qos_profile().durability() ==
      apollo::cyber::proto::QosDurabilityPolicy::DURABILITY_TRANSIENT_LOCAL;
  options.historyCapacity = transient_local ? depth : 0;
  if (!common::GlobalData::Instance()->Config().has_transport_conf()) {
    options.subscriberTooSlowPolicy =
        iox::popo::ConsumerTooSlowPolicy::DISCARD_OLDEST_DATA;
    return options;
  }
  const auto policy = common::GlobalData::Instance()
                          ->Config()
                          .transport_conf()
                          .slow_consumer_policy();
  if (policy == apollo::cyber::proto::DROP) {
    // Iceoryx does not offer discard-newest; log explicitly instead of a dead switch.
    static std::once_flag warn_once;
    std::call_once(warn_once, []() {
      AWARN << "Iceoryx maps slow_consumer_policy=DROP to "
               "DISCARD_OLDEST_DATA (discard-newest is unsupported)";
    });
  }
  options.subscriberTooSlowPolicy =
      iox::popo::ConsumerTooSlowPolicy::DISCARD_OLDEST_DATA;
  return options;
}

class IceoryxLoanAttachment : public LoanAttachment {
 public:
  using Sample = iox::popo::Sample<IceoryxByteChunk>;

  explicit IceoryxLoanAttachment(Sample&& sample)
      : sample_(std::make_unique<Sample>(std::move(sample))) {}

  uint8_t* data() {
    return sample_ == nullptr ? nullptr : sample_->get()->payload.data();
  }

  std::size_t capacity() const {
    return sample_ == nullptr ? 0 : sample_->get()->payload.size();
  }

  bool Publish(std::size_t size, const MessageInfo& msg_info) {
    if (published_ || sample_ == nullptr || size > capacity()) {
      return false;
    }
    SetIceoryxChunkMessageInfo(msg_info, sample_->get());
    sample_->get()->payload_size = static_cast<uint32_t>(size);
    sample_->publish();
    sample_.reset();
    published_ = true;
    return true;
  }

 private:
  std::unique_ptr<Sample> sample_;
  bool published_ = false;
};

}  // namespace

template <typename M>
class IceoryxTransmitter : public Transmitter<M> {
 public:
  using MessagePtr = std::shared_ptr<M>;

  explicit IceoryxTransmitter(const RoleAttributes& attr)
      : Transmitter<M>(attr),
        runtime_bootstrap_(attr),
        service_(MakeIceoryxTxServiceDescription(attr)),
        publisher_(service_, BuildPublisherOptions(attr)) {}

  ~IceoryxTransmitter() override { Disable(); }

  void Enable() override { this->enabled_ = true; }

  void Disable() override { this->enabled_ = false; }

  bool Transmit(const MessagePtr& msg, const MessageInfo& msg_info) override {
    if (!this->enabled_) {
      this->RecordError(TransportError::kNotEnabled);
      return false;
    }
    if (msg == nullptr) {
      this->RecordError(TransportError::kInvalidArgument);
      return false;
    }
    if (!message::HasSerializer<M>::value) {
      this->RecordError(TransportError::kUnsupported);
      return false;
    }
    const auto byte_size = message::ByteSize(*msg);
    if (byte_size < 0) {
      this->RecordError(TransportError::kSerializationFailed);
      return false;
    }
    if (static_cast<std::size_t>(byte_size) > kIceoryxChunkPayloadCapacity) {
      this->RecordError(TransportError::kPayloadTooLarge);
      AWARN << "Iceoryx payload exceeds capacity: channel="
            << this->attr_.channel_name() << " size=" << byte_size
            << " max=" << kIceoryxChunkPayloadCapacity;
      return false;
    }
    TransportProfileRecorder::Instance()->Record(
        this->attr_.channel_id(), static_cast<std::size_t>(byte_size));
    MessageInfo wire_info = msg_info;
    wire_info.set_channel_id(this->attr_.channel_id());
    auto loan_result = publisher_.loan();
    if (loan_result.has_error()) {
      const bool embedded_dead =
          !IsExternalIceoryxRouDiConfigured() &&
          g_iceoryx_roudi_child_pid > 0 && !IsEmbeddedIceoryxRouDiAlive();
      this->RecordError(embedded_dead ? TransportError::kBackendDisconnected
                                      : TransportError::kPoolExhausted);
      return false;
    }
    auto sample = std::move(loan_result).value();
    SetIceoryxChunkMessageInfo(wire_info, sample.get());
    if (!EncodeMessageToIceoryxChunk(*msg, sample.get())) {
      // Sample drops unpublished when going out of scope.
      this->RecordError(TransportError::kSerializationFailed);
      return false;
    }
    sample.publish();
    this->RecordError(TransportError::kOk);
    return true;
  }

  bool IsLoanSupported() const override { return true; }

  bool Loan(std::size_t size, LoanedMessage<M>* loaned_msg) override {
    if (!this->enabled_) {
      this->RecordError(TransportError::kNotEnabled);
      return false;
    }
    if (loaned_msg == nullptr) {
      this->RecordError(TransportError::kInvalidArgument);
      return false;
    }
    if (size > kIceoryxChunkPayloadCapacity) {
      this->RecordError(TransportError::kPayloadTooLarge);
      AWARN << "Iceoryx loan exceeds capacity: channel="
            << this->attr_.channel_name() << " size=" << size
            << " max=" << kIceoryxChunkPayloadCapacity;
      return false;
    }
    auto loan_result = publisher_.loan();
    if (loan_result.has_error()) {
      const bool embedded_dead =
          !IsExternalIceoryxRouDiConfigured() &&
          g_iceoryx_roudi_child_pid > 0 && !IsEmbeddedIceoryxRouDiAlive();
      this->RecordError(embedded_dead ? TransportError::kBackendDisconnected
                                      : TransportError::kPoolExhausted);
      return false;
    }
    auto sample = std::move(loan_result).value();
    auto attachment =
        std::make_shared<IceoryxLoanAttachment>(std::move(sample));
    loaned_msg->SetBuffer(attachment->data(), attachment->capacity());
    loaned_msg->SetAttachment(attachment);
    if (!loaned_msg->valid()) {
      this->RecordError(TransportError::kPoolExhausted);
      return false;
    }
    this->RecordError(TransportError::kOk);
    return true;
  }

  bool Publish(LoanedMessage<M>&& loaned_msg) override {
    if (!loaned_msg.valid()) {
      this->RecordError(TransportError::kInvalidArgument);
      return false;
    }
    auto attachment =
        std::dynamic_pointer_cast<IceoryxLoanAttachment>(loaned_msg.attachment_);
    if (attachment == nullptr) {
      this->RecordError(TransportError::kInvalidArgument);
      return false;
    }
    MessageInfo info(this->id_, this->NextSeqNum());
    info.set_channel_id(this->attr_.channel_id());
    if (!attachment->Publish(loaned_msg.size(), info)) {
      this->RecordError(TransportError::kPayloadTooLarge);
      return false;
    }
    loaned_msg.Reset();
    this->RecordLoanSuccess(false);
    return true;
  }

 private:
  struct RuntimeBootstrap {
    explicit RuntimeBootstrap(const RoleAttributes& attr) {
      EnsureIceoryxRuntime(attr);
    }
  };

  RuntimeBootstrap runtime_bootstrap_;
  iox::capro::ServiceDescription service_;
  iox::popo::Publisher<IceoryxByteChunk> publisher_;
};

}  // namespace transport
}  // namespace cyber
}  // namespace apollo

#endif  // CYBER_TRANSPORT_TRANSMITTER_ICEORYX_TRANSMITTER_H_
