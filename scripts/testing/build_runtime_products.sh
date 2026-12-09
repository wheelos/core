#!/usr/bin/env bash
# Run in the managed build container as the invoking non-root user.
set -euo pipefail

core="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
work="$(realpath -m "${1:?usage: build_runtime_products.sh WORK ARTIFACTS}")"
artifacts="$(realpath -m "${2:?artifact output directory}")"
sensor="${SENSOR_KIT_ROOT:?set SENSOR_KIT_ROOT to the Sensor Kit source checkout}"
fast="${FAST_LIO2_ROOT:?set FAST_LIO2_ROOT to the FAST-LIO2 source checkout}"
deps="${WHEELOS_DEPENDENCIES:?set WHEELOS_DEPENDENCIES to the imported dependencies}"
sensor="$(realpath -e "$sensor")"
fast="$(realpath -e "$fast")"
deps="$(realpath -e "$deps")"
cache="${BAZEL_CACHE:-${HOME}/.cache/wheelos-core-testing}"
bazel="${BAZEL:-bazel}"
[[ "$(id -u)" != 0 ]] || { echo "Build as the mapped non-root user" >&2; exit 1; }
export USE_BAZEL_VERSION
USE_BAZEL_VERSION="$(cat "$core/.bazelversion")"
[[ "$("$bazel" --version)" == "bazel $USE_BAZEL_VERSION" ]]
unset LD_LIBRARY_PATH PYTHONPATH
mkdir -p "$work" "$artifacts"
for output in core.deb sensor.deb schemas.pb fast combined runtime_replay_test.py \
  MODULE.bazel.lock source-manifest.txt SHA256SUMS; do
  if [[ -e "$artifacts/$output" || -L "$artifacts/$output" ]]; then
    echo "Refusing to overwrite $artifacts/$output" >&2
    exit 1
  fi
done
for file in BUILD MODULE; do
  source="$core/tests/e2e/$file.runtime-products"
  target="$work/$file.bazel"
  if [[ -e "$target" ]]; then
    cmp "$source" "$target"
  else
    cp "$source" "$target"
  fi
done

options=(
  --registry=https://bcr.bazel.build
  --registry=https://bcr.wheelos.cn/
  --cxxopt=-std=c++17
  --jobs=2
  "--repository_cache=${BAZEL_REPOSITORY_CACHE:-$cache/repository}"
  "--disk_cache=${BAZEL_DISK_CACHE:-$cache/disk}"
  "--override_module=wheelos_core=$core"
  "--override_module=sensor_infra=$sensor"
  "--override_module=whl_fast_lio2=$fast"
  "--override_module=wheelos_msgs=$deps/wheelos_msgs"
  "--override_module=wheelos_common=$deps/common"
  "--override_module=wheelos_transform=$deps/transform"
  --extra_toolchains=@@rules_foreign_cc+//toolchains:preinstalled_ninja_toolchain
)
for module in build camera gnss hal lidar; do
  options+=("--override_module=hardware.$module=$deps/hardware/$module")
done
lockfile=""
if [[ -n "${WHEELOS_RUNTIME_LOCKFILE:-}" ]]; then
  lockfile="$(realpath -e "$WHEELOS_RUNTIME_LOCKFILE")"
fi
cd "$work"
if [[ -n "$lockfile" ]]; then
  if [[ -e MODULE.bazel.lock ]]; then
    cmp "$lockfile" MODULE.bazel.lock
  else
    cp "$lockfile" MODULE.bazel.lock
  fi
fi
targets=(
  @wheelos_core//:core_deb
  @sensor_infra//:sensor_kit_deb
  @whl_fast_lio2//:fast_lio2_runtime
  @whl_fast_lio2//tests:runtime_replay_schema
  @whl_fast_lio2//modules/fast_lio2:fast_lio2_runtime_core_test
  @whl_fast_lio2//modules/fast_lio2:pointcloud_view_adapter_test
  @whl_fast_lio2//modules/fast_lio2:raw_imu_adapter_test
  @whl_fast_lio2//modules/fast_lio2:vanjee_imu_adapter_test
  @whl_fast_lio2//modules/fast_lio2:corrected_imu_adapter_test
  //:combined_runtime
)
if [[ ! -f MODULE.bazel.lock ]]; then
  "$bazel" build "${options[@]}" --lockfile_mode=update --nobuild "${targets[@]}"
fi
options+=(--lockfile_mode=error)
"$bazel" test "${options[@]}" --test_output=errors \
  --test_env=LD_LIBRARY_PATH= "${targets[@]}"

execution_root="$("$bazel" info "${options[@]}" execution_root)"
copy_output() {
  local label="$1" destination="$2" expression="$3" path
  path="$("$bazel" cquery "${options[@]}" "$label" --output=starlark \
    --starlark:expr="$expression")"
  [[ -n "$path" && "$path" != *$'\n'* ]]
  [[ ! -e "$artifacts/$destination" && ! -L "$artifacts/$destination" ]] || {
    echo "Refusing to overwrite $artifacts/$destination" >&2
    return 1
  }
  if [[ -d "$execution_root/$path" ]]; then
    cp -a "$execution_root/$path" "$artifacts/$destination"
  else
    cp -aL "$execution_root/$path" "$artifacts/$destination"
  fi
}
copy_output @wheelos_core//:core_deb core.deb \
  '[f.path for f in target.files.to_list() if f.basename.endswith(".deb")][0]'
copy_output @sensor_infra//:sensor_kit_deb sensor.deb \
  '[f.path for f in target.files.to_list() if f.basename.endswith(".deb")][0]'
copy_output @whl_fast_lio2//tests:runtime_replay_schema schemas.pb \
  'target.files.to_list()[0].path'
copy_output @whl_fast_lio2//:fast_lio2_runtime fast \
  '[f.path for f in target.files.to_list() if f.is_directory][0]'
copy_output //:combined_runtime combined \
  '[f.path for f in target.files.to_list() if f.is_directory][0]'
cp "$fast/tests/runtime_replay_test.py" "$artifacts/"
cp MODULE.bazel.lock "$artifacts/"
for repo in "$core" "$sensor" "$fast" "$deps"/{wheelos_msgs,common,transform,hardware}; do
  printf '%s ' "$(basename "$repo")"
  if [[ "$(git -C "$repo" rev-parse --show-toplevel 2>/dev/null)" == "$repo" ]]; then
    git -C "$repo" rev-parse HEAD
    if [[ -n "$(git -C "$repo" status --porcelain --untracked-files=normal)" ]]; then
      echo "worktree: dirty (commit alone cannot reproduce this source)"
    else
      echo "worktree: clean"
    fi
    git -C "$repo" diff --binary HEAD | sha256sum
  else
    echo "source snapshot; no repository metadata"
  fi
done > "$artifacts/source-manifest.txt"
cd "$artifacts"
sha256sum core.deb sensor.deb schemas.pb runtime_replay_test.py \
  MODULE.bazel.lock source-manifest.txt > SHA256SUMS
find fast combined \( -type f -o -type l \) -print0 |
  sort -z | xargs -0 -r sha256sum >> SHA256SUMS
