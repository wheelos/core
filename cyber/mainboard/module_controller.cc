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

#include "cyber/mainboard/module_controller.h"

#include <filesystem>
#include <system_error>
#include <utility>

#include "cyber/common/environment.h"
#include "cyber/common/file.h"
#include "cyber/common/resource_manager.h"
#include "cyber/component/component_base.h"

namespace apollo {
namespace cyber {
namespace mainboard {

namespace {

namespace fs = std::filesystem;

bool IsLoadableFile(const fs::path& path) {
  std::error_code ec;
  return fs::is_regular_file(path, ec) && !ec;
}

}  // namespace

bool ModuleController::ResolveModuleLibrary(const std::string& work_root,
                                            const std::string& library,
                                            std::string* resolved_path) {
  if (resolved_path == nullptr) {
    return false;
  }
  resolved_path->clear();
  if (library.empty()) {
    AERROR << "Module library is empty.";
    return false;
  }
  const fs::path library_path(library);
  if (library_path.is_absolute()) {
    const std::string direct = common::GetAbsolutePath("", library);
    if (!IsLoadableFile(direct)) {
      AERROR << "Path does not exist: " << direct;
      return false;
    }
    *resolved_path = direct;
    return true;
  }

  if (!fs::path(work_root).is_absolute()) {
    AERROR << "Cannot resolve a relative module library without an absolute "
              "runtime root.";
    return false;
  }
  for (const auto& part : library_path) {
    if (part == "..") {
      AERROR << "Module library cannot escape the runtime root: " << library;
      return false;
    }
  }
  const fs::path candidate =
      (fs::path(work_root) / (library_path.has_parent_path()
                                  ? library_path
                                  : fs::path("lib") / library_path))
          .lexically_normal();
  if (!IsLoadableFile(candidate)) {
    AERROR << "Module library not found: " << candidate;
    return false;
  }
  *resolved_path = candidate.string();
  return true;
}

void ModuleController::Clear() {
  for (auto& component : component_list_) {
    component->Shutdown();
  }
  component_list_.clear();  // keep alive
  class_loader_manager_.UnloadAllLibrary();
}

bool ModuleController::LoadAll() {
  std::vector<std::string> paths;
  for (auto& dag_conf : args_.GetDAGConfList()) {
    std::string default_path;
    if (dag_conf == common::GetFileName(dag_conf)) {
      default_path = "dag/" + dag_conf;
    } else {
      default_path = dag_conf;
    }
    std::string module_path;
    if (!common::ResourceManager::ResolveConfigPath(default_path,
                                                    &module_path)) {
      AERROR << "Failed to resolve dag config: " << dag_conf;
      return false;
    }
    total_component_nums += GetComponentNum(module_path);
    paths.emplace_back(std::move(module_path));
  }
  if (has_timer_component) {
    total_component_nums += scheduler::Instance()->TaskPoolSize();
  }
  common::GlobalData::Instance()->SetComponentNums(total_component_nums);
  for (auto module_path : paths) {
    AINFO << "Start initialize dag: " << module_path;
    if (!LoadModule(module_path)) {
      AERROR << "Failed to load module: " << module_path;
      return false;
    }
  }
  return true;
}

bool ModuleController::LoadModule(const DagConfig& dag_config) {
  const std::string work_root = common::WorkRoot();

  for (auto module_config : dag_config.module_config()) {
    std::string load_path;
    const auto& library = module_config.module_library();
    if (!ResolveModuleLibrary(work_root, library, &load_path)) {
      return false;
    }

    if (!class_loader_manager_.LoadLibrary(load_path)) {
      AERROR << "Failed to load module library: " << load_path;
      return false;
    }

    for (auto& component : module_config.components()) {
      const std::string& class_name = component.class_name();
      std::shared_ptr<ComponentBase> base =
          class_loader_manager_.CreateClassObj<ComponentBase>(class_name);
      if (base == nullptr || !base->Initialize(component.config())) {
        return false;
      }
      component_list_.emplace_back(std::move(base));
    }

    for (auto& component : module_config.timer_components()) {
      const std::string& class_name = component.class_name();
      std::shared_ptr<ComponentBase> base =
          class_loader_manager_.CreateClassObj<ComponentBase>(class_name);
      if (base == nullptr || !base->Initialize(component.config())) {
        return false;
      }
      component_list_.emplace_back(std::move(base));
    }
  }
  return true;
}

bool ModuleController::LoadModule(const std::string& path) {
  DagConfig dag_config;
  if (!common::GetProtoFromFile(path, &dag_config)) {
    AERROR << "Get proto failed, file: " << path;
    return false;
  }
  return LoadModule(dag_config);
}

int ModuleController::GetComponentNum(const std::string& path) {
  DagConfig dag_config;
  int component_nums = 0;
  if (common::GetProtoFromFile(path, &dag_config)) {
    for (auto module_config : dag_config.module_config()) {
      component_nums += module_config.components_size();
      if (module_config.timer_components_size() > 0) {
        has_timer_component = true;
      }
    }
  }
  return component_nums;
}

}  // namespace mainboard
}  // namespace cyber
}  // namespace apollo
