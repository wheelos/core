"""Source-built, relocatable Cyber runtime contributions and products."""

load("@rules_cc//cc/common:cc_info.bzl", "CcInfo")
load("@rules_python//python:py_info.bzl", "PyInfo")

RuntimeModuleInfo = provider(
    doc = "A namespaced module contribution, independent of its final product.",
    fields = {
        "name": "Stable module name.",
        "entries": "List of (File, relative installation destination) pairs.",
        "libraries": "Declared transitive shared libraries.",
        "executables": "Module executable destinations.",
    },
)

RuntimeProductInfo = provider(
    doc = "One complete, relocatable runtime installation.",
    fields = {
        "root": "Materialized runtime tree artifact.",
        "modes": "Executable keys captured before Bazel normalizes tree modes.",
    },
)

def _safe_key(path):
    if not path or path.startswith("/") or "\\" in path:
        fail("unsafe runtime destination: " + repr(path))
    for part in (path[:-1] if path.endswith("/") else path).split("/"):
        if part in ["", ".", ".."]:
            fail("unsafe runtime destination: " + repr(path))
    return path

def _module_name(name):
    _safe_key(name)
    if "/" in name:
        fail("module_name must be one path segment: " + name)

def _owned(name, destination):
    _safe_key(destination)
    if destination.startswith("share/core/"):
        fail("reserved core runtime destination: " + destination)
    if destination.startswith("assets/models/") and not destination.startswith("assets/models/" + name + "/"):
        fail("module %s cannot own %s" % (name, destination))
    prefixes = [
        "conf/" + name + "/",
        "dag/" + name + "/",
        "launch/" + name + "/",
        "share/" + name + "/",
        "assets/" + name + "/",
        "assets/models/" + name + "/",
    ]
    if not any([destination.startswith(prefix) for prefix in prefixes]):
        fail("module %s cannot own %s; shared Cyber configuration is owned by runtime_product" % (name, destination))
    if destination in ["conf/" + name + "/cyber.pb.conf"]:
        fail("shared Cyber configuration is owned by runtime_product")

def _mapped_files(mapping):
    entries = []
    for target, destination in mapping.items():
        _safe_key(destination)
        files = target[DefaultInfo].files.to_list()
        if not files and not destination.endswith("/"):
            fail("required runtime input is empty: " + str(target.label))
        if not destination.endswith("/") and len(files) != 1:
            fail("exact runtime destination requires one file: " + destination)
        for file in files:
            if file.is_directory:
                path = destination.rstrip("/") + "/"
            else:
                path = destination + file.basename if destination.endswith("/") else destination
            entries.append((file, path))
    return entries

def runtime_category_path(short_path, category):
    """Return a file's path below its first category directory, or its basename.

    Args:
        short_path: Source file's Bazel short path.
        category: Category directory name.

    Returns:
        A safe runtime-relative path.
    """
    parts = short_path.split("/")
    if parts[0] == "..":
        parts = parts[2:]
    relative = [parts[-1]]
    for i in range(len(parts) - 1):
        if parts[i] == category:
            relative = parts[i + 1:]
            break
    return _safe_key("/".join(relative))

def _runfile_path(path, workspace, root = False):
    if path.startswith("../"):
        key = path[3:]
    else:
        key = path if root else workspace + "/" + path
    return _safe_key(key)

def _runfile_key(file, workspace):
    return _runfile_path(file.short_path, workspace)

def _runfiles(target, prefix, workspace, empty):
    entries = []
    runfiles = target[DefaultInfo].default_runfiles
    if runfiles:
        for file in runfiles.files.to_list():
            entries.append((file, prefix + "/" + _runfile_key(file, workspace)))
        for link in runfiles.symlinks.to_list():
            entries.append((link.target_file, prefix + "/" + _runfile_path(link.path, workspace)))
        for link in runfiles.root_symlinks.to_list():
            entries.append((link.target_file, prefix + "/" + _runfile_path(link.path, workspace, root = True)))
        for path in runfiles.empty_filenames.to_list():
            entries.append((empty, prefix + "/" + _runfile_path(path, workspace)))
    mapping = target[DefaultInfo].files_to_run.repo_mapping_manifest
    if mapping:
        entries.append((mapping, prefix + "/_repo_mapping"))
    return entries

