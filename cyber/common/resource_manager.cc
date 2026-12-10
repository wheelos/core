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

#include <filesystem>
#include <fstream>
#include <system_error>

#include "cyber/common/environment.h"
#include "cyber/common/file.h"
#include "cyber/common/log.h"

namespace apollo {
namespace cyber {
namespace common {

namespace fs = std::filesystem;

namespace {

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

bool IsReadableConfig(const fs::path& path, bool directory,
                      fs::path* canonical_path) {
  std::error_code ec;
  *canonical_path = fs::canonical(path, ec);
  return !ec && IsReadableResource(*canonical_path, &ec) &&
         (directory ? fs::is_directory(*canonical_path, ec)
                    : fs::is_regular_file(*canonical_path, ec)) &&
         !ec;
}

fs::path SoftwareRoot() { return fs::path(WorkRoot()); }

bool ResolveSoftwareRoot(fs::path* software_root) {
  const fs::path configured_root = SoftwareRoot();
  if (!configured_root.is_absolute()) {
    AERROR << "WHEELOS_RUNTIME_ROOT must be an absolute directory: "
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
  fs::path runtime_root;
  if (!ResolveSoftwareRoot(&runtime_root)) {
    return false;
  }
  std::error_code ec;
  *asset_root = fs::canonical(runtime_root / "assets", ec);
  if (ec || !IsAncestorOrSamePath(runtime_root, *asset_root) ||
      !fs::is_directory(*asset_root, ec) || ec) {
    AERROR << "Runtime asset root is unavailable or escapes runtime: "
           << runtime_root / "assets";
    return false;
  }
  return true;
}

bool ResolveConfig(const std::string& default_path, bool directory,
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
  const fs::path input_path(default_path);
  if (input_path.is_absolute()) {
    fs::path resolved;
    if (!IsReadableConfig(input_path, directory, &resolved)) {
      AERROR << "Explicit config is not a readable "
             << (directory ? "directory: " : "file: ") << input_path;
      return false;
    }
    *selected_path = resolved.string();
    return true;
  }
  std::string relative_path = default_path;
  while (relative_path.rfind("./", 0) == 0) {
    relative_path.erase(0, 2);
  }
  const fs::path source_path(relative_path);
  if (!IsSafeRelativeKey(source_path)) {
    AERROR << "Unsafe config key: " << source_path;
    return false;
  }
  fs::path root;
  if (!ResolveSoftwareRoot(&root)) {
    return false;
  }
  std::error_code ec;
  fs::path current = root;
  for (const auto& part : source_path) {
    current /= part;
    const auto status = fs::symlink_status(current, ec);
    if (ec || status.type() == fs::file_type::not_found) {
      AERROR << "Cannot inspect config " << current;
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
  fs::path resolved;
  if (!IsReadableConfig(root / source_path, directory, &resolved) ||
      !IsAncestorOrSamePath(root, resolved)) {
    AERROR << "Config is not a readable " << (directory ? "directory" : "file")
           << " within its root: " << root / source_path;
    return false;
  }
  *selected_path = resolved.string();
  AINFO << "[CONFIG] " << source_path << ": " << *selected_path;
  return true;
}

}  // namespace

bool ResourceManager::ResolveConfigPath(const std::string& default_path,
                                        std::string* selected_path) {
  return ResolveConfig(default_path, false, selected_path);
}

bool ResourceManager::ResolveConfigDirectory(const std::string& default_path,
                                             std::string* selected_path) {
  return ResolveConfig(default_path, true, selected_path);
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
    AERROR << "Asset does not exist or escapes runtime assets: " << candidate;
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
