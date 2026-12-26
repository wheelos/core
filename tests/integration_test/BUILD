load("@rules_cc//cc:defs.bzl", "cc_binary", "cc_library", "cc_test")
load("@rules_cuda//cuda:defs.bzl", "requires_cuda")
load("@rules_python//python:defs.bzl", "py_test")

cc_library(
    name = "examples_test_utils",
    hdrs = ["examples_test_utils.h"],
    deps = ["//cyber:cyber_core"],
)

cc_binary(
    name = "cross_process_lifecycle_helper",
    srcs = ["cross_process_lifecycle_helper.cc"],
    deps = [
        "//cyber:cyber_core",
        "//cyber/service_discovery:topology_manager",
        "//examples/proto:examples_cc_proto",
    ],
)

cc_binary(
    name = "librecorder_input_component.so",
    srcs = [
        "recorder_input_component.cc",
        "recorder_input_component.h",
    ],
    linkshared = True,
    linkstatic = False,
    deps = [
        "//cyber:cyber_core",
        "//examples/proto:examples_cc_proto",
    ],
)

cc_test(
    name = "examples_integration_test",
    size = "small",
    srcs = ["examples_integration_test.cc"],
    data = ["//cyber:cyber_conf"],
    deps = [
        ":examples_test_utils",
        "//cyber:cyber_core",
        "//examples/proto:examples_cc_proto",
        "@com_google_googletest//:gtest",
    ],
)

cc_test(
    name = "examples_stress_test",
    size = "medium",
    srcs = ["examples_stress_test.cc"],
    data = ["//cyber:cyber_conf"],
    deps = [
        ":examples_test_utils",
        "//cyber:cyber_core",
        "//examples/proto:examples_cc_proto",
        "@com_google_googletest//:gtest",
    ],
)

py_test(
    name = "cyber_tools_discovery_test",
    size = "medium",
    timeout = "moderate",
    srcs = ["cyber_tools_discovery_test.py"],
    data = [
        "//cyber:cyber_conf",
        "//cyber/tools/cyber_channel",
        "//cyber/tools/cyber_diag",
        "//cyber/tools/cyber_launch",
        "//cyber/tools/cyber_monitor",
        "//cyber/tools/cyber_node",
        "//cyber/tools/cyber_recorder",
        "//cyber/tools/cyber_service",
    ],
    tags = [
        "exclusive",
        "local",
    ],
    deps = [
        "//cyber/proto:unit_test_py_pb2",
        "//cyber/python/pycyber:cyber",
    ],
)

py_test(
    name = "cross_process_churn_test",
    size = "large",
    timeout = "long",
    srcs = ["cross_process_churn_test.py"],
    data = [
        ":cross_process_lifecycle_helper",
        ":librecorder_input_component.so",
        "//cyber:cyber_conf",
        "//cyber/mainboard",
        "//cyber/tools/cyber_recorder",
    ],
    tags = [
        "exclusive",
        "local",
    ],
)

py_test(
    name = "mainboard_integration_test",
    size = "small",
    srcs = ["mainboard_integration_test.py"],
    data = [
        "//cyber:cyber_conf",
        "//cyber/mainboard",
        "//examples/components/timer_component_example:libtimer_component_example.so",
    ],
)

cc_test(
    name = "cyber_lifecycle_test",
    size = "small",
    srcs = ["cyber_lifecycle_test.cc"],
    data = ["//cyber:cyber_conf"],
    deps = [
        "//cyber:init",
        "@com_google_googletest//:gtest_main",
    ],
)

cc_test(
    name = "core_ad_robustness_test",
    size = "medium",
    timeout = "moderate",
    srcs = ["core_ad_robustness_test.cc"],
    data = ["//cyber:cyber_conf"],
    tags = [
        "exclusive",
        "local",
    ],
    deps = [
        ":examples_test_utils",
        "//cyber:cyber_core",
        "//cyber/message:raw_message",
        "//cyber/metrics",
        "//cyber/transport/message:pod_message",
        "//examples/proto:examples_cc_proto",
        "@com_google_googletest//:gtest",
    ],
)

cc_test(
    name = "core_transport_matrix_test",
    size = "medium",
    timeout = "moderate",
    srcs = ["core_transport_matrix_test.cc"],
    data = ["//cyber:cyber_conf"],
    tags = [
        "exclusive",
        "local",
    ],
    deps = [
        "//cyber:cyber_core",
        "//cyber/proto:unit_test_cc_proto",
        "//cyber/transport/message:pod_message",
        "@com_google_googletest//:gtest",
    ],
)

