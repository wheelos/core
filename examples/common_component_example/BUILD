load("@rules_cc//cc:defs.bzl", "cc_binary", "cc_library")
load("//runtime:product.bzl", "runtime_product")
load("//runtime:runtime.bzl", "runtime_module")

package(default_visibility = ["//visibility:public"])

runtime_module(
    name = "common_component_example",
    components = [":libcommon_component_example.so"],
    dags = [":common.dag"],
    executables = [
        ":channel_prediction_writer",
        ":channel_test_writer",
    ],
    launches = [":common.launch"],
)

runtime_product(
    name = "runtime",
    default_launch = "launch/common_component_example/common.launch",
    modules = [":common_component_example"],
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
