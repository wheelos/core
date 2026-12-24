#!/usr/bin/env bash
set -euo pipefail

if [ -d /cache/distdir ]; then
  DISTDIR="${DISTDIR:-/cache/distdir}"
else
  DISTDIR="${DISTDIR:-/tmp/cache/}"
fi
RUN_PYCYBER=false

while [ "$#" -gt 0 ]; do
  case "$1" in
    --distdir) DISTDIR="$2"; shift 2 ;;
    --with-pycyber) RUN_PYCYBER=true; shift ;;
    -h|--help)
      echo "Usage: $0 [--distdir DIR] [--with-pycyber]"
      exit 0
      ;;
    *)
      echo "Unknown arg: $1" >&2
      exit 1
      ;;
  esac
done

REPO_ROOT=$(git rev-parse --show-toplevel)
cd "$REPO_ROOT"

python3 scripts/release/check_release_version.py --release
python3 scripts/testing/check_test_layers.py
bash scripts/release/check_bzlmod_lockfile.sh --check

bazel build --config=ci --distdir="$DISTDIR" //cyber //:core_deb

TEST_ENV_ARGS=()
if [[ -v CYBER_RECORD_PLAY_FIXTURE ]]; then
  TEST_ENV_ARGS+=("--test_env=CYBER_RECORD_PLAY_FIXTURE=$CYBER_RECORD_PLAY_FIXTURE")
fi
if [[ -n "${PYTHONUSERBASE:-}" ]]; then
  TEST_ENV_ARGS+=("--test_env=PYTHONUSERBASE=$PYTHONUSERBASE")
fi
bazel test --config=ci --distdir="$DISTDIR" \
  "${TEST_ENV_ARGS[@]}" \
  //tests:unit \
  //tests:integration \
  //tests:performance_regression

if [ "$RUN_PYCYBER" = true ]; then
  bash scripts/release/build_and_package_pycyber.sh
fi

echo "Ubuntu 22.04 baseline completed successfully"
