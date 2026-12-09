load("@rules_cc//cc:defs.bzl", "cc_binary", "cc_library", "cc_test")
load("@rules_cuda//cuda:defs.bzl", "cuda_library", "requires_cuda")
load("@rules_python//python:defs.bzl", "py_test")
load("//runtime:runtime.bzl", "runtime_module", "runtime_product")

package(default_visibility = ["//visibility:public"])

runtime_module(
    name = "robot_launch",
    launches = ["robot.launch"],
    module_name = "robot",
)

runtime_module(
    name = "native_examples",
    executables = [
        ":listener",
        ":listener_fb",
        ":paramserver",
        ":record",
        ":service",
        ":talker",
        ":talker_fb",
    ],
    module_name = "examples",
)

runtime_module(
    name = "native_python_examples",
    executables = ["//examples/pycyber:example"],
    module_name = "python_examples",
)

runtime_product(
    name = "robot",
    modules = [
        ":native_examples",
        ":native_python_examples",
        ":robot_launch",
        "//examples/common_component_example:native_module",
        "//examples/record_play:native_module",
        "//examples/timer_component_example:native_module",
    ],
)

py_test(
    name = "native_runtime_test",
    size = "medium",
    srcs = ["native_runtime_test.py"],
    args = ["$(rootpath :robot)"],
    data = [":robot"],
)

py_test(
    name = "native_delivery_test",
    size = "large",
    srcs = [
        "native_delivery_test.py",
        "native_runtime_test.py",
    ],
    args = [
        "$(rootpath //:robot_tar)",
        "$(rootpath //:robot_deb)",
        "$(rootpath //:core_deb)",
    ],
    data = [
        "//:core_deb",
        "//:robot_deb",
        "//:robot_tar",
    ],
    main = "native_delivery_test.py",
    tags = ["manual"],
)

test_suite(
    name = "native_acceptance_tests",
    tags = ["manual"],
    tests = [
        ":native_delivery_test",
        ":native_runtime_test",
        ":runtime_smoke_test",
        "//cyber/tools/cyber_launch:cyber_launch_test",
        "//runtime:materialize_runtime_test",
        "//runtime:runtime_monitor_test",
        "//scripts/release:release_scripts_test",
        "//tests/e2e:harness_test",
    ],
)

runtime_module(
    name = "gpu_examples",
    executables = [
        ":gpu_inference_listener",
        ":gpu_inference_talker",
        ":gpu_listener",
        ":gpu_talker",
    ],
)

runtime_product(
    name = "gpu_runtime",
    modules = [":gpu_examples"],
)

py_test(
    name = "gpu_runtime_smoke_test",
    size = "medium",
    srcs = ["gpu_runtime_smoke_test.py"],
    args = ["$(rootpath :gpu_runtime)"],
    data = [":gpu_runtime"],
    tags = [
        "exclusive",
        "local",
    ],
    target_compatible_with = requires_cuda(),
)

py_test(
    name = "runtime_smoke_test",
    size = "medium",
    srcs = ["runtime_smoke_test.py"],
    args = ["$(rootpath //:robot_tar)"],
    data = ["//:robot_tar"],
)

py_test(
    name = "runtime_delivery_test",
    size = "large",
    srcs = ["runtime_delivery_test.py"],
    args = [
        "$(rootpath //:robot_tar)",
        "$(rootpath //:robot_deb)",
    ],
    data = [
        "runtime_smoke_test.py",
        "//:robot_deb",
        "//:robot_tar",
    ],
    tags = ["manual"],
)

cc_binary(
    name = "talker",
    srcs = ["talker.cc"],
    deps = [
        "//cyber",
        "//examples/proto:examples_cc_proto",
    ],
)

cc_binary(
    name = "listener",
    srcs = ["listener.cc"],
    deps = [
        "//cyber",
        "//examples/proto:examples_cc_proto",
    ],
)

cc_binary(
    name = "talker_fb",
    srcs = ["talker_fb.cc"],
    deps = [
        "//cyber",
        "//cyber/message:flatbuffers_message",
        "//examples/proto:examples_flatbuffers",
    ],
)

cc_binary(
    name = "listener_fb",
    srcs = ["listener_fb.cc"],
    deps = [
        "//cyber",
        "//cyber/message:flatbuffers_message",
        "//examples/proto:examples_flatbuffers",
    ],
)

cc_binary(
    name = "paramserver",
    srcs = ["paramserver.cc"],
    deps = [
        "//cyber",
        "//cyber/parameter",
    ],
)

cc_binary(
    name = "service",
    srcs = ["service.cc"],
    deps = [
        "//cyber",
        "//examples/proto:examples_cc_proto",
    ],
)

cc_binary(
    name = "record",
    srcs = ["record.cc"],
    deps = [
        "//cyber",
        "//cyber/proto:record_cc_proto",
    ],
)

cc_library(
    name = "gpu_image_meta",
    hdrs = ["gpu_image_meta.h"],
)

cuda_library(
    name = "gpu_classifier_kernel",
    srcs = ["gpu_classifier_kernel.cu"],
    hdrs = ["gpu_classifier_kernel.h"],
    features = ["-nvcc_extended_lambda"],
    target_compatible_with = requires_cuda(),
    deps = ["@cuda//:cuda_runtime"],
)

cc_binary(
    name = "gpu_talker",
    srcs = ["gpu_talker.cc"],
    target_compatible_with = requires_cuda(),
    deps = [
        ":gpu_image_meta",
        "//cyber",
        "//cyber/gpu:gpu_writer",
        "@cuda//:cuda_runtime",
    ],
)

cc_binary(
    name = "gpu_listener",
    srcs = ["gpu_listener.cc"],
    target_compatible_with = requires_cuda(),
    deps = [
        ":gpu_image_meta",
        "//cyber",
        "//cyber/gpu:gpu_reader",
        "@cuda//:cuda_runtime",
    ],
)

cc_binary(
    name = "gpu_inference_talker",
    srcs = ["gpu_inference_talker.cc"],
    target_compatible_with = requires_cuda(),
    deps = [
        ":gpu_image_meta",
        "//cyber",
        "//cyber/gpu:gpu_writer",
        "@cuda//:cuda_runtime",
    ],
)

cc_binary(
    name = "gpu_inference_listener",
    srcs = ["gpu_inference_listener.cc"],
    target_compatible_with = requires_cuda(),
    deps = [
        ":gpu_classifier_kernel",
        ":gpu_image_meta",
        "//cyber",
        "//cyber/gpu:gpu_reader",
        "@cuda//:cuda_runtime",
    ],
)

cc_test(
    name = "gpu_classifier_kernel_test",
    srcs = ["gpu_classifier_kernel_test.cc"],
    target_compatible_with = requires_cuda(),
    deps = [
        ":gpu_classifier_kernel",
        "@com_google_googletest//:gtest_main",
        "@cuda//:cuda_runtime",
    ],
)
