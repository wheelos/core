load("@rules_cc//cc:defs.bzl", "cc_binary", "cc_library")
load("//cyber:runtime.bzl", "cyber_module", "cyber_runtime")

package(default_visibility = ["//visibility:public"])

cyber_module(
    name = "native_module",
    components = [":libtimer_component_example.so"],
    dags = [":timer.dag"],
    launches = [":timer.launch"],
    module_name = "timer_component_example",
)

cyber_runtime(
    name = "robot",
    modules = [":native_module"],
)

cc_binary(
    name = "libtimer_component_example.so",
    linkshared = True,
    linkstatic = False,
    deps = [":timer_component_example_lib"],
)

cc_library(
    name = "timer_component_example_lib",
    srcs = ["timer_component_example.cc"],
    hdrs = ["timer_component_example.h"],
    visibility = ["//visibility:private"],
    deps = [
        "//cyber",
        "//examples/proto:examples_cc_proto",
    ],
)
