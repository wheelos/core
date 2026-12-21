load("@rules_python//python:defs.bzl", "py_binary", "py_library", "py_test")

package(
    default_visibility = ["//:internal"],
)

exports_files(["cyber_service.py"])

py_library(
    name = "cyber_service_lib",
    srcs = ["cyber_service.py"],
    imports = ["."],
    deps = [
        "//cyber/proto:role_attributes_py_pb2",
        "//cyber/python/pycyber:cyber",
    ],
)

py_binary(
    name = "cyber_service",
    srcs = ["cyber_service.py"],
    visibility = ["//visibility:public"],
    deps = [
        "//cyber/proto:role_attributes_py_pb2",
        "//cyber/python/pycyber:cyber",
    ],
)

py_test(
    name = "cyber_service_test",
    size = "small",
    srcs = ["cyber_service_test.py"],
    deps = [
        ":cyber_service_lib",
    ],
)
