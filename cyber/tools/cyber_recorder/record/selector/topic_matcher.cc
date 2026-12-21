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

#include "cyber/tools/cyber_recorder/record/selector/topic_matcher.h"

#include <regex>
#include <utility>

namespace apollo {
namespace cyber {
namespace record {

CompiledTopicMatcher::CompiledTopicMatcher(const SelectorMatchType match_type,
                                           std::string match_expression)
    : match_type_(match_type), expression_(std::move(match_expression)) {
  if (match_type_ == SelectorMatchType::kRegex) {
    try {
      regex_ = std::regex(expression_, std::regex::ECMAScript | std::regex::optimize);
    } catch (const std::regex_error&) {
      valid_ = false;
    }
  }
}

bool CompiledTopicMatcher::Matches(const std::string& topic) const {
  if (!valid_) {
    return false;
  }
  if (match_type_ == SelectorMatchType::kChannel) {
    return expression_ == topic;
  }
  return std::regex_match(topic, regex_);
}

bool TopicMatchesRule(const SelectorMatchType match_type,
                      const std::string& match_expression,
                      const std::string& topic) {
  return CompiledTopicMatcher(match_type, match_expression).Matches(topic);
}

}  // namespace record
}  // namespace cyber
}  // namespace apollo
