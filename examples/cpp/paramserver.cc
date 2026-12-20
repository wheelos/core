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

#include "cyber/cyber.h"
#include "cyber/parameter/parameter_client.h"
#include "cyber/parameter/parameter_server.h"

using apollo::cyber::Parameter;
using apollo::cyber::ParameterClient;
using apollo::cyber::ParameterServer;

int main(int argc, char** argv) {
  apollo::cyber::Init(argv[0]);
  std::shared_ptr<apollo::cyber::Node> node =
      apollo::cyber::CreateNode("parameter");
  auto param_server = std::make_shared<ParameterServer>(node);
  auto param_client = std::make_shared<ParameterClient>(node, "parameter");
  param_server->SetParameter(Parameter("int", 1));
  Parameter parameter;
  if (!param_server->GetParameter("int", &parameter) ||
      parameter.AsInt64() != 1) {
    AERROR << "failed to get server parameter 'int'";
    return 1;
  }
  AINFO << "int: " << parameter.AsInt64();
  if (!param_client->SetParameter(Parameter("string", "test"))) {
    AERROR << "failed to set client parameter 'string'";
    return 1;
  }
  if (!param_client->GetParameter("string", &parameter) ||
      parameter.AsString() != "test") {
    AERROR << "failed to get client parameter 'string'";
    return 1;
  }
  AINFO << "string: " << parameter.AsString();
  if (!param_client->GetParameter("int", &parameter) ||
      parameter.AsInt64() != 1) {
    AERROR << "failed to get client parameter 'int'";
    return 1;
  }
  AINFO << "int: " << parameter.AsInt64();
  return 0;
}
