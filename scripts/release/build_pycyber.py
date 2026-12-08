#!/usr/bin/env python3

import argparse
import shutil
import subprocess
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]

PY_MODULES = [
    "__init__.py",
    "_internal.py",
    "cyber.py",
    "cyber_time.py",
    "cyber_timer.py",
    "parameter.py",
    "record.py",
]

EXTENSION_TARGETS = {
    "//cyber/python/internal:_cyber_wrapper.so": "_cyber_wrapper.so",
}


def run(*args: str) -> None:
    subprocess.run(args, cwd=REPO_ROOT, check=True)


def resolve_single_bazel_output(target: str) -> Path:
    output = (
        subprocess.check_output(
            [
                "bazel",
                "cquery",
                target,
                "--output=starlark",
                '--starlark:expr="\\n".join([f.path for f in target.files.to_list()])',
            ],
            cwd=REPO_ROOT,
            text=True,
        )
        .strip()
        .splitlines()
    )
    if len(output) != 1:
        raise RuntimeError(f"expected one output for {target}, got {output}")
    return REPO_ROOT / output[0]


def stage_python_modules(src_root: Path) -> None:
    source_root = REPO_ROOT / "cyber" / "python" / "pycyber"
    for module_name in PY_MODULES:
        shutil.copy2(source_root / module_name, src_root / module_name)


def stage_extensions(internal_root: Path) -> None:
    run("bazel", "build", *EXTENSION_TARGETS.keys())
    bazel_bin = REPO_ROOT / "bazel-bin" / "cyber" / "python" / "internal"
    for output_name in EXTENSION_TARGETS.values():
        shutil.copy2(bazel_bin / output_name, internal_root / output_name)


def stage_conf(conf_root: Path) -> None:
    (conf_root / "__init__.py").write_text("")
    for conf_file in (REPO_ROOT / "cyber" / "conf").glob("*.conf"):
        shutil.copy2(conf_file, conf_root / conf_file.name)


def stage_proto(proto_root: Path) -> None:
    run("bazel", "build", "//cyber/proto:record_py_pb2")
    (proto_root / "__init__.py").write_text(
        'from . import record_pb2\n\n__all__ = ["record_pb2"]\n'
    )
    shutil.copy2(
        REPO_ROOT / "cyber" / "proto" / "record.proto", proto_root / "record.proto"
    )
    shutil.copy2(
        resolve_single_bazel_output("//cyber/proto:record_py_pb2"),
        proto_root / "record_pb2.py",
    )


def main() -> None:
    parser = argparse.ArgumentParser(description="Stage pycyber for packaging.")
    parser.add_argument("--staging-dir", type=Path, required=True)
    args = parser.parse_args()
    args.staging_dir.mkdir(parents=True, exist_ok=False)
    src_root = args.staging_dir / "src" / "pycyber"
    internal_root = src_root / "internal"
    conf_root = src_root / "conf"
    proto_root = src_root / "proto"
    for path in (internal_root, conf_root, proto_root):
        path.mkdir(parents=True)
    (internal_root / "__init__.py").write_text("")

    stage_python_modules(src_root)
    stage_extensions(internal_root)
    stage_conf(conf_root)
    stage_proto(proto_root)


if __name__ == "__main__":
    main()