def _libraries(targets):
    libraries = []
    for target in targets:
        if CcInfo in target:
            for linker_input in target[CcInfo].linking_context.linker_inputs.to_list():
                for library in linker_input.libraries:
                    for file in [library.dynamic_library, library.resolved_symlink_dynamic_library]:
                        if file:
                            libraries.append(file)
        info = target[DefaultInfo]
        files = info.files.to_list()
        if info.default_runfiles:
            files += info.default_runfiles.files.to_list()
        for file in files:
            if file.basename.startswith("lib") and (".so" in file.basename or file.basename.endswith(".dylib")):
                libraries.append(file)
    return depset(libraries)

def _module_impl(ctx):
    name = ctx.attr.module_name or ctx.label.name
    _module_name(name)
    entries = _mapped_files(ctx.attr.files)
    for _, destination in entries:
        _owned(name, destination)
    for targets, prefix in [
        (ctx.attr.confs, "conf/%s/" % name),
        (ctx.attr.dags, "dag/%s/" % name),
        (ctx.attr.launches, "launch/%s/" % name),
        (ctx.attr.assets, "assets/%s/" % name),
    ]:
        for target in targets:
            for file in target[DefaultInfo].files.to_list():
                if file.is_directory:
                    fail("runtime directory input must use files mapping: " + str(target.label))
                entries.append((file, prefix + runtime_category_path(file.short_path, prefix.split("/")[0])))
    executables = []
    for target in ctx.attr.components:
        files = target[DefaultInfo].files.to_list()
        if not files:
            fail("runtime component target produced no files: " + str(target.label))
        for file in files:
            destination = "lib/" + file.basename
            entries.append((file, destination))
        entries += _runfiles(target, "share/" + name + "/runfiles", ctx.workspace_name, ctx.file._empty_file)
    for target in ctx.attr.executables:
        executable = target[DefaultInfo].files_to_run.executable
        if not executable:
            fail("runtime executable target has no executable: " + str(target.label))
        destination = "bin/" + name + "/" + executable.basename
        entries.append((executable, destination))
        executables.append(destination)
        entries += _runfiles(target, destination + ".runfiles", ctx.workspace_name, ctx.file._empty_file)
    for _, destination in entries:
        if not (destination.startswith("bin/") or destination.startswith("lib/")):
            _owned(name, destination)
    libraries = _libraries(ctx.attr.components + ctx.attr.executables)
    return [
        RuntimeModuleInfo(name = name, entries = entries, libraries = libraries, executables = executables),
        DefaultInfo(files = depset([file for file, _ in entries], transitive = [libraries])),
    ]

runtime_module = rule(
    implementation = _module_impl,
    attrs = {
        "components": attr.label_list(allow_files = True),
        "module_name": attr.string(),
        "executables": attr.label_list(),
        "confs": attr.label_list(allow_files = True),
        "dags": attr.label_list(allow_files = True),
        "launches": attr.label_list(allow_files = True),
        "assets": attr.label_list(allow_files = True),
        "files": attr.label_keyed_string_dict(allow_files = True),
        "_empty_file": attr.label(default = Label("//runtime:empty"), allow_single_file = True),
    },
)

def _overridable_module_config(destination):
    return any([destination.startswith(prefix) for prefix in ["conf/", "dag/", "launch/"]])

