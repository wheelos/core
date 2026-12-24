#!/usr/bin/env bash
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)"
case "${1:-}" in
  cpu) target=dev-amd64-cpu-u22 ;;
  gpu) target=dev-amd64-cuda-u22 ;;
  test-cpu) target=test-amd64-cpu-u22 ;;
  test-gpu) target=test-amd64-cuda-u22 ;;
  test-runtime) target=test-runtime-amd64-cpu-u22 ;;
  cpu-arm64) target=dev-arm64-cpu-u22 ;;
  test-cpu-arm64) target=test-arm64-cpu-u22 ;;
  test-runtime-arm64) target=test-runtime-arm64-cpu-u22 ;;
  *) echo "Usage: bash docker/build_docker.sh <cpu|gpu|test-cpu|test-gpu|test-runtime|cpu-arm64|test-cpu-arm64|test-runtime-arm64> [--check|--dry]" >&2; exit 2 ;;
esac
shift
args=()
case "${1:-}" in
  "") ;;
  --check) args+=(--check --set "${target}.output=type=cacheonly"); shift ;;
  --dry) args+=(--print); shift ;;
  *) echo "Unsupported option: $1" >&2; exit 2 ;;
esac
if [[ $# -ne 0 ]]; then
  echo "Unexpected argument: $1" >&2
  exit 2
fi

if [[ -n "${CORE_RELEASE_VERSION:-}" && ! "${CORE_RELEASE_VERSION}" =~ ^[A-Za-z0-9_][A-Za-z0-9_.-]{0,80}$ ]]; then
  echo "Invalid CORE_RELEASE_VERSION." >&2
  exit 2
fi
export BAZEL_VERSION
BAZEL_VERSION="$(cat "${root}/.bazelversion")"
cd "${root}"
exec docker buildx bake -f docker/docker-bake.hcl "${args[@]}" "${target}"
