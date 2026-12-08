#!/usr/bin/env bash
set -euo pipefail

# Build and package pycyber, run auditwheel repair and smoke validation.
# After success, artifacts are placed in packaging/pycyber/wheelhouse.
# Usage: ./scripts/release/build_and_package_pycyber.sh [--skip-auditwheel] [--skip-validate] [--skip-sdist] [--skip-build] [--outdir DIR]

SKIP_AUDITWHEEL=false
SKIP_VALIDATE=false
SKIP_SDIST=false
SKIP_BUILD=false
PUBLISH=false
OUTDIR="packaging/pycyber/wheelhouse"

while [ $# -gt 0 ]; do
  case "$1" in
    --skip-auditwheel) SKIP_AUDITWHEEL=true; shift ;;
    --skip-validate) SKIP_VALIDATE=true; shift ;;
    --skip-sdist) SKIP_SDIST=true; shift ;;
    --skip-build) SKIP_BUILD=true; shift ;;
    --publish) PUBLISH=true; shift ;;
    --outdir) OUTDIR="$2"; shift 2 ;;
    -h|--help)
      echo "Usage: $0 [--publish] [--skip-auditwheel] [--skip-validate] [--skip-sdist] [--skip-build] [--outdir DIR]"
      echo "DIR must not exist or must be empty. Missing tools are installed in a private temporary venv."
      echo "--skip-build copies the existing packaging/pycyber/staging into a private build directory."
      exit 0 ;;
    *) echo "Unknown arg: $1"; exit 1 ;;
  esac
done

echo "Starting pycyber build+package at $(date -u +%Y-%m-%dT%H:%M:%SZ)"

REPO_ROOT=$(git rev-parse --show-toplevel)
cd "$REPO_ROOT"

VERSION_CHECK_ARGS=(--release)
if [ "$PUBLISH" = true ]; then
  VERSION_CHECK_ARGS+=(--publish)
fi
python3 scripts/release/check_release_version.py "${VERSION_CHECK_ARGS[@]}" >/dev/null
CHECK_OUTDIR="$OUTDIR"
while [[ "$CHECK_OUTDIR" != / && "$CHECK_OUTDIR" == */ ]]; do CHECK_OUTDIR="${CHECK_OUTDIR%/}"; done
if [ -z "$OUTDIR" ] || [ -L "$CHECK_OUTDIR" ] ||
   { [ -e "$OUTDIR" ] && { [ ! -d "$OUTDIR" ] || [ -n "$(find "$OUTDIR" -mindepth 1 -maxdepth 1 -print -quit)" ]; }; }; then
  echo "Output directory must be non-existing or empty (and not a symlink): $OUTDIR" >&2
  exit 1
fi
# Do not place output inside a source staging or tool directory.
OUTPUT_PATH="$(realpath -m "$OUTDIR")"
for path in packaging/pycyber/{staging,build,dist,.venv}; do
  protected="$(realpath -m "$path")"
  if [[ "$OUTPUT_PATH" == "$protected" || "$OUTPUT_PATH" == "$protected/"* ||
        "$protected" == "$OUTPUT_PATH/"* ]]; then
    echo "Output directory overlaps pycyber build directory: $OUTDIR" >&2
    exit 1
  fi
done
PYTHON_BIN=${PYTHON:-python3}
PYTHON_BIN="$("$PYTHON_BIN" -c 'import sys; print(sys.executable)')"
TARGET_PYTHON_VERSION="$("$PYTHON_BIN" -c 'import sys; print(f"{sys.version_info.major}.{sys.version_info.minor}")')"
if ! "$PYTHON_BIN" -c 'import sys; raise SystemExit(0 if sys.version_info >= (3, 8) else 1)'; then
  echo "Error: pycyber release requires Python >= 3.8, got $TARGET_PYTHON_VERSION from $PYTHON_BIN" >&2
  exit 1
