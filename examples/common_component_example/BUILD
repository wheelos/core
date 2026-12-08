load("@rules_cc//cc:defs.bzl", "cc_binary", "cc_library")
load("//cyber:runtime.bzl", "cyber_module", "cyber_runtime")

package(default_visibility = ["//visibility:public"])

cyber_module(
    name = "native_module",
    components = [":libcommon_component_example.so"],
    dags = [":common.dag"],
    executables = [
        ":channel_prediction_writer",
        ":channel_test_writer",
    ],
    launches = [":common.launch"],
    module_name = "common_component_example",
)

cyber_runtime(
    name = "robot",
    modules = [":native_module"],
)

cc_binary(
    name = "libcommon_component_example.so",
    linkshared = True,
    linkstatic = False,
    deps = [":common_component_example_lib"],
)

cc_library(
    name = "common_component_example_lib",
    srcs = ["common_component_example.cc"],
    hdrs = ["common_component_example.h"],
    visibility = ["//visibility:private"],
    deps = [
        "//cyber",
        "//examples/proto:examples_cc_proto",
    ],
)

cc_binary(
    name = "channel_test_writer",
    srcs = ["channel_test_writer.cc"],
    deps = [
        "//cyber",
        "//examples/proto:examples_cc_proto",
    ],
)

cc_binary(
    name = "channel_prediction_writer",
    srcs = ["channel_prediction_writer.cc"],
    deps = [
        "//cyber",
        "//examples/proto:examples_cc_proto",
    ],
)
