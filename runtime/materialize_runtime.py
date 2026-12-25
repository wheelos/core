#!/usr/bin/env python3
"""Copy only declared runtime inputs into a relocatable installation."""

import argparse
import hashlib
import json
import os
import posixpath
import shutil
import tarfile
from pathlib import Path, PurePosixPath

DATA_ROOTS = ("conf", "dag", "launch", "assets", "models")


def _digest(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.digest()


def safe_destination(value):
    """Reject ambiguous or escaping installation keys before touching output."""
    if (
        not value
        or "\\" in value
        or "\x00" in value
        or value.startswith("/")
        or any(part in ("", ".", "..") for part in value.rstrip("/").split("/"))
    ):
        raise ValueError(f"unsafe runtime destination: {value!r}")
    return PurePosixPath(value)


SETUP = """#!/usr/bin/env bash
_wheelos_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)" || return 1
_wheelos_old="${WHEELOS_RUNTIME_ROOT:-}"
_wheelos_strip() {
  local part result=""
  local -a parts
  IFS=: read -r -a parts <<< "$1"
  for part in "${parts[@]}"; do
    [[ -n "$part" ]] || continue
    if [[ -n "$_wheelos_old" &&
      ( "$part" == "$_wheelos_old" || "$part" == "$_wheelos_old/"* ) ]]; then
      continue
    fi
    result="${result:+$result:}$part"
  done
  REPLY="$result"
}
_wheelos_strip "${PATH:-}"; PATH="$_wheelos_root/bin${REPLY:+:$REPLY}"
_wheelos_strip "${LD_LIBRARY_PATH:-}"
LD_LIBRARY_PATH="$_wheelos_root/lib${REPLY:+:$REPLY}"
_wheelos_strip "${PYTHONPATH:-}"
PYTHONPATH="$_wheelos_root/lib/python${REPLY:+:$REPLY}"
for _wheelos_python in "$_wheelos_root"/lib/python/*; do
  if [[ -d "$_wheelos_python" ]]; then
    PYTHONPATH="$PYTHONPATH:$_wheelos_python"
  fi
done
while IFS= read -r _wheelos_python; do
  if [[ -n "$_wheelos_python" ]]; then
    PYTHONPATH="$PYTHONPATH:$_wheelos_root/lib/python/$_wheelos_python"
  fi
done < "$_wheelos_root/share/core/python_imports"
export WHEELOS_RUNTIME_ROOT="$_wheelos_root" PATH LD_LIBRARY_PATH PYTHONPATH
export CYBER_DOMAIN_ID="${CYBER_DOMAIN_ID:-80}"
if [[ -z "${TERM:-}" ||
  ( "$TERM" == dumb && "$(declare -p TERM 2>/dev/null)" != "declare -x "* ) ]]; then
  TERM=xterm
fi
export TERM
if [[ -z "${TERMINFO+x}" && "$TERM" =~ ^[a-zA-Z0-9_.+-]+$ ]]; then
  printf -v _wheelos_term_hex '%x' "'${TERM:0:1}"
  for _wheelos_terminfo in /etc/terminfo /lib/terminfo /usr/share/terminfo; do
    if [[ -f "$_wheelos_terminfo/${TERM:0:1}/$TERM" ||
          -f "$_wheelos_terminfo/$_wheelos_term_hex/$TERM" ]]; then
      export TERMINFO="$_wheelos_terminfo"
      break
    fi
  done
fi
if [[ -z "${GLOG_log_dir:-}" && -z "${GLOG_logtostderr:-}" ]]; then
  export GLOG_logtostderr=1
fi
unset -f _wheelos_strip
unset _wheelos_root _wheelos_old _wheelos_python REPLY
unset _wheelos_terminfo _wheelos_term_hex
"""


def materialize(manifest, root, mode_manifest=None):
    """Validate all contributions, then copy files (not source-tree symlinks)."""
    root = Path(root).absolute()
    modules = manifest.get("modules", [])
    if len(set(modules)) != len(modules):
        raise ValueError("duplicate runtime module name")
    for key in modules + manifest.get("python_imports", []):
        safe_destination(key)
    generated = {
        "share/core/python_imports": "".join(
            key + "\n" for key in sorted(set(manifest.get("python_imports", [])))
        ),
        "bin/setup.bash": SETUP,
    }
    executables = manifest.get("executables", [])
    for destination in executables:
        safe_destination(destination)
    copies = {}
    repo_mappings = {}
    interpreter_links = {}
    declared = {}
    for source, destination in manifest.get("files", []):
        source = Path(source)
        if destination.endswith("/") and not source.is_dir():
            destination += source.name
        declared[str(safe_destination(destination))] = source

    def add(source, destination):
        key = str(safe_destination(destination))
        source = Path(source)
        link_key = key
        seen = set()
        while source.is_symlink() and (
            not source.exists() or (link_key == key and ".venv/bin/python" in key)
        ):
            if source in seen:
                raise ValueError(f"cyclic declared runtime symlink: {source}")
            seen.add(source)
            link = source.readlink()
            if link.is_absolute():
                raise ValueError(f"undeclared runtime symlink target: {source}")
            link_key = str(
                safe_destination(
                    posixpath.normpath(str(PurePosixPath(link_key).parent / str(link)))
                )
            )
            if link_key not in declared:
                raise FileNotFoundError(
                    f"required runtime symlink target is not declared: {link_key}"
                )
            source = declared[link_key]
        if ".venv/bin/python" in key and link_key != key:
            # Copies lose the interpreter symlink Python uses to find stdlib.
            interpreter_links[key] = link_key
        if not source.exists():
            raise FileNotFoundError(f"required runtime input is missing: {source}")
        if source.is_dir():
            for child in sorted(source.rglob("*")):
                if child.is_file():
                    add(child, str(PurePosixPath(key) / child.relative_to(source)))
                elif not child.is_dir():
                    raise ValueError(f"unsupported runtime input: {child}")
            return
        if not source.is_file():
            raise ValueError(f"unsupported runtime input: {source}")
        if key in generated:
            raise ValueError(f"reserved core runtime destination: {key}")
        if key.endswith("/_repo_mapping"):
            mappings = repo_mappings.setdefault(key, {})
            for line in source.read_text().splitlines():
                fields = line.split(",")
                if (
                    len(fields) not in (2, 3)
                    or not fields[1]
                    or (len(fields) == 3 and not fields[2])
                ):
                    raise ValueError(
                        f"invalid repository mapping in {source}: {line!r}"
                    )
                mapping_key = (fields[0], fields[1])
                canonical_repo = fields[2] if len(fields) == 3 else fields[1]
                previous = mappings.get(mapping_key)
                if previous and previous[0] != canonical_repo:
                    raise ValueError(
                        "conflicting repository mappings for "
                        f"{mapping_key[0]},{mapping_key[1]}"
                    )
                if previous is None or (
                    len(fields) == 3 and len(previous[1].split(",")) == 2
                ):
                    mappings[mapping_key] = (canonical_repo, line)
            return
        if key in copies:
            previous = copies[key]
            content_conflict = previous != source and _digest(previous) != _digest(
                source
            )
            mode_conflict = key.split("/", 1)[0] not in DATA_ROOTS and bool(
                previous.stat().st_mode & 0o111
            ) != bool(source.stat().st_mode & 0o111)
            if content_conflict or mode_conflict:
                raise ValueError(f"conflicting runtime contents at {key}")
        else:
            copies[key] = source

    for source, destination in manifest.get("files", []):
        if destination.endswith("/") and not Path(source).is_dir():
            destination += Path(source).name
        add(source, destination)
    library_destinations = {}
    for item in manifest.get("libraries", []):
        source, destination = (
            item if isinstance(item, list) else (item, "lib/" + Path(item).name)
        )
        add(source, destination)
        if destination.startswith("lib/"):
            library_destinations.setdefault(Path(source).resolve(), destination)
    for destination, source in copies.items():
        if destination.startswith("lib/python/") and destination.endswith(".so"):
            library_destinations.setdefault(source.resolve(), destination)
    if "conf/cyber.pb.conf" in copies:
        library_destinations.setdefault(
            copies["conf/cyber.pb.conf"].resolve(), "conf/cyber.pb.conf"
        )
    for destination in executables:
        if destination not in copies:
            raise FileNotFoundError(f"required runtime executable: {destination}")
    keys = set(copies) | set(repo_mappings) | set(generated)
    standard_directories = (
        "assets",
        "assets/models",
        "bin",
        "conf",
        "dag",
        "launch",
        "lib",
        "lib/python",
    )
    for key in keys:
        if key in standard_directories:
            raise ValueError(f"runtime file/directory conflict: {key}")
        for parent in PurePosixPath(key).parents:
            if str(parent) in keys:
                raise ValueError(f"runtime file/directory conflict: {key}")
        target = root / key
        if not target.resolve().is_relative_to(root.resolve()):
            raise ValueError(f"runtime destination escapes root: {key}")
    root.mkdir(parents=True, exist_ok=True)
    for directory in ("assets/models", "bin", "conf", "dag", "launch", "lib/python"):
        (root / directory).mkdir(parents=True, exist_ok=True)
    for key, source in copies.items():
        target = root / key
        target.parent.mkdir(parents=True, exist_ok=True)
        library = library_destinations.get(source.resolve())
        if library and library != key and (".runfiles/" in key or "/runfiles/" in key):
            target.symlink_to(os.path.relpath(root / library, target.parent))
            continue
        shutil.copy2(source, target)
        data = key.split("/", 1)[0] in DATA_ROOTS
        target.chmod(0o755 if not data and source.stat().st_mode & 0o111 else 0o644)
    for key, link_key in interpreter_links.items():
        target = root / key
        target.unlink()
        target.symlink_to(os.path.relpath(root / link_key, target.parent))
    for key, mappings in repo_mappings.items():
        target = root / key
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(
            "\n".join(sorted(value[1] for value in mappings.values())) + "\n"
            if mappings
            else ""
        )
        target.chmod(0o644)
    for key, contents in generated.items():
        target = root / key
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(contents)
        target.chmod(0o755 if key.startswith("bin/") else 0o644)
    for destination in executables:
        target = root / destination
        target.chmod(target.stat().st_mode | 0o111)
    if mode_manifest is not None:
        Path(mode_manifest).write_text(
            json.dumps(
                [key for key in sorted(keys) if (root / key).stat().st_mode & 0o111]
            )
        )


def archive_tree(root, destination, mode_manifest):
    root = Path(root)
    executable_keys = set(json.loads(Path(mode_manifest).read_text()))
    standard_directories = (
        "assets",
        "bin",
        "conf",
        "dag",
        "launch",
        "lib",
        "lib/python",
    )
    with tarfile.open(destination, "w") as archive:
        for directory in standard_directories:
            info = tarfile.TarInfo(directory)
            info.type = tarfile.DIRTYPE
            info.mode = 0o755
            info.mtime = 0
            archive.addfile(info)
        for source in sorted(root.rglob("*")):
            relative = source.relative_to(root).as_posix()
            if relative in standard_directories and source.is_dir():
                continue
            actual_source = source
            seen = set()
            while actual_source.is_symlink() and actual_source.readlink().is_absolute():
                if actual_source in seen:
                    raise ValueError(f"cyclic archive input: {source}")
                seen.add(actual_source)
                actual_source = actual_source.readlink()
            info = archive.gettarinfo(str(actual_source), arcname=relative)
            info.uid = info.gid = 0
            info.uname = info.gname = ""
            info.mtime = 0
            if info.isdir():
                info.mode = 0o755
            elif info.isfile():
                info.mode = 0o755 if relative in executable_keys else 0o644
            if info.isfile():
                with actual_source.open("rb") as stream:
                    archive.addfile(info, stream)
            else:
                archive.addfile(info)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archive", action="store_true")
    parser.add_argument("--modes", type=Path)
    parser.add_argument("source", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    if args.archive:
        if args.modes is None:
            parser.error("--archive requires source, destination and --modes")
        archive_tree(args.source, args.destination, args.modes)
    else:
        materialize(json.loads(args.source.read_text()), args.destination, args.modes)


if __name__ == "__main__":
    main()