fi
if [ -z "${PYTHON:-}" ] && [ "$TARGET_PYTHON_VERSION" != "3.10" ]; then
  BAZEL_EXECROOT="$(bazel info execution_root 2>/dev/null || true)"
  for candidate in "$BAZEL_EXECROOT"/external/rules_python~~python~python_3_10_*/bin/python3; do
    if [ -x "$candidate" ]; then
      PYTHON_BIN="$candidate"
      TARGET_PYTHON_VERSION="$("$PYTHON_BIN" -c 'import sys; print(f"{sys.version_info.major}.{sys.version_info.minor}")')"
      echo "Using Bazel-managed Python $TARGET_PYTHON_VERSION interpreter: $PYTHON_BIN"
      break
    fi
  done
fi
if [ "$TARGET_PYTHON_VERSION" != "3.10" ]; then
  echo "Error: pycyber packaging currently requires Python 3.10, got $TARGET_PYTHON_VERSION from $PYTHON_BIN" >&2
  exit 1
fi
# Keep Python artifacts on the same release line as the Bzlmod module and
# native runtime. Untagged commits are deliberately marked as prereleases.
VERSION="$(python3 scripts/release/check_release_version.py \
  "${VERSION_CHECK_ARGS[@]}" --python-version)"
echo "Detected pycyber version: $VERSION"
export SETUPTOOLS_SCM_PRETEND_VERSION="$VERSION"

WHEELHOUSE_DIR="$OUTDIR"
mkdir -p "$WHEELHOUSE_DIR"
WORK_DIR="$OUTPUT_PATH/.pycyber-build-$(python3 -c 'import secrets; print(secrets.token_hex(16))')"
(umask 077 && mkdir -- "$WORK_DIR")
cleanup_workdir() {
  local status="$1"
  trap - EXIT
  if ! rm -rf -- "$WORK_DIR"; then
    echo "Failed to clean private build directory: $WORK_DIR" >&2
    status=1
  fi
  exit "$status"
}
trap 'cleanup_workdir "$?"' EXIT

