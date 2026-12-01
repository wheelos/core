load("@rules_python//python:defs.bzl", "py_binary")

package(
    default_visibility = ["//:internal"],
)

exports_files(["cyber_channel.py"])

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
