load("@rules_python//python:defs.bzl", "py_binary", "py_test")

package(
    default_visibility = ["//:internal"],
)

exports_files(
    ["cyber_launch.py"],
    visibility = ["//visibility:public"],
)

# FIXME(all): python module deps
py_binary(
    name = "cyber_launch",
    srcs = ["cyber_launch.py"],
    data = [
        "//cyber:runtime_resources",
        "//cyber/mainboard",
    ],
    visibility = ["//visibility:public"],
)

py_test(
    name = "cyber_launch_test",
    srcs = [
        "cyber_launch.py",
        "cyber_launch_test.py",
    ],
    main = "cyber_launch_test.py",
)
