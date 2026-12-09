load("@rules_cc//cc:defs.bzl", "cc_binary", "cc_library")
load("//runtime:runtime.bzl", "runtime_module", "runtime_product")

package(default_visibility = ["//visibility:public"])

runtime_module(
    name = "native_module",
    components = [":libtimer_component_example.so"],
    dags = [":timer.dag"],
    launches = [":timer.launch"],
    module_name = "timer_component_example",
)

runtime_product(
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
