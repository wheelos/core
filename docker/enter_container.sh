#!/usr/bin/env bash
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)"
HOST_UID="$(id -u)"
HOST_GID="$(id -g)"
export HOST_UID HOST_GID
export CORE_CACHE_DIR="${CORE_CACHE_DIR:-${XDG_CACHE_HOME:-${HOME}/.cache}/wheelos-core}"
mkdir -p "${CORE_CACHE_DIR}"/{home,output,repository,disk,distdir}

compose=(docker compose --project-name "wheelos-core-${HOST_UID}" \
  -f "${root}/docker/docker-compose.yml")
"${compose[@]}" up -d --no-recreate core-dev
exec_args=()
if [[ ! -t 0 ]]; then
  exec_args=(-T)
fi
exec "${compose[@]}" exec "${exec_args[@]}" core-dev /bin/bash "$@"
