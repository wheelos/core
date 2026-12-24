#!/usr/bin/env bash
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)"
HOST_UID="$(id -u)"
HOST_GID="$(id -g)"
if [[ "${HOST_UID}" == "0" ]]; then
  echo "Run as the invoking non-root user." >&2
  exit 1
fi

case "${CORE_MODE:-dev}" in
  dev|test) mode="${CORE_MODE:-dev}" ;;
  *) echo "CORE_MODE must be dev or test." >&2; exit 2 ;;
esac
case "${CORE_USE_GPU:-false}" in
  true|1) variant=gpu ;;
  false|0) variant=cpu ;;
  *) echo "CORE_USE_GPU must be true, false, 1 or 0." >&2; exit 2 ;;
esac
case "$(uname -m)" in
  x86_64) arch="x86_64" ;;
  aarch64|arm64) arch="aarch64" ;;
  *)
    echo "Only x86_64 and aarch64 Ubuntu 22.04 Core development images are supported." >&2
    exit 1
    ;;
esac

image_repo="${CORE_IMAGE_REPO:-registry.cn-hangzhou.aliyuncs.com/wheelos/core}"
CORE_IMAGE="${CORE_IMAGE:-${image_repo}:${mode}-${arch}-22.04-${variant}}"
CORE_CACHE_DIR="${CORE_CACHE_DIR:-${XDG_CACHE_HOME:-${HOME}/.cache}/wheelos-core}"
if [[ "${CORE_CACHE_DIR}" != /* ]]; then
  echo "CORE_CACHE_DIR must be an absolute path." >&2
  exit 2
fi
project_hash="$(printf '%s' "${root}" | sha256sum | cut -c1-12)"
if [[ "${mode}" == "dev" ]]; then
  instance="${variant}"
else
  instance="${mode}-${variant}"
fi
CORE_HOME_DIR="${CORE_CACHE_DIR}/homes/${project_hash}/${instance}"
CORE_OUTPUT_DIR="${CORE_CACHE_DIR}/outputs/${project_hash}/${instance}"
export HOST_UID HOST_GID CORE_IMAGE CORE_CACHE_DIR CORE_HOME_DIR CORE_OUTPUT_DIR

compose=(docker compose --project-name "wheelos-core-${HOST_UID}-${project_hash}-${instance}"
  -f "${root}/docker/docker-compose.yml")
if [[ "${variant}" == "gpu" ]]; then
  if ! command -v nvidia-smi >/dev/null || ! nvidia-smi -L >/dev/null 2>&1; then
    echo "GPU requested but no NVIDIA GPU is available." >&2
    exit 1
  fi
  if ! docker info --format '{{json .Runtimes}}' | grep -q '"nvidia"'; then
    echo "GPU requested but the NVIDIA Docker runtime is unavailable." >&2
    exit 1
  fi
  compose+=(-f "${root}/docker/docker-compose.gpu.yml")
fi

container_id="$("${compose[@]}" ps --all -q core-dev)"
if [[ -z "${container_id}" ]]; then
  echo "No Core ${mode}/${variant} container exists. To obtain the image, run:"
  printf '  docker pull %s\n' "${CORE_IMAGE}"
  if ! docker image inspect "${CORE_IMAGE}" >/dev/null 2>&1; then
    echo "Image not available locally; pull or build it before entering." >&2
    exit 1
  fi
  mkdir -p "${CORE_HOME_DIR}" "${CORE_OUTPUT_DIR}" "${CORE_CACHE_DIR}"/{repository,disk,distdir}
  "${compose[@]}" up -d --wait --no-recreate --no-build --pull never core-dev
else
  existing_image="$(docker inspect --format '{{.Config.Image}}' "${container_id}")"
  if [[ "${existing_image}" != "${CORE_IMAGE}" ]]; then
    echo "Existing container uses ${existing_image}, not ${CORE_IMAGE}; remove it explicitly before changing images." >&2
    exit 1
  fi
  existing_cache="$(docker inspect --format '{{ index .Config.Labels "io.wheelos.core.cache" }}' "${container_id}")"
  if [[ "${existing_cache}" != "${CORE_CACHE_DIR}" ]]; then
    echo "Existing container uses a different cache root; remove it explicitly before changing caches." >&2
    exit 1
  fi
  existing_output="$(docker inspect --format '{{ index .Config.Labels "io.wheelos.core.output" }}' "${container_id}")"
  if [[ "${existing_output}" != "${CORE_OUTPUT_DIR}" ]]; then
    echo "Existing container uses a different output root; remove it explicitly before changing outputs." >&2
    exit 1
  fi
  existing_gid="$(docker inspect --format '{{ index .Config.Labels "io.wheelos.core.gid" }}' "${container_id}")"
  if [[ "${existing_gid}" != "${HOST_GID}" ]]; then
    echo "Existing container uses a different group ID; remove it explicitly before changing identity." >&2
    exit 1
  fi
  if [[ "$(docker inspect --format '{{.State.Running}}' "${container_id}")" != "true" ]]; then
    docker start "${container_id}" >/dev/null
  fi
  for ((attempt = 0; attempt < 60; attempt++)); do
    state="$(docker inspect --format '{{.State.Status}} {{if .State.Health}}{{.State.Health.Status}}{{else}}no-healthcheck{{end}}' "${container_id}")"
    case "${state}" in
      "running healthy") break ;;
      "running starting") sleep 1 ;;
      *) echo "Core container is not healthy: ${state}" >&2; exit 1 ;;
    esac
  done
  if [[ "${state}" != "running healthy" ]]; then
    echo "Core container did not become healthy." >&2
    exit 1
  fi
fi

if [[ "${mode}" == "dev" && -d "${CORE_HOME_DIR}" ]]; then
  bashrc="${CORE_HOME_DIR}/.bashrc"
  marker="# >>> wheelos-core runtime >>>"
  if [[ ! -f "${bashrc}" ]] || ! grep -Fq "${marker}" "${bashrc}"; then
    cat >> "${bashrc}" <<'EOF'

# >>> wheelos-core runtime >>>
if [ -f /workspace/bazel-bin/core/bin/setup.bash ]; then
  # shellcheck disable=SC1091
  source /workspace/bazel-bin/core/bin/setup.bash
fi
# <<< wheelos-core runtime <<<
EOF
  fi
fi

exec_args=()
if [[ ! -t 0 ]]; then
  exec_args=(-T)
fi
exec "${compose[@]}" exec "${exec_args[@]}" --user "${HOST_UID}:${HOST_GID}" core-dev /bin/bash "$@"
