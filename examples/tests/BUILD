load("@rules_pkg//:pkg.bzl", "pkg_deb", "pkg_tar")
load("@rules_python//python:defs.bzl", "py_test")
load("//runtime:runtime.bzl", "runtime_archive")

package(default_visibility = ["//visibility:public"])

# Delivery test archives reuse //:core directly instead of defining a second runtime_product.
runtime_archive(
    name = "delivery_archive",
    runtime = "//:core",
    visibility = ["//visibility:private"],
)

pkg_tar(
    name = "delivery_tar",
    extension = "tar.gz",
    package_file_name = "robot.tar.gz",
    visibility = ["//visibility:private"],
    deps = [":delivery_archive"],
)

pkg_tar(
    name = "delivery_deb_data",
    package_dir = "/opt/wheelos/robot",
    visibility = ["//visibility:private"],
    deps = [":delivery_archive"],
)

pkg_deb(
    name = "delivery_deb",
    architecture = select({
        "@platforms//cpu:aarch64": "arm64",
        "@platforms//cpu:x86_64": "amd64",
    }),
    data = ":delivery_deb_data",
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
    description = "WheelOS example robot runtime",
    maintainer = "WheelOS",
    package = "wheelos-robot",
    version = "1.0.6",
    visibility = ["//visibility:private"],
)

py_test(
    name = "native_runtime_test",
    size = "medium",
    srcs = ["native_runtime_test.py"],
    args = ["$(rootpath //:core)"],
    data = ["//:core"],
)

py_test(
    name = "runtime_smoke_test",
    size = "medium",
    srcs = ["runtime_smoke_test.py"],
    args = ["$(rootpath //:core)"],
    data = ["//:core"],
)

py_test(
    name = "native_delivery_test",
    size = "large",
    srcs = [
        "native_delivery_test.py",
        "native_runtime_test.py",
    ],
    args = [
        "$(rootpath :delivery_tar)",
        "$(rootpath :delivery_deb)",
        "$(rootpath //:core_deb)",
    ],
    data = [
        ":delivery_deb",
        ":delivery_tar",
        "//:core_deb",
    ],
    main = "native_delivery_test.py",
    tags = ["manual"],
)

py_test(
    name = "runtime_delivery_test",
    size = "large",
    srcs = ["runtime_delivery_test.py"],
    args = [
        "$(rootpath :delivery_tar)",
        "$(rootpath :delivery_deb)",
    ],
    data = [
        "runtime_smoke_test.py",
        ":delivery_deb",
        ":delivery_tar",
    ],
    tags = ["manual"],
)

test_suite(
    name = "native_acceptance_tests",
    tags = ["manual"],
    tests = [
        ":native_delivery_test",
        ":native_runtime_test",
        ":runtime_smoke_test",
        "//cyber/tools/cyber_launch:cyber_launch_test",
        "//runtime:materialize_runtime_test",
        "//runtime:runtime_monitor_test",
        "//scripts/release:release_scripts_test",
        "//tests/e2e:harness_test",
    ],
)
