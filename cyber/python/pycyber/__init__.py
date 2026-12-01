#!/usr/bin/env python3
"""Canonical WheelOS Cyber RT Python bindings."""

import os
from pathlib import Path


def _bootstrap_runtime_root() -> None:
    """Default WHEELOS_RUNTIME_ROOT to bundled config when unset."""
    if os.environ.get("WHEELOS_RUNTIME_ROOT"):
        return

    package_dir = Path(__file__).resolve().parent
    bundled_conf = package_dir / "conf" / "cyber.pb.conf"
    if bundled_conf.is_file() and not bundled_conf.is_symlink():
        os.environ["WHEELOS_RUNTIME_ROOT"] = str(package_dir)
        return

    runfiles_dir = os.environ.get("RUNFILES_DIR")
    if runfiles_dir:
        base = Path(runfiles_dir)
        if base.is_dir():
            candidates = [base, *(p for p in base.iterdir() if p.is_dir())]
            for workspace in candidates:
                conf_file = workspace / "cyber" / "conf" / "cyber.pb.conf"
                if conf_file.is_file():
                    os.environ["WHEELOS_RUNTIME_ROOT"] = str(
                        conf_file.resolve().parents[1]
                    )
                    return

    manifest = os.environ.get("RUNFILES_MANIFEST_FILE")
    if manifest and os.path.isfile(manifest):
        with open(manifest, encoding="utf-8") as handle:
            for entry in handle:
                logical, sep, resolved = entry.rstrip("\n").partition(" ")
                if sep and logical.endswith("cyber/conf/cyber.pb.conf"):
                    os.environ["WHEELOS_RUNTIME_ROOT"] = str(
                        Path(resolved).resolve().parents[1]
                    )
                    return


_bootstrap_runtime_root()
