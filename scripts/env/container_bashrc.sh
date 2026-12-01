#!/usr/bin/env bash
# Interactive shell integration inside the Core Ubuntu development container.
# Keeps the last activated runtime active across all container terminals while
# scripts/testing/bazel scrubs runtime env before running Bazel builds/tests.

_wheelos_active_file="${WHEELOS_ACTIVE_RUNTIME_FILE:-${HOME}/.wheelos/active_runtime}"
_wheelos_loaded_runtime=""
_wheelos_use_runtime_bin="$(
  cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../testing" 2>/dev/null && pwd -P
)/use-runtime"
if [[ ! -x "${_wheelos_use_runtime_bin}" ]]; then
  _wheelos_use_runtime_bin="/workspace/scripts/testing/use-runtime"
fi

_wheelos_strip_path() {
  local prefix="$1"
  [[ -n "${prefix}" ]] || return 0
  local clean="" part old_ifs="$IFS"
  IFS=":"
  for part in ${PATH:-}; do
    case "${part}" in
      "${prefix}"/*|"${prefix}") ;;
      *) clean="${clean:+${clean}:}${part}" ;;
    esac
  done
  IFS="$old_ifs"
  export PATH="${clean}"
}

_wheelos_clear_runtime_env() {
  local runtime="${_wheelos_loaded_runtime:-${WHEELOS_RUNTIME_ROOT:-}}"
  local changes change
  if [[ -f "${runtime}/share/core/runtime_entry.py" ]] &&
      changes="$(python3 "${runtime}/share/core/runtime_entry.py" --clear-env)"; then
    while IFS= read -r change; do
      case "$change" in
        +*) export "${change:1}" ;;
        -*) unset "${change:1}" ;;
      esac
    done <<< "$changes"
  fi
  _wheelos_strip_path "${_wheelos_loaded_runtime:-${WHEELOS_RUNTIME_ROOT:-}}"
  unset APOLLO_ROOT_DIR CYBER_PATH WHEELOS_RUNTIME_ROOT WHEELOS_ASSET_ROOT \
    WHEELOS_CONFIG_ROOT WHEELOS_RUNTIME_LIBRARY_PATH \
    LD_LIBRARY_PATH PYTHONPATH RUNFILES_DIR RUNFILES_MANIFEST_FILE JAVA_RUNFILES
  _wheelos_loaded_runtime=""
}

_wheelos_sync_active_runtime() {
  local target=""
  if [[ -f "${_wheelos_active_file}" ]]; then
    IFS= read -r target < "${_wheelos_active_file}" || target=""
  fi
  if [[ -z "${target}" || ! -f "${target}/bin/setup.bash" ]]; then
    if [[ -n "${_wheelos_loaded_runtime}" ]]; then
      _wheelos_clear_runtime_env
    fi
    return 0
  fi
  local resolved
  resolved="$(cd -- "${target}" 2>/dev/null && pwd -P)" || return 0
  if [[ "${resolved}" == "${_wheelos_loaded_runtime}" && "${WHEELOS_RUNTIME_ROOT:-}" == "${resolved}" ]]; then
    return 0
  fi
  _wheelos_strip_path "${_wheelos_loaded_runtime:-${WHEELOS_RUNTIME_ROOT:-}}"
  # shellcheck source=/dev/null
  if ! source "${resolved}/bin/setup.bash"; then
    return 1
  fi
  _wheelos_loaded_runtime="${resolved}"
}

use-runtime() {
  if [[ "${1:-}" == "--clear" ]]; then
    "${_wheelos_use_runtime_bin}" --clear
    _wheelos_clear_runtime_env
    return 0
  fi
  "${_wheelos_use_runtime_bin}" "$@" || return $?
  _wheelos_loaded_runtime=""
  if ! _wheelos_sync_active_runtime; then
    return 1
  fi
}

if ! _wheelos_sync_active_runtime; then
  return 1
fi
if [[ ";${PROMPT_COMMAND:-};" != *";_wheelos_sync_active_runtime;"* ]]; then
  PROMPT_COMMAND="_wheelos_sync_active_runtime${PROMPT_COMMAND:+;${PROMPT_COMMAND}}"
fi
