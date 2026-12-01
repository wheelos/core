#!/usr/bin/env bash
set -euo pipefail

uid="${HOST_UID:?HOST_UID is required}"
gid="${HOST_GID:?HOST_GID is required}"
rm -f /tmp/core-container-initialized
if [[ ! "${uid}" =~ ^[0-9]+$ || ! "${gid}" =~ ^[0-9]+$ || "${uid}" == "0" ]]; then
  echo "HOST_UID and HOST_GID must be numeric, and HOST_UID must be non-root." >&2
  exit 1
fi

if ! getent group "${gid}" >/dev/null; then
  groupadd --gid "${gid}" "core_g${gid}"
fi
if ! getent passwd "${uid}" >/dev/null; then
  useradd --uid "${uid}" --gid "${gid}" --home-dir /home/tester \
    --no-create-home --shell /bin/bash "core_u${uid}"
fi

identity=(setpriv --reuid "${uid}" --regid "${gid}" --clear-groups)
if ! "${identity[@]}" test -w /home/tester; then
  echo "Core container HOME is not writable by ${uid}:${gid}." >&2
  exit 1
fi
touch /tmp/core-container-initialized
exec "${identity[@]}" "$@"
