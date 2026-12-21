load("@rules_python//python:defs.bzl", "py_binary", "py_library", "py_test")

package(
    default_visibility = ["//:internal"],
)

exports_files(["cyber_node.py"])

py_library(
    name = "cyber_node_lib",
    srcs = ["cyber_node.py"],
    imports = ["."],
    deps = [
        "//cyber/proto:role_attributes_py_pb2",
        "//cyber/python/pycyber:cyber",
    ],
)

py_binary(
    name = "cyber_node",
    srcs = ["cyber_node.py"],
    visibility = ["//visibility:public"],
    deps = [
        "//cyber/proto:role_attributes_py_pb2",
        "//cyber/python/pycyber:cyber",
    ],
)

py_test(
    name = "cyber_node_test",
    size = "small",
    srcs = ["cyber_node_test.py"],
    deps = [
        ":cyber_node_lib",
    ],
)
