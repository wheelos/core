load("@rules_cc//cc:defs.bzl", "cc_binary")
load("//runtime:runtime.bzl", "runtime_module")

package(default_visibility = ["//visibility:public"])

runtime_module(
    name = "native_module",
    executables = [
        ":pod_image_publisher",
        ":pod_image_subscriber",
    ],
    module_name = "zero_copy",
)

cc_binary(
    name = "pod_image_publisher",
    srcs = ["pod_image_publisher.cc"],
    deps = [
        "//cyber",
        "//cyber:init",
        "//cyber/transport/message:pod_message",
    ],
)

cc_binary(
    name = "pod_image_subscriber",
    srcs = ["pod_image_subscriber.cc"],
    deps = [
        "//cyber",
        "//cyber:init",
        "//cyber/transport/message:pod_message",
    ],
)
