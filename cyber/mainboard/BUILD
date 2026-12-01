load("@rules_cc//cc:defs.bzl", "cc_binary", "cc_library", "cc_test")

package(default_visibility = ["//:internal"])

cc_library(
    name = "module_controller",
    srcs = [
        "module_argument.cc",
        "module_controller.cc",
    ],
    hdrs = [
        "module_argument.h",
        "module_controller.h",
    ],
    deps = [
        "//cyber:cyber_core",
        "//cyber/common:resource_manager",
        "//cyber/proto:dag_conf_cc_proto",
    ],
)

cc_binary(
    name = "mainboard",
    srcs = ["mainboard.cc"],
    linkopts = ["-pthread"],
    linkstatic = False,
    visibility = ["//visibility:public"],
    deps = [
        ":module_controller",
    ],
)

cc_test(
    name = "module_controller_test",
    size = "small",
    srcs = ["module_controller_test.cc"],
    deps = [
        ":module_controller",
        "@com_google_googletest//:gtest_main",
    ],
)
