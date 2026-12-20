load("@rules_python//python:defs.bzl", "py_binary", "py_test")
load("//runtime:runtime.bzl", "runtime_module")

package(default_visibility = ["//:internal"])

runtime_module(
    name = "native_module",
    executables = [":example"],
    module_name = "python_examples",
    visibility = ["//visibility:public"],
)

py_binary(
    name = "example",
    srcs = [
        "client.py",
        "example.py",
        "listener.py",
        "parameter.py",
        "service.py",
        "talker.py",
        "time.py",
        "timer.py",
    ],
    main = "example.py",
    deps = [
        "//cyber/proto:unit_test_py_pb2",
        "//cyber/python/pycyber:cyber",
        "//cyber/python/pycyber:cyber_time",
        "//cyber/python/pycyber:cyber_timer",
        "//cyber/python/pycyber:parameter",
    ],
)

py_binary(
    name = "record",
    srcs = ["record.py"],
    deps = [
        "//cyber/proto:unit_test_py_pb2",
        "//cyber/python/pycyber:record",
    ],
)

py_binary(
    name = "time",
    srcs = ["time.py"],
    deps = [
        "//cyber/python/pycyber:cyber_time",
    ],
)

py_binary(
    name = "timer",
    srcs = ["timer.py"],
    deps = [
        "//cyber/proto:unit_test_py_pb2",
        "//cyber/python/pycyber:cyber",
        "//cyber/python/pycyber:cyber_timer",
    ],
)

py_binary(
    name = "talker",
    srcs = ["talker.py"],
    deps = [
        "//cyber/proto:unit_test_py_pb2",
        "//cyber/python/pycyber:cyber",
    ],
)

py_binary(
    name = "listener",
    srcs = ["listener.py"],
    deps = [
        "//cyber/proto:unit_test_py_pb2",
        "//cyber/python/pycyber:cyber",
    ],
)

py_binary(
    name = "parameter",
    srcs = ["parameter.py"],
    deps = [
        "//cyber/proto:unit_test_py_pb2",
        "//cyber/python/pycyber:cyber",
        "//cyber/python/pycyber:parameter",
    ],
)

py_binary(
    name = "service",
    srcs = ["service.py"],
    deps = [
        "//cyber/proto:unit_test_py_pb2",
        "//cyber/python/pycyber:cyber",
    ],
)

py_binary(
    name = "client",
    srcs = ["client.py"],
    deps = [
        "//cyber/proto:unit_test_py_pb2",
        "//cyber/python/pycyber:cyber",
    ],
)

py_binary(
    name = "record_trans",
    srcs = ["record_trans.py"],
    deps = [
        "//cyber/python/pycyber:cyber",
        "//cyber/python/pycyber:record",
    ],
)

py_test(
    name = "examples_smoke_test",
    srcs = ["examples_smoke_test.py"],
    data = glob(["*.py"]),
    deps = [
        "//cyber/proto:record_py_pb2",
        "//cyber/proto:unit_test_py_pb2",
        "//cyber/python/pycyber",
    ],
)

py_binary(
    name = "record_channel_info",
    srcs = ["record_channel_info.py"],
    deps = [
        "//cyber/proto:record_py_pb2",
        "//cyber/python/pycyber:cyber",
        "//cyber/python/pycyber:record",
    ],
)
