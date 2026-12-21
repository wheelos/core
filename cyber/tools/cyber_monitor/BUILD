load("@rules_cc//cc:defs.bzl", "cc_binary", "cc_library", "cc_test")

package(default_visibility = ["//:internal"])

cc_binary(
    name = "cyber_monitor",
    srcs = [
        "cyber_topology_message.cc",
        "general_channel_message.cc",
        "general_message.cc",
        "general_message_base.cc",
        "main.cc",
        "renderable_message.cc",
        "screen.cc",
    ],
    data = ["//cyber:runtime_resources"],
    linkopts = ["-pthread"],
    visibility = ["//visibility:public"],
    deps = [
        ":cyber_topology_message",
        ":general_channel_message",
        ":screen",
        "//cyber:init",
        "//cyber/service_discovery:topology_manager",
        "@ncurses",
    ],
)

cc_library(
    name = "cyber_topology_message",
    hdrs = ["cyber_topology_message.h"],
    deps = [
        ":renderable_message",
    ],
)

cc_library(
    name = "general_channel_message",
    hdrs = ["general_channel_message.h"],
    deps = [
        ":general_message",
        ":general_message_base",
        ":screen",
        "//cyber",
        "//cyber/message:raw_message",
        "//cyber/record:record_message",
        "//cyber/transport/message:pod_message",
    ],
)

cc_library(
    name = "general_message",
    hdrs = ["general_message.h"],
    deps = [
        ":general_message_base",
        "//cyber",
        "//cyber/message:raw_message",
    ],
)

cc_library(
    name = "general_message_base",
    hdrs = ["general_message_base.h"],
    deps = [
        ":renderable_message",
    ],
)

cc_library(
    name = "renderable_message",
    hdrs = ["renderable_message.h"],
    deps = [
        ":screen",
    ],
)

cc_library(
    name = "screen",
    hdrs = ["screen.h"],
)

cc_test(
    name = "cyber_monitor_test",
    size = "small",
    srcs = [
        "cyber_monitor_test.cc",
        "general_channel_message.cc",
        "general_message.cc",
        "general_message_base.cc",
        "renderable_message.cc",
        "screen.cc",
    ],
    deps = [
        ":cyber_topology_message",
        ":general_channel_message",
        "//cyber/transport/message:pod_message",
        "@com_google_googletest//:gtest_main",
        "@ncurses",
    ],
)
