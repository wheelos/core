#!/usr/bin/env python3
"""Entrypoint shared by source, installed, and packaged runtimes."""

import argparse
import hashlib
import json
import os
from pathlib import Path


def command(root, arguments):
    """Return an argv, leaving configuration overlay resolution to Cyber."""
    root = Path(root).resolve()
    parser = argparse.ArgumentParser(description=__doc__)
    selection = parser.add_mutually_exclusive_group()
    selection.add_argument("--dag")
    selection.add_argument("--launch")
    parser.add_argument("arguments", nargs=argparse.REMAINDER)
    options = parser.parse_args(arguments)
    extra = options.arguments
    if extra[:1] == ["--"]:
        extra = extra[1:]
    dag, launch = options.dag, options.launch
    if not dag and not launch:
        manifest = root / "conf/runtime.json"
        defaults = json.loads(manifest.read_text()) if manifest.is_file() else {}
        dag, launch = defaults.get("default_dag"), defaults.get("default_launch")
    if bool(dag) == bool(launch):
        parser.error("select exactly one --dag or --launch (or a runtime default)")
    if launch:
        if extra:
            parser.error("extra mainboard arguments cannot be used with --launch")
        return [
            "python3",
            str(root / "bin/cyber_launch.py"),
            "start",
            launch,
        ]
    return [str(root / "bin/mainboard"), "-d", dag, *extra]


def environment(root, inherited=None):
    """Use one work/config root, never the caller's Bazel library cache."""
    root = Path(root).resolve()
    env = dict(os.environ if inherited is None else inherited)
    env["APOLLO_ROOT_DIR"] = env["CYBER_PATH"] = str(root)
    env["WHEELOS_RUNTIME_ROOT"] = str(root)
    env.setdefault("WHEELOS_ASSET_ROOT", str(root / "assets"))
    env["LD_LIBRARY_PATH"] = str(root / "lib")
    if env.get("WHEELOS_RUNTIME_LIBRARY_PATH"):
        env["LD_LIBRARY_PATH"] += ":" + env["WHEELOS_RUNTIME_LIBRARY_PATH"]
    path_entries = [str(root / "bin/commands")]
    modules_bin = root / "bin/modules"
    if modules_bin.is_dir():
        path_entries.extend(
            str(path) for path in sorted(modules_bin.iterdir()) if path.is_dir()
        )
    if env.get("PATH"):
        path_entries.append(env["PATH"])
    env["PATH"] = os.pathsep.join(path_entries)
    python = root / "python"
    paths = [str(python)]
    if python.is_dir():
        paths.extend(str(path) for path in sorted(python.iterdir()) if path.is_dir())
    imports = root / "share/core/python_imports"
    if imports.is_file():
        paths.extend(str(python / key) for key in imports.read_text().splitlines())
    env["PYTHONPATH"] = os.pathsep.join(paths)
    if "GLOG_log_dir" not in env:
        env.setdefault("GLOG_logtostderr", "1")
    # A caller's Bazel runfiles must not redirect installed Python programs.
    for key in ("RUNFILES_DIR", "RUNFILES_MANIFEST_FILE", "JAVA_RUNFILES"):
        env.pop(key, None)
    return env


def _validate_required_key(key):
    if (
        not key
        or key.startswith("/")
        or "\\" in key
        or any(part in ("", ".", "..") for part in key.split("/"))
    ):
        raise ValueError(f"unsafe required runtime key: {key!r}")


def _required_path(root, key):
    _validate_required_key(key)
    path = (root / key).resolve()
    if not path.is_relative_to(root) or not path.is_file():
        raise ValueError(f"required runtime input is missing or escapes root: {key}")
    return path


def _optional_required_path(root, key):
    _validate_required_key(key)
    path = root
    parts = key.split("/")
    for index, part in enumerate(parts):
        path /= part
        if not os.path.lexists(path):
            return None
        resolved = path.resolve()
        if not resolved.is_relative_to(root) or not path.exists():
            raise ValueError(
                f"required runtime input is missing or escapes root: {key}"
            )
        if index < len(parts) - 1 and not path.is_dir():
            raise ValueError(f"required runtime input parent is not a directory: {key}")
    return _required_path(root, key)


def validate_required(root, env):
    """Validate reviewed deployment inputs before starting any components."""
    manifest = Path(root) / "conf/runtime.json"
    requirements = json.loads(manifest.read_text()) if manifest.is_file() else {}
    configs = requirements.get("required_configs", [])
    assets = requirements.get("required_assets", {})
    for keys, variable, default in (
        (configs, "WHEELOS_CONFIG_ROOT", None),
        (assets, "WHEELOS_ASSET_ROOT", str(Path(root) / "assets")),
    ):
        if not keys:
            continue
        configured = env.get(variable, default)
        roots = configured.split(os.pathsep) if configured else []
        if not roots or any(not item or not Path(item).is_absolute() for item in roots):
            raise ValueError(f"{variable} must be an explicit absolute directory")
        if variable == "WHEELOS_ASSET_ROOT" and len(roots) != 1:
            raise ValueError(f"{variable} must be a single absolute directory")
        selected = [Path(item).resolve() for item in roots]
        if any(not item.is_dir() for item in selected):
            raise ValueError(f"{variable} contains a missing directory")
        for key in keys:
            path = None
            for candidate in selected:
                path = _optional_required_path(candidate, key)
                if path is None:
                    continue
                break
            if path is None:
                raise ValueError(f"required runtime input is missing: {key}")
            if variable == "WHEELOS_CONFIG_ROOT" and path.is_relative_to(
                Path(root).resolve()
            ):
                raise ValueError(f"required config must be external: {key}")
            if variable == "WHEELOS_ASSET_ROOT":
                digest = hashlib.sha256()
                with path.open("rb") as stream:
                    for block in iter(lambda: stream.read(1024 * 1024), b""):
                        digest.update(block)
                if digest.hexdigest() != assets[key].lower():
                    raise ValueError(f"required runtime asset SHA-256 mismatch: {key}")


def main():
    import sys

    root = Path(__file__).resolve().parents[2]
    arguments = command(root, sys.argv[1:])
    env = environment(root)
    if arguments[0] != "python3":
        validate_required(root, env)
    os.execvpe(arguments[0], arguments, env)


if __name__ == "__main__":
    main()