# Use the supplied tools unchanged. A clean host can bootstrap missing tools
# into a private venv, without upgrading the host or already installed tools.
patchelf_compatible() {
  local version major minor patch
  if ! command -v patchelf >/dev/null 2>&1; then
    echo "patchelf not found; version >= 0.14.5 is required" >&2
    return 1
  fi
  if ! version="$(patchelf --version 2>/dev/null)"; then
    echo "Cannot determine patchelf version; version >= 0.14.5 is required" >&2
    return 1
  fi
  if [[ ! "$version" =~ ^patchelf[[:space:]]+([0-9]{1,6})\.([0-9]{1,6})\.([0-9]{1,6})[[:space:]]*$ ]]; then
    echo "Invalid patchelf version: $version; version >= 0.14.5 is required" >&2
    return 1
  fi
  major=$((10#${BASH_REMATCH[1]}))
  minor=$((10#${BASH_REMATCH[2]}))
  patch=$((10#${BASH_REMATCH[3]}))
  if (( major == 0 && (minor < 14 || (minor == 14 && patch < 5)) )); then
    echo "Incompatible $version; version >= 0.14.5 is required" >&2
    return 1
  fi
}

missing_tools() {
  MISSING_TOOLS=()
  for module in build twine setuptools_scm; do
    "$PYTHON_BIN" -c "import $module" >/dev/null 2>&1 || MISSING_TOOLS+=("$module")
  done
  if [ "$SKIP_AUDITWHEEL" = false ] && [ "$(uname -s)" = "Linux" ]; then
    "$PYTHON_BIN" -c 'import auditwheel' >/dev/null 2>&1 || MISSING_TOOLS+=(auditwheel)
    patchelf_compatible || MISSING_TOOLS+=('patchelf>=0.14.5')
  fi
}
missing_tools
if [ "${#MISSING_TOOLS[@]}" -gt 0 ]; then
  VENV_DIR="$WORK_DIR/venv"
  echo "Creating private pycyber build virtual environment at $VENV_DIR"
  "$PYTHON_BIN" -m venv --system-site-packages "$VENV_DIR"
  if [ ! -x "$VENV_DIR/bin/python" ] ||
     ! "$VENV_DIR/bin/python" -c 'import sys; raise SystemExit(sys.version_info[:2] != (3, 10))'; then
    echo "Error: $VENV_DIR is not a usable Python 3.10 virtual environment" >&2
    exit 1
  fi
  PYTHON_BIN="$VENV_DIR/bin/python"
  export PATH="$VENV_DIR/bin:$PATH"
  missing_tools
  if [ "${#MISSING_TOOLS[@]}" -gt 0 ]; then
    echo "Installing missing pycyber build tools into $VENV_DIR: ${MISSING_TOOLS[*]}"
    (unset PIP_ROOT; "$PYTHON_BIN" -m pip install --no-user --ignore-installed \
      --prefix "$VENV_DIR" "${MISSING_TOOLS[@]}")
    missing_tools
    if [ "${#MISSING_TOOLS[@]}" -gt 0 ]; then
      echo "Error: pycyber build tools still missing: ${MISSING_TOOLS[*]}" >&2
      exit 1
    fi
  fi
fi
echo "Using Python interpreter: $PYTHON_BIN"

PROJECT_DIR="$WORK_DIR/project"
DIST_DIR="$WORK_DIR/dist"
mkdir -p "$PROJECT_DIR" "$DIST_DIR"
cp -- packaging/pycyber/{pyproject.toml,setup.py,README.md} "$PROJECT_DIR/"

# Stage package (generates staging/src/pycyber)
if [ "$SKIP_BUILD" = false ]; then
  echo "Staging pycyber package (this may run bazel build)..."
  "$PYTHON_BIN" scripts/release/build_pycyber.py \
    --staging-dir "$PROJECT_DIR/staging"
else
  if [ ! -d packaging/pycyber/staging/src/pycyber ]; then
    echo "Error: --skip-build requires packaging/pycyber/staging/src/pycyber" >&2
    exit 1
  fi
  echo "Copying existing staging (--skip-build)"
  mkdir -p "$PROJECT_DIR/staging"
  cp -RL -- packaging/pycyber/staging/. "$PROJECT_DIR/staging/"
fi

# Build wheel (and sdist unless skipped)
BUILD_ARGS=(--wheel)
if [ "$SKIP_SDIST" = false ]; then
  BUILD_ARGS=(--sdist --wheel)
fi

echo "Running: $PYTHON_BIN -m build ${BUILD_ARGS[*]} --outdir $DIST_DIR $PROJECT_DIR"
"$PYTHON_BIN" -m build "${BUILD_ARGS[@]}" --outdir "$DIST_DIR" "$PROJECT_DIR" || { echo "Build failed" >&2; exit 1; }

shopt -s nullglob
DIST_WHEELS=("$DIST_DIR"/*.whl)
if [ ${#DIST_WHEELS[@]} -eq 0 ]; then
  echo "No wheel was produced in $DIST_DIR" >&2
  exit 1
fi

# Repair wheels with auditwheel on Linux
if [ "$SKIP_AUDITWHEEL" = false ] && [ "$(uname -s)" = "Linux" ]; then
  echo "Running auditwheel repair for Linux wheels..."
  for whl in "${DIST_WHEELS[@]}"; do
    REPAIRED_WHEELS=("$WHEELHOUSE_DIR"/*.whl)
    repaired_count=${#REPAIRED_WHEELS[@]}
    echo "Repairing $whl"
    "$PYTHON_BIN" -m auditwheel repair "$whl" -w "$WHEELHOUSE_DIR" || { echo "auditwheel repair failed for $whl" >&2; exit 1; }
    REPAIRED_WHEELS=("$WHEELHOUSE_DIR"/*.whl)
    if [ "${#REPAIRED_WHEELS[@]}" -le "$repaired_count" ]; then
      echo "auditwheel produced no repaired wheels for $whl in $WHEELHOUSE_DIR" >&2
      exit 1
    fi
  done
else
  if [ "$SKIP_AUDITWHEEL" = false ]; then
    echo "auditwheel repair requires Linux; pass --skip-auditwheel to skip explicitly" >&2
    exit 1
  fi
  echo "Skipping auditwheel (--skip-auditwheel). Copying built wheels to wheelhouse"
  cp "${DIST_WHEELS[@]}" "$WHEELHOUSE_DIR"/
fi

# Copy sdist to wheelhouse if present
DIST_SDISTS=("$DIST_DIR"/*.tar.gz)
if [ "$SKIP_SDIST" = false ] && [ "${#DIST_SDISTS[@]}" -eq 0 ]; then
  echo "No sdist was produced in $DIST_DIR" >&2
  exit 1
fi
if [ ${#DIST_SDISTS[@]} -gt 0 ]; then
  cp "${DIST_SDISTS[@]}" "$WHEELHOUSE_DIR"/
fi

# Collect distributable artifacts only (exclude SHA256SUMS and other side files).
DIST_UPLOADS=("$WHEELHOUSE_DIR"/*.whl "$WHEELHOUSE_DIR"/*.tar.gz)
if [ ${#DIST_UPLOADS[@]} -eq 0 ]; then
  echo "No distribution artifacts found in $WHEELHOUSE_DIR" >&2
  exit 1
fi
python3 scripts/release/check_release_version.py "${VERSION_CHECK_ARGS[@]}" \
  --wheelhouse "$WHEELHOUSE_DIR" >/dev/null

# Run twine check
echo "Running twine check on artifacts..."
"$PYTHON_BIN" -m twine check "${DIST_UPLOADS[@]}" || { echo "twine check failed" >&2; exit 1; }

# Run smoke validation using the provided validation script
if [ "$SKIP_VALIDATE" = false ]; then
  WHEELS=( "$WHEELHOUSE_DIR"/*.whl )
  if [ ${#WHEELS[@]} -eq 0 ]; then
    echo "No wheel found in $WHEELHOUSE_DIR to validate" >&2
    exit 1
  fi
  VALIDATE_WHEEL="${WHEELS[0]}"
  echo "Validating wheel: $VALIDATE_WHEEL"
  "$PYTHON_BIN" scripts/release/validate_pycyber.py --python "$PYTHON_BIN" --wheel "$VALIDATE_WHEEL" || { echo "Validation failed" >&2; exit 1; }
  echo "Running pycyber packaging example coverage..."
  "$PYTHON_BIN" packaging/pycyber/verify_pycyber_examples.py --python "$PYTHON_BIN" --wheel "$VALIDATE_WHEEL" || { echo "Packaging example verification failed" >&2; exit 1; }
  echo "Running pycyber example smoke tests via Bazel..."
  BAZEL_TEST_ENV_ARGS=()
  if [ -n "${PYTHONUSERBASE:-}" ]; then
    BAZEL_TEST_ENV_ARGS+=("--test_env=PYTHONUSERBASE=$PYTHONUSERBASE")
  fi
  bazel build --config=ci //:core
  CORE_RUNTIME="$(realpath "$(bazel cquery --config=ci //:core --output=files)")"
  BAZEL_TEST_ENV_ARGS+=("--test_env=WHEELOS_RUNTIME_ROOT=$CORE_RUNTIME")
  bazel test --config=ci "${BAZEL_TEST_ENV_ARGS[@]}" \
    //examples/pycyber:examples_smoke_test \
    --test_output=errors || { echo "Example smoke test failed" >&2; exit 1; }
else
  echo "Skipping validation (--skip-validate)"
fi

# Create SHA256SUMS
echo "Creating SHA256SUMS in $WHEELHOUSE_DIR"
if ! (cd "$WHEELHOUSE_DIR" && sha256sum -- ./*.whl ./*.tar.gz > SHA256SUMS); then
  echo "Failed to generate pycyber SHA256SUMS" >&2
  exit 1
fi

echo "Build and validation finished successfully. Artifacts are in: $WHEELHOUSE_DIR"
echo "With twine installed, upload to PyPI: python3 -m twine upload $WHEELHOUSE_DIR/*.whl $WHEELHOUSE_DIR/*.tar.gz"
echo "To upload to TestPyPI: python3 -m twine upload --repository testpypi $WHEELHOUSE_DIR/*.whl $WHEELHOUSE_DIR/*.tar.gz"

cleanup_workdir 0
