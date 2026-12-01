#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(git rev-parse --show-toplevel)"
BAZEL_BIN="${BAZEL_BIN:-$(command -v bazelisk || command -v bazel)}"
WORK_DIR="$(mktemp -d)"
trap 'rm -rf "${WORK_DIR}"' EXIT

cp "${REPO_ROOT}/.bazelversion" "${WORK_DIR}/.bazelversion"

cat > "${WORK_DIR}/MODULE.bazel" <<'EOF'
module(name = "wheelos_core_sdk_consumer", version = "0.0.0")

bazel_dep(name = "wheelos_core", version = "1.0.6")
bazel_dep(name = "rules_cc", version = "0.2.26")
bazel_dep(name = "rules_python", version = "2.4.1")

python = use_extension("@rules_python//python/extensions:python.bzl", "python")
python.toolchain(
    is_default = True,
    python_version = "3.10",
)
EOF

cat > "${WORK_DIR}/BUILD.bazel" <<'EOF'
load("@rules_cc//cc:defs.bzl", "cc_binary")
load("@rules_python//python:defs.bzl", "py_binary")

cc_binary(
    name = "cpp_consumer",
    srcs = ["cpp_consumer.cc"],
    deps = ["@wheelos_core//cyber:cyber"],
)

py_binary(
    name = "python_consumer",
    srcs = ["python_consumer.py"],
    deps = ["@wheelos_core//cyber/python/pycyber"],
)
EOF

cat > "${WORK_DIR}/cpp_consumer.cc" <<'EOF'
#include "cyber/cyber.h"

int main() {
  return 0;
}
EOF

cat > "${WORK_DIR}/python_consumer.py" <<'EOF'
from pycyber import cyber
from pycyber.proto import record_pb2

assert cyber is not None
assert hasattr(record_pb2, "Header")
EOF

(
  cd "${WORK_DIR}"
  "${BAZEL_BIN}" build \
    --registry=https://bcr.wheelos.cn/ \
    --registry=https://bcr.bazel.build/ \
    --lockfile_mode=off \
    --cxxopt=-std=c++17 \
    --override_module=wheelos_core="${REPO_ROOT}" \
    //:cpp_consumer \
    //:python_consumer \
    @wheelos_core//cyber:runtime_tools
  "${BAZEL_BIN}" run \
    --registry=https://bcr.wheelos.cn/ \
    --registry=https://bcr.bazel.build/ \
    --lockfile_mode=off \
    --cxxopt=-std=c++17 \
    --override_module=wheelos_core="${REPO_ROOT}" \
    //:python_consumer
  "${BAZEL_BIN}" run \
    --registry=https://bcr.wheelos.cn/ \
    --registry=https://bcr.bazel.build/ \
    --lockfile_mode=off \
    --cxxopt=-std=c++17 \
    --override_module=wheelos_core="${REPO_ROOT}" \
    @wheelos_core//cyber/tools/cyber_launch:cyber_launch -- --help
)