def _layout_impl(ctx):
    modules = []
    product_entries = _mapped_files(ctx.attr.files)
    product_overrides = {}
    for file, destination in product_entries:
        if destination.startswith("bin/") or destination.startswith("share/core/"):
            fail("reserved core runtime destination: " + destination)
        if _overridable_module_config(destination) and not file.is_directory:
            product_overrides[destination] = True
    entries = list(product_entries)
    libraries = []
    executables = []
    for target in ctx.attr.modules:
        info = target[RuntimeModuleInfo]
        if info.name in modules:
            fail("duplicate runtime module name: " + info.name)
        modules.append(info.name)
        for file, destination in info.entries:
            if destination in product_overrides and _overridable_module_config(destination) and not file.is_directory:
                continue
            entries.append((file, destination))
        libraries.append(info.libraries)
        executables += info.executables
    for file in ctx.files.cyber_conf:
        entries.append((file, "conf/" + file.basename))
    tool_targets = ctx.attr.tools.keys()
    for target, destination in ctx.attr.tools.items():
        if destination.endswith(".py"):
            destination = destination[:-3]
        _safe_key(destination)
        executable = target[DefaultInfo].files_to_run.executable
        files = target[DefaultInfo].files.to_list()
        if not executable and len(files) != 1:
            fail("core runtime tool requires one executable or file: " + str(target.label))
        entries.append((executable or files[0], destination))
        executables.append(destination)
        entries += _runfiles(target, destination + ".runfiles", ctx.workspace_name, ctx.file._empty_file)
    python_imports = []
    for target in ctx.attr.python_runtime:
        entries += _runfiles(target, "lib/python", ctx.workspace_name, ctx.file._empty_file)
        if PyInfo in target:
            python_imports += target[PyInfo].imports.to_list()
        libraries.append(_libraries([target]))
    libraries.append(_libraries(tool_targets))
    library_files = depset(transitive = libraries).to_list()
    root = ctx.actions.declare_directory(ctx.label.name)
    modes = ctx.actions.declare_file(ctx.label.name + ".modes.json")
    manifest = ctx.actions.declare_file(ctx.label.name + ".manifest.json")
    ctx.actions.write(manifest, json.encode({
        "files": [[file.path, destination] for file, destination in entries],
        "libraries": [file.path for file in library_files],
        "modules": modules,
        "executables": executables,
        "python_imports": sorted(depset(python_imports).to_list()),
    }))
    ctx.actions.run(
        executable = ctx.executable._materializer,
        arguments = ["--modes", modes.path, manifest.path, root.path],
        inputs = depset([manifest] + [file for file, _ in entries] + library_files),
        tools = [ctx.attr._materializer[DefaultInfo].files_to_run],
        outputs = [root, modes],
        mnemonic = "RuntimeLayout",
        progress_message = "Assembling unified runtime %{label}",
    )
    return [
        RuntimeProductInfo(root = root, modes = modes),
        DefaultInfo(files = depset([root]), runfiles = ctx.runfiles(files = [root])),
        OutputGroupInfo(manifest = depset([manifest])),
    ]

runtime_product = rule(
    implementation = _layout_impl,
    attrs = {
        "modules": attr.label_list(providers = [RuntimeModuleInfo]),
        "files": attr.label_keyed_string_dict(allow_files = True),
        "cyber_conf": attr.label(default = Label("//cyber:cyber_conf"), allow_files = True),
        "tools": attr.label_keyed_string_dict(
            allow_files = True,
            default = {
                Label("//cyber/mainboard"): "bin/mainboard",
                Label("//cyber/tools/cyber_launch:cyber_launch.py"): "bin/cyber_launch.py",
                Label("//cyber/tools/cyber_recorder"): "bin/cyber_recorder",
                Label("//cyber/tools/cyber_monitor"): "bin/cyber_monitor",
                Label("//cyber/tools/cyber_node:cyber_node.py"): "bin/cyber_node.py",
                Label("//cyber/tools/cyber_channel:cyber_channel.py"): "bin/cyber_channel.py",
                Label("//cyber/tools/cyber_diag:cyber_diag.py"): "bin/cyber_diag.py",
                Label("//cyber/tools/cyber_service:cyber_service.py"): "bin/cyber_service.py",
            },
        ),
        "python_runtime": attr.label_list(default = [Label("//runtime:python_runtime")]),
        "_materializer": attr.label(default = Label("//runtime:materialize_runtime"), executable = True, cfg = "exec"),
        "_empty_file": attr.label(default = Label("//runtime:empty"), allow_single_file = True),
    },
)

def _archive_impl(ctx):
    info = ctx.attr.runtime[RuntimeProductInfo]
    archive = ctx.actions.declare_file(ctx.label.name + ".tar")
    ctx.actions.run(
        executable = ctx.executable._materializer,
        arguments = ["--archive", "--modes", info.modes.path, info.root.path, archive.path],
        inputs = [info.root, info.modes],
        tools = [ctx.attr._materializer[DefaultInfo].files_to_run],
        outputs = [archive],
        mnemonic = "RuntimeArchive",
    )
    return [DefaultInfo(files = depset([archive]))]

runtime_archive = rule(
    implementation = _archive_impl,
    attrs = {
        "runtime": attr.label(mandatory = True, providers = [RuntimeProductInfo]),
        "_materializer": attr.label(
            default = Label("//runtime:materialize_runtime"),
            executable = True,
            cfg = "exec",
        ),
    },
)
