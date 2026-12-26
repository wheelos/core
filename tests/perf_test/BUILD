load("@rules_cc//cc:defs.bzl", "cc_binary", "cc_test")
load("@rules_cuda//cuda:defs.bzl", "requires_cuda")
load("@rules_python//python:defs.bzl", "py_test")

package(default_visibility = ["//visibility:public"])

cc_binary(
    name = "benchmark_monitor",
    srcs = [
        "benchmark_measurement_window.h",
        "benchmark_rate_acceptance.h",
        "benchmark_sequence_tracker.h",
        "cyber_rt_benchmark_suite.cc",
        "fanout_validation.h",
    ],
    data = [
        ":benchmark_pub",
        ":benchmark_roudi",
        ":benchmark_sub",
        "//cyber:cyber_conf",
    ],
    deps = [
        "//cyber:cyber_core",
        "//cyber/proto:unit_test_cc_proto",
        "//cyber/transport/message:pod_message",
    ],
)

cc_binary(
    name = "runtime_metrics_hot_path_benchmark",
    srcs = ["runtime_metrics_hot_path_benchmark.cc"],
    deps = ["//cyber/metrics"],
)

cc_binary(
    name = "runtime_metrics_snapshot_benchmark",
    srcs = ["runtime_metrics_snapshot_benchmark.cc"],
    deps = ["//cyber/metrics"],
)

py_test(
    name = "runtime_metrics_snapshot_benchmark_test",
    size = "small",
    srcs = ["runtime_metrics_snapshot_benchmark_test.py"],
    data = [":runtime_metrics_snapshot_benchmark"],
)

py_test(
    name = "runtime_metrics_hot_path_benchmark_test",
    size = "small",
    srcs = ["runtime_metrics_hot_path_benchmark_test.py"],
    data = [":runtime_metrics_hot_path_benchmark"],
)

cc_binary(
    name = "runtime_metrics_pubsub_benchmark",
    srcs = ["runtime_metrics_pubsub_benchmark.cc"],
    data = ["//cyber:cyber_conf"],
    deps = [
        "//cyber:cyber_core",
        "//cyber/proto:unit_test_cc_proto",
    ],
)

py_test(
    name = "runtime_metrics_pubsub_benchmark_test",
    size = "medium",
    srcs = ["runtime_metrics_pubsub_benchmark_test.py"],
    data = [
        ":runtime_metrics_pubsub_benchmark",
        "//cyber:cyber_conf",
    ],
)

py_test(
    name = "runtime_metrics_compare_test",
    size = "small",
    srcs = [
        "runtime_metrics_compare.py",
        "runtime_metrics_compare_test.py",
    ],
    main = "runtime_metrics_compare_test.py",
)

cc_test(
    name = "benchmark_sequence_tracker_test",
    srcs = [
        "benchmark_sequence_tracker.h",
        "benchmark_sequence_tracker_test.cc",
    ],
    deps = [
        "@com_google_googletest//:gtest_main",
    ],
)

cc_test(
    name = "benchmark_measurement_window_test",
    srcs = [
        "benchmark_measurement_window.h",
        "benchmark_measurement_window_test.cc",
        "benchmark_sequence_tracker.h",
    ],
    deps = [
        "@com_google_googletest//:gtest_main",
    ],
)

cc_test(
    name = "benchmark_rate_acceptance_test",
    srcs = [
        "benchmark_rate_acceptance.h",
        "benchmark_rate_acceptance_test.cc",
    ],
    deps = [
        "@com_google_googletest//:gtest_main",
    ],
)

cc_test(
    name = "fanout_validation_test",
    srcs = [
        "fanout_validation.h",
        "fanout_validation_test.cc",
    ],
    deps = [
        "@com_google_googletest//:gtest_main",
    ],
)

cc_binary(
    name = "benchmark_pub",
    srcs = [
        "benchmark_process_common.h",
        "benchmark_pub.cc",
    ],
    data = ["//cyber:cyber_conf"],
    deps = [
        "//cyber:cyber_core",
        "//cyber/proto:unit_test_cc_proto",
        "//cyber/transport/message:pod_message",
    ],
)

cc_binary(
    name = "benchmark_sub",
    srcs = [
        "benchmark_measurement_window.h",
        "benchmark_process_common.h",
        "benchmark_sequence_tracker.h",
        "benchmark_sub.cc",
    ],
    data = ["//cyber:cyber_conf"],
    deps = [
        "//cyber:cyber_core",
        "//cyber/proto:unit_test_cc_proto",
        "//cyber/transport/message:pod_message",
    ],
)

cc_binary(
    name = "benchmark_roudi",
    srcs = ["benchmark_roudi.cc"],
    deps = [
        "@iceoryx//:iceoryx_posh",
        "@iceoryx//iceoryx_posh:iceoryx_posh_roudi",
    ],
)

alias(
    name = "cyber_rt_benchmark_suite",
    actual = ":benchmark_monitor",
)

cc_test(
    name = "orin_dmabuf_zero_copy_perf_test",
    size = "medium",
    srcs = ["orin_dmabuf_zero_copy_perf_test.cc"],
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
    name = "gpu_zero_copy_perf_test",
    size = "small",
    srcs = ["gpu_zero_copy_perf_test.cc"],
    tags = [
        "exclusive",
        "local",
    ],
    target_compatible_with = requires_cuda(),
    deps = [
        "//cyber:cyber_core",
        "//cyber/gpu:gpu_reader",
        "//cyber/gpu:gpu_writer",
        "//cyber/transport/nvsci:gpu_channel_session",
        "//cyber/transport/nvsci:gpu_loaned_message",
        "@com_google_googletest//:gtest_main",
        "@cuda//:cuda_runtime",
    ],
)

cc_test(
    name = "cuda_ipc_process_test",
    size = "medium",
    srcs = ["cuda_ipc_process_test.cc"],
    tags = ["local"],
    target_compatible_with = requires_cuda(),
    deps = [
        "//cyber/transport/nvsci:nvsci_buf_pool",
        "@com_google_googletest//:gtest_main",
        "@cuda//:cuda_runtime",
    ],
)

py_test(
    name = "iceoryx_roudi_lifecycle_test",
    size = "large",
    timeout = "long",
    srcs = ["iceoryx_roudi_lifecycle_test.py"],
    data = [
        ":benchmark_pub",
        ":benchmark_roudi",
        ":benchmark_sub",
        ":cyber_rt_benchmark_suite",
        "//cyber:cyber_conf",
    ],
    tags = [
        "exclusive",
        "local",
    ],
)

py_test(
    name = "transport_zero_copy_regression_test",
    size = "medium",
    timeout = "moderate",
    srcs = ["transport_zero_copy_regression_test.py"],
    data = [
        ":benchmark_pub",
        ":benchmark_roudi",
        ":benchmark_sub",
        ":cyber_rt_benchmark_suite",
        "//cyber:cyber_conf",
    ],
    tags = [
        "exclusive",
        "local",
    ],
)

cc_test(
    name = "scheduler_wakeup_jitter_test",
    size = "small",
    srcs = ["scheduler_wakeup_jitter_test.cc"],
    data = ["//cyber:cyber_conf"],
    deps = [
        "//cyber:cyber_core",
        "@com_google_googletest//:gtest",
    ],
)