cc_test(
    name = "pod_zero_copy_stress_test",
    size = "medium",
    timeout = "moderate",
    srcs = ["pod_zero_copy_stress_test.cc"],
    data = ["//cyber:cyber_conf"],
    tags = [
        "exclusive",
        "local",
    ],
    deps = [
        "//cyber:cyber_core",
        "//cyber/transport/message:pod_message",
        "@com_google_googletest//:gtest",
    ],
)

cc_test(
    name = "runtime_metrics_test",
    size = "medium",
    timeout = "moderate",
    srcs = ["runtime_metrics_test.cc"],
    data = ["//cyber:cyber_conf"],
    tags = ["local"],
    deps = [
        "//cyber:cyber_core",
        "//cyber/metrics",
        "//cyber/proto:unit_test_cc_proto",
        "//cyber/scheduler:choreography_context",
        "//cyber/scheduler:processor",
        "@com_google_googletest//:gtest",
    ],
)

cc_test(
    name = "orin_dmabuf_zero_copy_ipc_test",
    size = "medium",
    srcs = ["orin_dmabuf_zero_copy_ipc_test.cc"],
    defines = select({
        "//cyber/transport/nvsci:use_orin_dmabuf_enabled": ["CYBER_USE_ORIN_DMABUF=1"],
        "//conditions:default": [],
    }),
    linkopts = select({
        "//cyber/transport/nvsci:use_orin_dmabuf_enabled": ["-lcuda"],
        "//conditions:default": [],
    }),
    tags = [
        "exclusive",
        "local",
    ],
    target_compatible_with = requires_cuda(),
    deps = [
        "//cyber/transport/nvsci:orin_dmabuf_channel",
        "@com_google_googletest//:gtest_main",
    ] + select({
        "//cyber/transport/nvsci:use_orin_dmabuf_enabled": [
            "@cuda//:cuda_runtime",
            "@jetson_nvmm//:nvbufsurface",
        ],
        "//conditions:default": [],
    }),
)

cc_test(
    name = "gpu_writer_reader_ipc_test",
    size = "medium",
    srcs = ["gpu_writer_reader_ipc_test.cc"],
    tags = [
        "exclusive",
        "local",
    ],
    target_compatible_with = requires_cuda(),
    deps = [
        "//cyber:cyber_core",
        "//cyber/gpu:gpu_reader",
        "//cyber/gpu:gpu_writer",
        "@com_google_googletest//:gtest",
        "@cuda//:cuda_runtime",
    ],
)

cc_test(
    name = "gpu_channel_ipc_session_test",
    size = "small",
    srcs = ["gpu_channel_ipc_session_test.cc"],
    deps = [
        "//cyber/transport/nvsci:gpu_channel_manager",
        "//cyber/transport/nvsci:gpu_control_protocol",
        "@com_google_googletest//:gtest_main",
    ],
)

cc_test(
    name = "gpu_zero_copy_integration_test",
    size = "small",
    srcs = ["gpu_zero_copy_integration_test.cc"],
    target_compatible_with = requires_cuda(),
    deps = [
        "//cyber/transport/nvsci:gpu_channel_session",
        "//cyber/transport/nvsci:gpu_loaned_message",
        "@com_google_googletest//:gtest_main",
        "@cuda//:cuda_runtime",
    ],
)

test_suite(
    name = "examples_regression_tests",
    tests = [
        ":cross_process_churn_test",
        ":cyber_tools_discovery_test",
        ":examples_integration_test",
        ":examples_stress_test",
        ":mainboard_integration_test",
        "//examples/record_play:record_play_test",
    ],
)

test_suite(
    name = "core_tool_matrix_tests",
    tests = [
        ":core_transport_matrix_test",
        ":examples_regression_tests",
        ":runtime_metrics_test",
        "//cyber/python/cyber_py3/test:cyber_test",
        "//cyber/python/cyber_py3/test:cyber_time_test",
        "//cyber/python/cyber_py3/test:cyber_timer_test",
        "//cyber/python/cyber_py3/test:init_test",
        "//cyber/python/cyber_py3/test:parameter_test",
        "//cyber/python/cyber_py3/test:record_test",
        "//cyber/python/cyber_py3/test:shutdown_exit_test",
        "//cyber/transport:transport_test",
        "//cyber/transport/integration_test:hybrid_transceiver_test",
        "//cyber/transport/integration_test:intra_transceiver_test",
        "//cyber/transport/integration_test:rtps_transceiver_test",
        "//cyber/transport/integration_test:shm_transceiver_test",
        "//cyber/transport/rtps:rtps_test",
        "//examples/pycyber:examples_smoke_test",
        "//examples/record_play:record_play_tool_test",
    ],
)
