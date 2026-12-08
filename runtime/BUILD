load("@rules_cc//cc:defs.bzl", "cc_binary", "cc_library")
load("@rules_python//python:defs.bzl", "py_binary", "py_library", "py_test")
load("//cyber:runtime.bzl", "cyber_runtime")
load(":runtime.bzl", "runtime_archive")
load(":runtime_test.bzl", "runtime_analysis_tests")

package(default_visibility = ["//visibility:public"])

exports_files([
    "materialize_runtime.py",
    "runtime.bzl",
    "empty",
])

py_library(
    name = "runtime_support",
    srcs = ["materialize_runtime.py"],
)

py_binary(
    name = "materialize_runtime",
    srcs = ["materialize_runtime.py"],
)

py_library(
    name = "python_runtime",
    deps = [
        "//cyber/proto:record_py_pb2",
        "//cyber/proto:role_attributes_py_pb2",
        "//cyber/python/pycyber",
    ],
)

py_test(
    name = "materialize_runtime_test",
    srcs = ["materialize_runtime_test.py"],
    deps = [":runtime_support"],
)

runtime_analysis_tests(name = "analysis_tests")

py_binary(
    name = "fixture_diagnose",
    testonly = True,
    srcs = ["tests/diagnose.py"],
    main = "tests/diagnose.py",
)

cc_library(
    name = "fixture_dependency",
    testonly = True,
    srcs = ["tests/fixture_dependency.cc"],
    linkstatic = False,
)

cc_binary(
    name = "libfixture_component.so",
    testonly = True,
    srcs = ["tests/fixture_component.cc"],
    linkshared = True,
    linkstatic = False,
    deps = [":fixture_dependency"],
)

cyber_runtime(
    name = "fixture_layout",
    testonly = True,
    cyber_conf = "tests/example.conf",
    modules = [":example"],
    python_runtime = [],
    tools = {},
)

runtime_archive(
    name = "fixture_archive",
    testonly = True,
    runtime = ":fixture_layout",
)

py_test(
    name = "runtime_library_test",
    srcs = ["runtime_library_test.py"],
    data = [":fixture_layout"],
)

py_test(
    name = "runtime_monitor_test",
    srcs = ["runtime_monitor_test.py"],
    data = ["//:core"],
)
