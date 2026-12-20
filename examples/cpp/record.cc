/******************************************************************************
 * Copyright 2018 The Apollo Authors. All Rights Reserved.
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

#include <iostream>
#include <string>

#include "cyber/proto/record.pb.h"

#include "cyber/cyber.h"
#include "cyber/message/raw_message.h"
#include "cyber/record/record_message.h"
#include "cyber/record/record_reader.h"
#include "cyber/record/record_writer.h"

using apollo::cyber::message::RawMessage;
using ::apollo::cyber::record::RecordMessage;
using ::apollo::cyber::record::RecordReader;
using ::apollo::cyber::record::RecordWriter;

const char CHANNEL_NAME_1[] = "/test/channel1";
const char MESSAGE_TYPE_1[] = "apollo.cyber.proto.Test";
const char PROTO_DESC[] = "1234567890";

bool test_write(const std::string& writefile) {
  RecordWriter writer;
  writer.SetSizeOfFileSegmentation(0);
  writer.SetIntervalOfFileSegmentation(0);
  if (!writer.Open(writefile)) {
    AERROR << "open record file failed: " << writefile;
    return false;
  }
  if (!writer.WriteChannel(CHANNEL_NAME_1, MESSAGE_TYPE_1, PROTO_DESC)) {
    AERROR << "write channel failed: " << CHANNEL_NAME_1;
    writer.Close();
    return false;
  }
  for (uint32_t i = 0; i < 100; ++i) {
    auto msg = std::make_shared<RawMessage>("abc" + std::to_string(i));
    if (!writer.WriteMessage(CHANNEL_NAME_1, msg, 888 + i)) {
      AERROR << "write message[" << i << "] failed";
      writer.Close();
      return false;
    }
  }
  writer.Close();
  return true;
}

bool test_read(const std::string& readfile) {
  RecordReader reader(readfile);
  RecordMessage message;
  uint64_t msg_count = reader.GetMessageNumber(CHANNEL_NAME_1);
  AINFO << "MSGTYPE: " << reader.GetMessageType(CHANNEL_NAME_1);
  AINFO << "MSGDESC: " << reader.GetProtoDesc(CHANNEL_NAME_1);

  // read all message
  uint64_t valid = 0;
  for (uint64_t i = 0; i < msg_count; ++i) {
    if (reader.ReadMessage(&message)) {
      AINFO << "msg[" << i << "]-> "
            << "channel name: " << message.channel_name
            << "; content: " << message.content
            << "; msg time: " << message.time;
      valid++;
    } else {
      AERROR << "read msg[" << i << "] failed";
    }
  }
  AINFO << "static msg=================";
  AINFO << "MSG validmsg:totalcount: " << valid << ":" << msg_count;
  return valid == msg_count;
}

int main(int argc, char* argv[]) {
  if (argc != 2) {
    std::cerr << "usage: record <output.record>" << std::endl;
    return 1;
  }
  apollo::cyber::Init(argv[0]);
  if (!test_write(argv[1]) || !test_read(argv[1])) {
    return 1;
  }
  return 0;
}
