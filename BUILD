load("@bazel_skylib//lib:selects.bzl", "selects")
load("@rules_pkg//:pkg.bzl", "pkg_deb", "pkg_tar")
load("@rules_pkg//pkg:mappings.bzl", "pkg_files", "strip_prefix")
load("//runtime:runtime.bzl", "runtime_archive", "runtime_product")
load("//tools/sdk:cc_headers.bzl", "cc_sdk_headers")

package(default_visibility = ["//:internal"])

# Single development runtime: Core tools plus CPU example modules.
runtime_product(
    name = "core",
    modules = [
        "//examples/components/common_component_example:native_module",
        "//examples/components/timer_component_example:native_module",
        "//examples/cpp:native_module",
        "//examples/pycyber:native_module",
        "//examples/record_play:native_module",
        "//examples/zero_copy:native_module",
    ],
    visibility = ["//visibility:public"],
)

# Tools-only runtime used solely to build //:core_deb without examples.
# Keeping it as a separate target avoids a Starlark transition that would
# recompile all C++ dependencies under a second configuration hash.
runtime_product(
    name = "core_tools",
    modules = [],
    visibility = ["//visibility:private"],
)

runtime_archive(
    name = "core_archive",
    runtime = ":core_tools",
    visibility = ["//visibility:private"],
)

pkg_tar(
    name = "core_deb_opt",
    package_dir = "/opt/wheelos/core",
    visibility = ["//visibility:private"],
    deps = [":core_archive"],
)

pkg_deb(
    name = "core_deb",
    architecture = select({
        "@platforms//cpu:aarch64": "arm64",
        "@platforms//cpu:x86_64": "amd64",
    }),
    data = ":core_deb_opt",
    depends = [
        "libatomic1",
        "libc6 (>= 2.35)",
        "libgcc-s1",
        "libstdc++6",
        "libtinfo6",
        "python3 (>= 3.10)",
        "python3 (<< 3.11)",
        "zlib1g",
    ],
    description = "WheelOS standalone Core product runtime",
    maintainer = "WheelOS",
    package = "wheelos-core",
    version = "1.0.6",
    visibility = ["//visibility:public"],
)

package_group(
    name = "internal",
    packages = [
        "-//tests/public_api/...",
        "//",
        "//cyber/...",
        "//examples/...",
        "//packaging/...",
        "//scripts/...",
        "//tests/...",
        "//tools/...",
    ],
)

config_setting(
    name = "cuda_enabled",
    values = {"define": "with_cuda=true"},
)

config_setting(
    name = "cuda_ipc_enabled",
    values = {"define": "use_cuda_ipc=true"},
)

config_setting(
    name = "nvsci_enabled",
    values = {"define": "use_nvsci=true"},
)

selects.config_setting_group(
    name = "gpu_platform_enabled",
    match_any = [
        ":cuda_enabled",
        ":nvsci_enabled",
    ],
)

cc_sdk_headers(
    name = "wheelos_cyber_headers",
    targets = [
        "//cyber:api",
        "//cyber:init",
        "//cyber:state",
        "//cyber/common:file",
        "//cyber/common:log",
        "//cyber/common:macros",
        "//cyber/common:resource_manager",
        "//cyber/component",
        "//cyber/component:component_base",
        "//cyber/component:timer_component",
        "//cyber/gpu:gpu_reader",
        "//cyber/gpu:gpu_writer",
        "//cyber/message:raw_message",
        "//cyber/node",
        "//cyber/node:reader",
        "//cyber/node:reader_base",
        "//cyber/node:writer",
        "//cyber/node:writer_base",
        "//cyber/parameter",
        "//cyber/parameter:parameter_client",
        "//cyber/parameter:parameter_server",
        "//cyber/proto:clock_cc_proto",
        "//cyber/proto:component_conf_cc_proto",
        "//cyber/proto:dag_conf_cc_proto",
        "//cyber/proto:parameter_cc_proto",
        "//cyber/proto:qos_profile_cc_proto",
        "//cyber/proto:record_cc_proto",
        "//cyber/proto:role_attributes_cc_proto",
        "//cyber/proto:run_mode_conf_cc_proto",
        "//cyber/record:header_builder",
        "//cyber/record:record_base",
        "//cyber/record:record_file_reader",
        "//cyber/record:record_message",
        "//cyber/record:record_reader",
        "//cyber/record:record_viewer",
        "//cyber/record:record_writer",
        "//cyber/service",
        "//cyber/service:client",
        "//cyber/service:client_base",
        "//cyber/service:service_base",
        "//cyber/task",
        "//cyber/time",
        "//cyber/time:clock",
        "//cyber/time:duration",
        "//cyber/time:rate",
        "//cyber/timer",
        "//cyber/tools/cyber_recorder:recorder",
    ],
    visibility = ["//visibility:public"],
)

filegroup(
    name = "wheelos_cyber_public_headers",
    srcs = [":wheelos_cyber_headers"],
    output_group = "public_headers",
    visibility = ["//visibility:public"],
)

filegroup(
    name = "wheelos_cyber_header_manifest",
    srcs = [":wheelos_cyber_headers"],
    output_group = "manifest",
    visibility = ["//tests/public_api:__pkg__"],
)

filegroup(
    name = "wheelos_cyber_public_header_manifest",
    srcs = [":wheelos_cyber_headers"],
    output_group = "public_manifest",
    visibility = ["//tests/public_api:__pkg__"],
)

pkg_files(
    name = "wheelos_cyber_header_files",
    srcs = [":wheelos_cyber_headers"],
    prefix = "/usr/local/include",
    strip_prefix = strip_prefix.from_root(),
)

pkg_files(
    name = "wheelos_cyber_api_manifest_files",
    srcs = [
        ":wheelos_cyber_header_manifest",
        ":wheelos_cyber_public_header_manifest",
    ],
    prefix = "/usr/local/share/wheelos_core",
    strip_prefix = strip_prefix.files_only(),
)

pkg_tar(
    name = "wheelos_cyber_api_manifest",
    srcs = [":wheelos_cyber_api_manifest_files"],
)

pkg_tar(
    name = "wheelos_cyber_sdk",
    visibility = ["//visibility:public"],
    deps = [
        "wheelos_cyber_api_manifest",
        "wheelos_cyber_conf",
        "wheelos_cyber_core",
        "wheelos_cyber_header",
    ],
)

pkg_tar(
    name = "wheelos_cyber_core",
    srcs = [
        "//cyber:cyber_core",
    ],
    mode = "0755",
    package_dir = "/usr/local/lib",
)

pkg_tar(
    name = "wheelos_cyber_header",
    srcs = [":wheelos_cyber_header_files"],
    mode = "0755",
)

pkg_tar(
    name = "wheelos_cyber_conf",
    srcs = [
        "//cyber:cyber_conf",
    ],
    mode = "0644",
    package_dir = "/etc/cyber",
)
