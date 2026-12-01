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

#ifndef CYBER_COMMON_ENVIRONMENT_H_
#define CYBER_COMMON_ENVIRONMENT_H_

#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#include "cyber/common/log.h"

namespace apollo {
namespace cyber {
namespace common {

inline std::string GetEnv(const std::string& var_name,
                          const std::string& default_value = "") {
  const char* var = std::getenv(var_name.c_str());
  if (var == nullptr) {
    AWARN << "Environment variable [" << var_name << "] not set, fallback to "
          << default_value;
    return default_value;
  }
  return std::string(var);
}

inline bool ResolveRunfilesFile(const std::filesystem::path& relative_path,
                                std::string* resolved_path) {
  if (resolved_path == nullptr) {
    return false;
  }
  resolved_path->clear();
  auto canonical_if_file = [&](const std::filesystem::path& candidate) -> bool {
    std::error_code file_ec;
    const std::filesystem::path canonical =
        std::filesystem::canonical(candidate, file_ec);
    if (!file_ec && std::filesystem::is_regular_file(canonical, file_ec) &&
        !file_ec) {
      *resolved_path = canonical.string();
      return true;
    }
    return false;
  };

  for (const char* env_name : {"RUNFILES_DIR", "TEST_SRCDIR"}) {
    const char* base = std::getenv(env_name);
    if (base == nullptr || *base == '\0') {
      continue;
    }
    std::error_code dir_ec;
    const std::filesystem::path root(base);
    if (!std::filesystem::is_directory(root, dir_ec) || dir_ec) {
      continue;
    }
    const char* workspace = std::getenv("TEST_WORKSPACE");
    if (workspace != nullptr && *workspace != '\0' &&
        canonical_if_file(root / workspace / relative_path)) {
      return true;
    }
    if (canonical_if_file(root / relative_path)) {
      return true;
    }
    for (const auto& entry :
         std::filesystem::directory_iterator(root, dir_ec)) {
      if (dir_ec) {
        break;
      }
      std::error_code entry_ec;
      if (entry.is_directory(entry_ec) && !entry_ec &&
          canonical_if_file(entry.path() / relative_path)) {
        return true;
      }
    }
  }

  const char* manifest_file = std::getenv("RUNFILES_MANIFEST_FILE");
  if (manifest_file != nullptr && *manifest_file != '\0') {
    std::ifstream manifest(manifest_file);
    std::string logical_path;
    std::string resolved;
    const std::string suffix = relative_path.generic_string();
    while (manifest >> logical_path >> resolved) {
      if (logical_path.size() >= suffix.size() &&
          logical_path.compare(logical_path.size() - suffix.size(),
                               suffix.size(), suffix) == 0 &&
          canonical_if_file(resolved)) {
        return true;
      }
    }
  }
  return false;
}

inline const std::string WorkRoot() {
  std::string work_root = GetEnv("WHEELOS_RUNTIME_ROOT");
  if (work_root.empty()) {
    work_root = GetEnv("CYBER_PATH");
  }
  if (work_root.empty()) {
    const char* apollo_root = std::getenv("APOLLO_ROOT_DIR");
    if (apollo_root != nullptr && apollo_root[0] != '\0') {
      const std::filesystem::path root_path(apollo_root);
      if (std::filesystem::exists(root_path / "conf" / "cyber.pb.conf")) {
        work_root = root_path.string();
      }
    }
  }
  if (work_root.empty()) {
    std::string conf_path;
    if (ResolveRunfilesFile(
            std::filesystem::path("cyber") / "conf" / "cyber.pb.conf",
            &conf_path)) {
      work_root =
          std::filesystem::path(conf_path).parent_path().parent_path().string();
    }
  }
  if (work_root.empty()) {
    const std::filesystem::path cwd = std::filesystem::current_path();
    for (auto path = cwd; !path.empty();) {
      const auto candidate = path / "cyber" / "conf" / "cyber.pb.conf";
      if (std::filesystem::exists(candidate)) {
        work_root = (path / "cyber").string();
        break;
      }
      const auto parent = path.parent_path();
      if (parent == path) {
        break;
      }
      path = parent;
    }
    if (work_root.empty()) {
      work_root = "/apollo/cyber";
    }
  }
  return work_root;
}

}  // namespace common
}  // namespace cyber
}  // namespace apollo

#endif  // CYBER_COMMON_ENVIRONMENT_H_
