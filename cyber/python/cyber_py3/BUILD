load("@rules_python//python:defs.bzl", "py_library")

package(default_visibility = ["//visibility:public"])

filegroup(
    name = "runtime_files",
    srcs = glob(["*.py"]),
)

py_library(
    name = "internal",
    srcs = [
        "__init__.py",
        "_internal.py",
    ],
    deps = ["//cyber/python/pycyber:internal"],
)

py_library(
    name = "cyber_time",
    srcs = ["cyber_time.py"],
    deps = [
        ":internal",
        "//cyber/python/pycyber:cyber_time",
    ],
)

py_library(
    name = "cyber",
    srcs = ["cyber.py"],
    deps = [
        ":internal",
        "//cyber/python/pycyber:cyber",
    ],
)

py_library(
    name = "cyber_timer",
    srcs = ["cyber_timer.py"],
    deps = [
        ":cyber",
        ":internal",
        "//cyber/python/pycyber:cyber_timer",
    ],
)

py_library(
    name = "parameter",
    srcs = ["parameter.py"],
    deps = [
        ":internal",
        "//cyber/python/pycyber:parameter",
    ],
)

py_library(
    name = "record",
    srcs = ["record.py"],
    deps = [
        ":cyber",
        ":internal",
        "//cyber/python/pycyber:record",
    ],
)
