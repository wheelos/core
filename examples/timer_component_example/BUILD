load("@rules_cc//cc:defs.bzl", "cc_binary", "cc_library")
load("//runtime:product.bzl", "runtime_product")
load("//runtime:runtime.bzl", "runtime_module")

package(default_visibility = ["//visibility:public"])

runtime_module(
    name = "timer_component_example",
    components = [":libtimer_component_example.so"],
    dags = [":timer.dag"],
    launches = [":timer.launch"],
)

runtime_product(
    name = "runtime",
    default_dag = "dag/timer_component_example/timer.dag",
    modules = [":timer_component_example"],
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
