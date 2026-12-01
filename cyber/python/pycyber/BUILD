load("@rules_python//python:defs.bzl", "py_library", "py_test")

package(default_visibility = ["//visibility:public"])

py_library(
    name = "internal",
    srcs = [
        "__init__.py",
        "_internal.py",
    ],
    data = [
        "//cyber:runtime_resources",
        "//cyber/python/internal:_cyber_wrapper",
    ],
    imports = [".."],
)

py_library(
    name = "cyber_time",
    srcs = ["cyber_time.py"],
    imports = [".."],
    deps = [":internal"],
)

py_library(
    name = "cyber",
    srcs = ["cyber.py"],
    imports = [".."],
    deps = [
        ":internal",
        "@com_google_protobuf//:protobuf_python",
    ],
)

py_library(
    name = "cyber_timer",
    srcs = ["cyber_timer.py"],
    imports = [".."],
    deps = [
        ":cyber",
        ":internal",
    ],
)

py_library(
    name = "parameter",
    srcs = ["parameter.py"],
    imports = [".."],
    deps = [":internal"],
)

py_library(
    name = "record",
    srcs = ["record.py"],
    imports = [".."],
    deps = [
        ":cyber",
        ":internal",
        "@com_google_protobuf//:protobuf_python",
    ],
)

py_library(
    name = "proto",
    srcs = ["proto/__init__.py"],
    imports = [".."],
    deps = ["//cyber/proto:record_py_pb2"],
)

py_library(
    name = "pycyber",
    imports = [".."],
    deps = [
        ":cyber",
        ":cyber_time",
        ":cyber_timer",
        ":parameter",
        ":proto",
        ":record",
    ],
)

py_test(
    name = "bootstrap_test",
    size = "small",
    srcs = ["bootstrap_test.py"],
    deps = [":pycyber"],
)
