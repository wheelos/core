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

#include "cyber/parameter/parameter_server.h"

#include <memory>
#include <vector>

#include "gtest/gtest.h"

#include "cyber/cyber.h"
#include "cyber/init.h"
#include "cyber/message/protobuf_factory.h"

namespace apollo {
namespace cyber {

class ParameterServerTest : public ::testing::Test {
 protected:
  ParameterServerTest() {
    apollo::cyber::Init("parameter_server_test");
    node_ = CreateNode("parameter_server");
  }

  virtual void SetUp() {
    // Called before every TEST_F(ParameterServerTest, *)
    ps_.reset(new ParameterServer(node_));
  }

  virtual void TearDown() { ps_.reset(); }

 protected:
  std::shared_ptr<Node> node_;
  std::unique_ptr<ParameterServer> ps_;
};

TEST_F(ParameterServerTest, set_parameter) {
  ps_->SetParameter(Parameter("int", 1));
}

TEST_F(ParameterServerTest, get_parameter) {
  ps_->SetParameter(Parameter("int", 1));
  Parameter parameter;
  ps_->GetParameter("int", &parameter);
  EXPECT_EQ("int", parameter.Name());
  EXPECT_EQ(1, parameter.AsInt64());
}

TEST_F(ParameterServerTest, list_parameter) {
  ps_->SetParameter(Parameter("int", 1));
  std::vector<Parameter> parameters;
  ps_->ListParameters(&parameters);
  EXPECT_EQ(1, parameters.size());
  EXPECT_EQ("int", parameters[0].Name());
  EXPECT_EQ(1, parameters[0].AsInt64());
}

TEST_F(ParameterServerTest, validator_rejects_invalid_and_keeps_old_value) {
  ps_->SetParameter(Parameter("threshold", 10));
  ps_->SetValidator([](const Parameter& param) {
    return param.Name() != "threshold" || param.AsInt64() >= 0;
  });

  EXPECT_FALSE(ps_->TrySetParameter(Parameter("threshold", -5)));
  Parameter out;
  ASSERT_TRUE(ps_->GetParameter("threshold", &out));
  EXPECT_EQ(10, out.AsInt64());

  EXPECT_TRUE(ps_->TrySetParameter(Parameter("threshold", 25)));
  ASSERT_TRUE(ps_->GetParameter("threshold", &out));
  EXPECT_EQ(25, out.AsInt64());
}

TEST_F(ParameterServerTest, change_callback_invoked_outside_lock) {
  int callback_count = 0;
  int64_t observed_value = -1;
  ps_->SetValidator([](const Parameter& param) {
    return param.AsInt64() > 0;
  });
  ps_->AddChangeCallback([&](const Parameter& param) {
    ++callback_count;
    // Must not deadlock when calling back into ParameterServer.
    Parameter current;
    ASSERT_TRUE(ps_->GetParameter(param.Name(), &current));
    observed_value = current.AsInt64();
  });

  EXPECT_FALSE(ps_->TrySetParameter(Parameter("gain", 0)));
  EXPECT_EQ(0, callback_count);

  EXPECT_TRUE(ps_->TrySetParameter(Parameter("gain", 7)));
  EXPECT_EQ(1, callback_count);
  EXPECT_EQ(7, observed_value);
}

}  // namespace cyber
}  // namespace apollo

int main(int argc, char** argv) {
  testing::InitGoogleTest(&argc, argv);
  apollo::cyber::Init(argv[0]);
  const int ret = RUN_ALL_TESTS();
  apollo::cyber::Clear();
  return ret;
}
