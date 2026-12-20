#!/usr/bin/env bash
set -euo pipefail

OUTDIR="artifacts/release"
if [ -d /cache/distdir ]; then
  DISTDIR="${DISTDIR:-/cache/distdir}"
else
  DISTDIR="${DISTDIR:-/tmp/cache/}"
fi
SKIP_BASELINE=false
SKIP_CORE_PACKAGE=false
SKIP_PYCYBER=false
SKIP_AUDITWHEEL=false
PUBLISH=false

while [ "$#" -gt 0 ]; do
  case "$1" in
    --outdir) OUTDIR="$2"; shift 2 ;;
    --distdir) DISTDIR="$2"; shift 2 ;;
    --skip-baseline) SKIP_BASELINE=true; shift ;;
    --skip-core-package) SKIP_CORE_PACKAGE=true; shift ;;
    --skip-pycyber) SKIP_PYCYBER=true; shift ;;
    --skip-auditwheel) SKIP_AUDITWHEEL=true; shift ;;
    --publish) PUBLISH=true; shift ;;
    -h|--help)
      echo "Usage: $0 [--publish] [--outdir DIR] [--distdir DIR] [--skip-baseline] [--skip-core-package] [--skip-pycyber] [--skip-auditwheel]"
      echo "DIR must not exist or must be empty."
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

CHECK_OUTDIR="$OUTDIR"
while [[ "$CHECK_OUTDIR" != / && "$CHECK_OUTDIR" == */ ]]; do CHECK_OUTDIR="${CHECK_OUTDIR%/}"; done
if [ -z "$OUTDIR" ] || [ -L "$CHECK_OUTDIR" ] ||
   { [ -e "$OUTDIR" ] && { [ ! -d "$OUTDIR" ] || [ -n "$(find "$OUTDIR" -mindepth 1 -maxdepth 1 -print -quit)" ]; }; }; then
  echo "Output directory must be non-existing or empty (and not a symlink): $OUTDIR" >&2
  exit 1
fi
OUTPUT_PATH="$(realpath -m "$OUTDIR")"
for path in packaging/pycyber/{staging,build,dist,.venv}; do
  protected="$(realpath -m "$path")"
  if [[ "$OUTPUT_PATH" == "$protected" || "$OUTPUT_PATH" == "$protected/"* ||
        "$protected" == "$OUTPUT_PATH/"* ]]; then
    echo "Output directory overlaps pycyber build directory: $OUTDIR" >&2
    exit 1
  fi
done

VERSION_CHECK_ARGS=(--release)
if [ "$PUBLISH" = true ]; then
  VERSION_CHECK_ARGS+=(--publish)
fi
CORE_VERSION=$(python3 scripts/release/check_release_version.py "${VERSION_CHECK_ARGS[@]}")
CORE_PACKAGE_BUILT=false
if [ "$SKIP_BASELINE" = false ]; then
  bash scripts/release/ubuntu2204_baseline.sh --distdir "$DISTDIR"
  CORE_PACKAGE_BUILT=true
fi

mkdir -p "$OUTDIR/core" "$OUTDIR/pycyber"

if [ "$SKIP_CORE_PACKAGE" = false ]; then
  if [ "$CORE_PACKAGE_BUILT" = false ]; then
    bazel build --config=ci --distdir="$DISTDIR" //:core_deb
  fi
  CORE_QUERY="$(
    bazel cquery --config=ci --distdir="$DISTDIR" \
      //:core_deb --output=files |
      sed -n '/\.deb$/p'
  )"
  CORE_OUTPUTS=()
  if [ -n "$CORE_QUERY" ]; then
    mapfile -t CORE_OUTPUTS <<< "$CORE_QUERY"
  fi

  if [ "${#CORE_OUTPUTS[@]}" -ne 1 ]; then
    echo "Expected exactly one deb output for //:core_deb, found ${#CORE_OUTPUTS[@]}" >&2
    exit 1
  fi

  CORE_DEB="${CORE_OUTPUTS[0]}"
  if [[ "$CORE_DEB" != /* ]]; then
    CORE_DEB="$REPO_ROOT/$CORE_DEB"
  fi
  if [ ! -f "$CORE_DEB" ]; then
    echo "Configured //:core_deb output does not exist: $CORE_DEB" >&2
    exit 1
  fi
  python3 scripts/release/check_release_version.py --deb "$CORE_DEB" >/dev/null

  bash scripts/release/validate_runtime_bundle.sh \
    --deb "$CORE_DEB" \
    --workdir "$OUTDIR/.runtime-bundle-validation"
  cp -f "$CORE_DEB" "$OUTDIR/core/$(basename "$CORE_DEB")"
fi

if [ "$SKIP_PYCYBER" = false ]; then
  PYCYBER_ARGS=(--outdir "$OUTDIR/pycyber")
  if [ "$PUBLISH" = true ]; then
    PYCYBER_ARGS+=(--publish)
  fi
  if [ "$SKIP_AUDITWHEEL" = true ]; then
    PYCYBER_ARGS+=(--skip-auditwheel)
  fi
  bash scripts/release/build_and_package_pycyber.sh "${PYCYBER_ARGS[@]}"
  python3 scripts/release/check_release_version.py "${VERSION_CHECK_ARGS[@]}" \
    --wheelhouse "$OUTDIR/pycyber" >/dev/null
fi

BAZEL_VERSION="$(bazel --version)"
GIT_SHA="$(git rev-parse HEAD)"
{
  echo "generated_at=$(date -u +%Y-%m-%dT%H:%M:%SZ)"
  echo "git_sha=$GIT_SHA"
  echo "core_version=$CORE_VERSION"
  echo "bazel_version=$BAZEL_VERSION"
  echo "core_artifacts:"
  find "$OUTDIR/core" -maxdepth 1 -type f -printf '  %f\n' | sort
  echo "pycyber_artifacts:"
  find "$OUTDIR/pycyber" -maxdepth 1 -type f -printf '  %f\n' | sort
} > "$OUTDIR/manifest.txt"

# Keep checksums for every distributable artifact, including the native package.
if ! (
  cd "$OUTDIR" || exit 1
  find core pycyber -type f ! -name 'SHA256SUMS' -print0 |
    sort -z |
    xargs -0 -r sha256sum
) > "$OUTDIR/SHA256SUMS"; then
  echo "Failed to generate release SHA256SUMS" >&2
  exit 1
fi

echo "Release artifacts are available in $OUTDIR"
