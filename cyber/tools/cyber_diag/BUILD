load("@rules_python//python:defs.bzl", "py_binary", "py_library", "py_test")

package(
    default_visibility = ["//:internal"],
)

exports_files(["cyber_diag.py"])

py_library(
    name = "cyber_diag_lib",
    srcs = ["cyber_diag.py"],
    imports = ["."],
)

py_binary(
    name = "cyber_diag",
    srcs = ["cyber_diag.py"],
    visibility = ["//visibility:public"],
    deps = [
        "//cyber/python/pycyber:cyber",
    ],
)

py_test(
    name = "cyber_diag_test",
    size = "small",
    srcs = ["cyber_diag_test.py"],
    deps = [
        ":cyber_diag_lib",
    ],
)
