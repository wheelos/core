load("@rules_cc//cc:defs.bzl", "cc_library", "cc_test")

package(default_visibility = ["//:internal"])

cc_library(
    name = "common",
    deps = [
        "//cyber/common:environment",
        "//cyber/common:file",
        "//cyber/common:global_data",
        "//cyber/common:log",
        "//cyber/common:macros",
        "//cyber/common:resource_manager",
        "//cyber/common:time_conversion",
        "//cyber/common:types",
        "//cyber/common:util",
    ],
)

cc_library(
    name = "file",
    srcs = ["file.cc"],
    hdrs = ["file.h"],
    visibility = ["//visibility:public"],
    deps = [
        "//cyber/common:log",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_test(
    name = "file_test",
    size = "small",
    srcs = ["file_test.cc"],
    deps = [
        ":file",
        ":resource_manager",
        "//cyber/proto:unit_test_cc_proto",
        "@com_google_googletest//:gtest_main",
    ],
)

cc_library(
    name = "resource_manager",
    srcs = ["resource_manager.cc"],
    hdrs = ["resource_manager.h"],
    visibility = ["//visibility:public"],
    deps = [
        "//cyber/common:environment",
        "//cyber/common:file",
        "//cyber/common:log",
        "@com_google_protobuf//:protobuf",
    ],
)

cc_library(
    name = "log",
    hdrs = ["log.h"],
    visibility = ["//visibility:public"],
    deps = [
        "//cyber:binary",
        "@com_github_google_glog//:glog",
    ],
)

cc_test(
    name = "log_test",
    size = "small",
    srcs = ["log_test.cc"],
    deps = [
        ":log",
        "@com_google_googletest//:gtest_main",
    ],
)

cc_library(
    name = "environment",
    hdrs = ["environment.h"],
    deps = [
        "//cyber/common:log",
    ],
)

cc_test(
    name = "environment_test",
    size = "small",
    srcs = ["environment_test.cc"],
    deps = [
        ":environment",
        "@com_google_googletest//:gtest_main",
    ],
)

cc_library(
    name = "global_data",
    srcs = ["global_data.cc"],
    hdrs = ["global_data.h"],
    data = [
        "//cyber:cyber_conf",
    ],
    deps = [
        "//cyber/base:atomic_hash_map",
        "//cyber/base:atomic_rw_lock",
        "//cyber/common:environment",
        "//cyber/common:file",
        "//cyber/common:macros",
        "//cyber/common:resource_manager",
        "//cyber/common:util",
        "//cyber/proto:cyber_conf_cc_proto",
    ],
)

cc_test(
    name = "global_data_test",
    size = "small",
    srcs = ["global_data_test.cc"],
    deps = [
        ":global_data",
        "@com_google_googletest//:gtest_main",
    ],
)

cc_test(
    name = "macros_test",
    size = "small",
    srcs = ["macros_test.cc"],
    deps = [
        ":macros",
        "@com_google_googletest//:gtest_main",
    ],
)

cc_library(
    name = "macros",
    hdrs = ["macros.h"],
    visibility = ["//visibility:public"],
    deps = [
        "//cyber/base:macros",
    ],
)

cc_library(
    name = "time_conversion",
    hdrs = ["time_conversion.h"],
    deps = ["@com_google_absl//absl/time"],
)

cc_test(
    name = "time_conversion_test",
    size = "small",
    srcs = ["time_conversion_test.cc"],
    deps = [
        ":time_conversion",
        "@com_google_googletest//:gtest_main",
    ],
)

cc_library(
    name = "types",
    hdrs = ["types.h"],
)

cc_library(
    name = "util",
    hdrs = ["util.h"],
)
