load("@rules_python//python:defs.bzl", "py_binary", "py_library", "py_test")

package(
    default_visibility = ["//:internal"],
)

exports_files(["cyber_channel.py"])

py_library(
    name = "cyber_channel_lib",
    srcs = ["cyber_channel.py"],
    imports = ["."],
    deps = [
        "//cyber/proto:role_attributes_py_pb2",
        "//cyber/python/pycyber:cyber",
        "//cyber/python/pycyber:cyber_time",
    ],
)

py_binary(
    name = "cyber_channel",
    srcs = ["cyber_channel.py"],
    visibility = ["//visibility:public"],
    deps = [
        "//cyber/proto:role_attributes_py_pb2",
        "//cyber/python/pycyber:cyber",
        "//cyber/python/pycyber:cyber_time",
    ],
)

py_test(
    name = "cyber_channel_test",
    size = "small",
    srcs = ["cyber_channel_test.py"],
    deps = [
        ":cyber_channel_lib",
    ],
)
