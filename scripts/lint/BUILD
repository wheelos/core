load("@rules_python//python:defs.bzl", "py_test")

py_test(
    name = "lint_test",
    size = "small",
    srcs = ["lint_test.py"],
    data = ["lint.sh"],
    visibility = ["//visibility:public"],
)
