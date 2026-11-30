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

#include "cyber/common/resource_manager.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <system_error>
#include <vector>

#include "cyber/common/file.h"
#include "cyber/common/log.h"

namespace apollo {
namespace cyber {
namespace common {

namespace fs = std::filesystem;

namespace {

struct ConfigRootState {
  std::mutex mutex;
  bool initialized = false;
  std::vector<fs::path> roots;
};

ConfigRootState& GetConfigRootState() {
  static ConfigRootState state;
  return state;
}

bool IsAncestorOrSamePath(const fs::path& ancestor, const fs::path& child) {
  auto ancestor_it = ancestor.begin();
  auto child_it = child.begin();
  for (; ancestor_it != ancestor.end() && child_it != child.end();
       ++ancestor_it, ++child_it) {
    if (*ancestor_it != *child_it) {
      return false;
    }
  }
  return ancestor_it == ancestor.end();
}

bool IsSafeRelativeKey(const fs::path& key) {
  if (key.empty() || key.is_absolute()) {
    return false;
  }
  for (const fs::path& part : key) {
    if (part == "." || part == "..") {
      return false;
    }
  }
  return true;
}

bool HasParentTraversal(const fs::path& path) {
  for (const fs::path& part : path) {
    if (part == "..") {
      return true;
    }
  }
  return false;
}

bool IsReadableResource(const fs::path& path, std::error_code* ec) {
  const fs::file_status status = fs::status(path, *ec);
  if (*ec) {
    return false;
  }
  if (fs::is_regular_file(status)) {
    std::ifstream file(path, std::ios::in | std::ios::binary);
    return file.good();
  }
  if (fs::is_directory(status)) {
    fs::directory_iterator iterator(path, *ec);
    static_cast<void>(iterator);
    return !*ec;
  }
  return false;
}

bool IsReadableConfigFile(const fs::path& path, fs::path* canonical_path) {
  std::error_code ec;
  *canonical_path = fs::canonical(path, ec);
  return !ec && IsReadableResource(*canonical_path, &ec) &&
         fs::is_regular_file(*canonical_path, ec) && !ec;
}

fs::path SoftwareRoot() {
  const char* runtime_root = std::getenv("WHEELOS_RUNTIME_ROOT");
  if (runtime_root != nullptr && *runtime_root != '\0') {
    return fs::path(runtime_root);
  }
  const char* root_value = std::getenv("APOLLO_ROOT_DIR");
  if (root_value != nullptr && *root_value != '\0') {
    return fs::path(root_value);
  }
  return fs::path("/apollo");
}

bool ResolveSoftwareRoot(fs::path* software_root) {
  const fs::path configured_root = SoftwareRoot();
  if (!configured_root.is_absolute()) {
    AERROR << "APOLLO_ROOT_DIR must be an absolute directory: "
           << configured_root;
    return false;
  }

  std::error_code ec;
  *software_root = fs::canonical(configured_root, ec);
  if (ec || !fs::is_directory(*software_root, ec) || ec) {
    AERROR << "Software root is not an accessible directory: "
           << configured_root;
    return false;
  }
  return true;
}

bool ResolveAssetRoot(fs::path* asset_root) {
  const char* configured_root = std::getenv("WHEELOS_ASSET_ROOT");
  if (configured_root != nullptr) {
    const fs::path root(configured_root);
    if (configured_root[0] == '\0' || !root.is_absolute()) {
      AERROR << "WHEELOS_ASSET_ROOT must be a non-empty absolute directory: "
             << configured_root;
      return false;
    }
    std::error_code ec;
    *asset_root = fs::canonical(root, ec);
    if (ec || !fs::is_directory(*asset_root, ec) || ec) {
      AERROR << "WHEELOS_ASSET_ROOT is not an accessible directory: " << root;
      return false;
    }
    return true;
  }

  const fs::path default_root = SoftwareRoot() / "assets";
  if (!default_root.is_absolute()) {
    AERROR << "APOLLO_ROOT_DIR must be absolute to resolve the default asset "
              "root: "
           << default_root;
    return false;
  }
  std::error_code ec;
  *asset_root = fs::canonical(default_root, ec);
  if (ec || !fs::is_directory(*asset_root, ec) || ec) {
    AERROR << "WHEELOS_ASSET_ROOT is unset and the default asset root is "
              "unavailable: "
           << default_root;
    return false;
  }
  return true;
}

bool ResolveConfigRoots(const char* configured_roots,
                        std::vector<fs::path>* roots) {
  roots->clear();
  if (configured_roots == nullptr) {
    return true;
  }
  const std::string value(configured_roots);
  if (value.empty() || value.front() == ':' || value.back() == ':' ||
      value.find("::") != std::string::npos) {
    AERROR << "WHEELOS_CONFIG_ROOT contains an empty directory.";
    return false;
  }
  std::stringstream stream(value);
  std::string item;
  while (std::getline(stream, item, ':')) {
    const fs::path root(item);
    std::error_code ec;
    if (!root.is_absolute()) {
      AERROR << "WHEELOS_CONFIG_ROOT must contain absolute directories: "
             << root;
      return false;
    }
    const fs::path canonical = fs::canonical(root, ec);
    if (ec || !fs::is_directory(canonical, ec) || ec ||
        !IsReadableResource(canonical, &ec)) {
      AERROR << "WHEELOS_CONFIG_ROOT is not an accessible directory: " << root;
      return false;
    }
    roots->push_back(canonical);
  }
  return true;
}

bool GetConfigRoots(std::vector<fs::path>* roots) {
  ConfigRootState& state = GetConfigRootState();
  {
    std::lock_guard<std::mutex> lock(state.mutex);
    if (state.initialized) {
      for (const auto& root : state.roots) {
        std::error_code ec;
        if (!IsReadableResource(root, &ec) || !fs::is_directory(root, ec) ||
            ec) {
          AERROR << "Initialized WHEELOS_CONFIG_ROOT is no longer accessible: "
                 << root;
          return false;
        }
      }
      *roots = state.roots;
      return true;
    }
  }
  return ResolveConfigRoots(std::getenv("WHEELOS_CONFIG_ROOT"), roots);
}

}  // namespace

bool ResourceManager::InitializeConfigRoot() {
  ConfigRootState& state = GetConfigRootState();
  std::lock_guard<std::mutex> lock(state.mutex);
  if (state.initialized) {
    return true;
  }

  std::vector<fs::path> roots;
  if (!ResolveConfigRoots(std::getenv("WHEELOS_CONFIG_ROOT"), &roots)) {
    return false;
  }
  state.roots = std::move(roots);
  state.initialized = true;
  return true;
}

bool ResourceManager::ResolveConfigPath(const std::string& default_path,
                                        std::string* selected_path) {
  if (selected_path == nullptr) {
    AERROR << "Cannot resolve config path: output is null.";
    return false;
  }
  selected_path->clear();
  if (default_path.empty()) {
    AERROR << "Cannot resolve config path: default path is empty.";
    return false;
  }
  const fs::path source_path(default_path);
  if (source_path.is_absolute() || default_path.rfind("./", 0) == 0 ||
      default_path.rfind("../", 0) == 0) {
    fs::path resolved;
    if (!IsReadableConfigFile(source_path, &resolved)) {
      AERROR << "Explicit config is not a readable file: " << source_path;
      return false;
    }
    *selected_path = resolved.string();
    return true;
  }
  if (!IsSafeRelativeKey(source_path) || HasParentTraversal(source_path)) {
    AERROR << "Unsafe config key: " << source_path;
    return false;
  }
  std::vector<fs::path> roots;
  fs::path software_root;
  if (!GetConfigRoots(&roots) || !ResolveSoftwareRoot(&software_root)) {
    return false;
  }
  roots.push_back(software_root);
  for (const auto& root : roots) {
    std::error_code ec;
    fs::path current = root;
    bool missing = false;
    for (const auto& part : source_path) {
      current /= part;
      const auto status = fs::symlink_status(current, ec);
      if (ec == std::errc::no_such_file_or_directory ||
          (!ec && status.type() == fs::file_type::not_found)) {
        missing = true;
        break;
      }
      if (ec) {
        AERROR << "Cannot inspect config " << current << ": " << ec.message();
        return false;
      }
      if (fs::is_symlink(status)) {
        const auto resolved = fs::canonical(current, ec);
        if (ec || !IsAncestorOrSamePath(root, resolved)) {
          AERROR << "Config contains broken or escaping symlink: " << current;
          return false;
        }
      }
    }
    if (missing) {
      continue;
    }
    fs::path resolved;
    if (!IsReadableConfigFile(root / source_path, &resolved) ||
        !IsAncestorOrSamePath(root, resolved)) {
      AERROR << "Config is not a readable file within its root: "
             << root / source_path;
      return false;
    }
    *selected_path = resolved.string();
    AINFO << "[CONFIG] " << source_path << ": " << *selected_path;
    return true;
  }
  AERROR << "No readable config exists for " << source_path;
  return false;
}

bool ResourceManager::LoadConfigProto(const std::string& default_path,
                                      google::protobuf::Message* message) {
  if (message == nullptr) {
    AERROR << "Cannot load config proto: output message is null.";
    return false;
  }
  std::string selected_path;
  if (!ResolveConfigPath(default_path, &selected_path)) {
    return false;
  }
  return GetProtoFromFile(selected_path, message);
}

bool ResourceManager::ResolveAssetPath(const std::string& asset_key,
                                       std::string* resolved_path) {
  if (resolved_path == nullptr) {
    AERROR << "Cannot resolve asset path: output is null.";
    return false;
  }
  resolved_path->clear();

  const fs::path key(asset_key);
  if (!IsSafeRelativeKey(key)) {
    AERROR << "Asset key must be a non-empty relative path without '..': "
           << asset_key;
    return false;
  }

  fs::path asset_root;
  if (!ResolveAssetRoot(&asset_root)) {
    return false;
  }

  std::error_code ec;
  const fs::path candidate = asset_root / key;
  const fs::path canonical_path = fs::canonical(candidate, ec);
  if (ec || !IsAncestorOrSamePath(asset_root, canonical_path)) {
    AERROR << "Asset does not exist or escapes WHEELOS_ASSET_ROOT: "
           << candidate;
    return false;
  }
  if (!IsReadableResource(canonical_path, &ec)) {
    AERROR << "Asset is not a readable file or directory: " << canonical_path;
    return false;
  }

  *resolved_path = canonical_path.string();
  AINFO << "[ASSET] " << asset_key << ": " << *resolved_path;
  return true;
}

bool ResourceManager::LoadAssetProto(const std::string& asset_key,
                                     google::protobuf::Message* message) {
  if (message == nullptr) {
    AERROR << "Cannot load asset proto: output message is null.";
    return false;
  }
  std::string resolved_path;
  if (!ResolveAssetPath(asset_key, &resolved_path)) {
    return false;
  }
  return GetProtoFromFile(resolved_path, message);
}

}  // namespace common
}  // namespace cyber
}  // namespace apollo
