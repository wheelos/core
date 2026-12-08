#!/usr/bin/env bash
# Install only in a disposable container; run all Cyber processes as the caller.
set -euo pipefail

artifacts="$(realpath "${1:?usage: test_runtime_products.sh ARTIFACTS RESULTS [IMAGE]}")"
results="$(realpath -m "${2:?results directory}")"
image="${3:-wheelos-core-test-runtime:local}"
[[ ! -e "$results/mixed" && ! -e "$results/combined" ]] || {
  echo "Use a fresh results directory" >&2
  exit 1
}
mkdir -p "$results"
name="wheelos-runtime-products-$(id -u)-$$"
cleanup() {
  docker rm -f "$name" >/dev/null 2>&1 || true
  docker network rm "$name" >/dev/null 2>&1 || true
}
trap cleanup EXIT
docker network create --internal "$name" >/dev/null
docker run --rm --name "$name" --network "$name" --ipc private \
  --shm-size=1g --ulimit memlock=-1:-1 --security-opt seccomp=unconfined \
  --user 0:0 -e TEST_UID="$(id -u)" -e TEST_GID="$(id -g)" \
  -v "$artifacts:/artifacts:ro" -v "$results:/results" "$image" \
  bash -euc '
    cd /artifacts
    sha256sum --check SHA256SUMS
    apt-get install --yes /artifacts/core.deb /artifacts/sensor.deb
    dpkg-query -W wheelos-core wheelos-sensor-kit
    exec setpriv --reuid="$TEST_UID" --regid="$TEST_GID" --clear-groups \
      bash -euc '"'"'
        export HOME=/results
        (
          source /artifacts/fast/bin/setup.bash
          python3 /artifacts/runtime_replay_test.py \
            --core /opt/wheelos/core --sensor /opt/wheelos/sensor_kit \
            --fast /artifacts/fast --schemas /artifacts/schemas.pb \
            --outdir /results/mixed
        )
        (
          source /artifacts/combined/bin/setup.bash
          python3 /artifacts/runtime_replay_test.py \
            --core /opt/wheelos/core --sensor /opt/wheelos/sensor_kit \
            --fast /artifacts/combined --schemas /artifacts/schemas.pb \
            --outdir /results/combined --combined
        )
      '"'"'
  '
