"""Analysis regressions for module ownership and composition."""

load("@bazel_skylib//lib:unittest.bzl", "analysistest", "asserts")
load(":runtime.bzl", "RuntimeModuleInfo", "runtime_category_path", "runtime_module", "runtime_product")

def _module_impl(ctx):
    env = analysistest.begin(ctx)
    info = analysistest.target_under_test(env)[RuntimeModuleInfo]
    asserts.equals(env, "example", info.name)
    destinations = [destination for _, destination in info.entries]
    asserts.true(env, "conf/example/example.conf" in destinations)
    asserts.true(env, "dag/example/example.conf" in destinations)
    asserts.true(env, "launch/example/example.conf" in destinations)
    asserts.true(env, "assets/models/example/model.txt" in destinations)
    asserts.true(env, "assets/example/example.conf" in destinations)
    asserts.false(env, "models/example/model.txt" in destinations)
    asserts.true(env, "conf/example/generated/" in destinations)
    asserts.true(env, "conf/example/nested/config.conf" in destinations)
    asserts.true(env, "dag/example/nested/component.dag" in destinations)
    asserts.true(env, "launch/example/nested/robot.launch" in destinations)
    asserts.true(env, "assets/example/nested/model.bin" in destinations)
    asserts.true(env, "lib/libfixture_component.so" in destinations)
    asserts.true(env, "bin/example/fixture_diagnose" in destinations)
    asserts.true(env, len(info.libraries.to_list()) > 0)
    for path, category, expected in [
        ("../vendor/pkg/conf/vehicle/calibration.pb", "conf", "vehicle/calibration.pb"),
        ("../conf/pkg/no-category.pb", "conf", "no-category.pb"),
        ("pkg/dag/outer/dag/nested/node.dag", "dag", "outer/dag/nested/node.dag"),
        ("pkg/config/no-category.pb", "conf", "no-category.pb"),
    ]:
        asserts.equals(env, expected, runtime_category_path(path, category))
    return analysistest.end(env)

def _failure_impl(ctx):
    env = analysistest.begin(ctx)
    asserts.expect_failure(env, ctx.attr.expected)
    return analysistest.end(env)

def _override_impl(ctx):
    env = analysistest.begin(ctx)
    manifest = analysistest.target_under_test(env)[OutputGroupInfo].manifest.to_list()[0]
    asserts.true(env, manifest.basename.endswith(".manifest.json"))
    return analysistest.end(env)

_module_test = analysistest.make(_module_impl)
_override_test = analysistest.make(_override_impl)
_failure_test = analysistest.make(_failure_impl, expect_failure = True, attrs = {"expected": attr.string()})

def _directory_impl(ctx):
    directory = ctx.actions.declare_directory(ctx.label.name)
    ctx.actions.run_shell(
        outputs = [directory],
        arguments = [directory.path],
        command = 'mkdir -p "$1"; printf "declared tree\\n" > "$1/generated.conf"',
    )
    return [DefaultInfo(files = depset([directory]))]

_directory_fixture = rule(implementation = _directory_impl)

def _nested_fixture_impl(ctx):
    output = ctx.actions.declare_file(ctx.attr.path)
    ctx.actions.write(output, "nested fixture\n")
    return [DefaultInfo(files = depset([output]))]

_nested_fixture = rule(
    implementation = _nested_fixture_impl,
    attrs = {"path": attr.string(mandatory = True)},
)

def runtime_analysis_tests(name):
    """Declare ownership/composition tests.

    Args:
        name: Name of the suite grouping the analysis tests.
    """
    _directory_fixture(name = "directory_fixture", testonly = True)
    for category, filename in [
        ("conf", "config.conf"),
        ("dag", "component.dag"),
        ("launch", "robot.launch"),
        ("assets", "model.bin"),
    ]:
        _nested_fixture(
            name = "nested_" + category,
            path = "fixtures/" + category + "/nested/" + filename,
            testonly = True,
        )
    runtime_module(
        name = "example",
        testonly = True,
        components = [":fixture_dependency", ":libfixture_component.so"],
        executables = [":fixture_diagnose"],
        confs = [":nested_conf"],
        dags = ["tests/example.conf", ":nested_dag"],
        launches = ["tests/example.conf", ":nested_launch"],
        assets = ["tests/example.conf", ":nested_assets"],
        files = {
            "tests/example.conf": "conf/example/example.conf",
            "tests/models/model.txt": "assets/models/example/model.txt",
            ":directory_fixture": "conf/example/generated/",
        },
    )
    runtime_module(
        name = "another_example",
        testonly = True,
        executables = [":fixture_diagnose"],
    )
    _module_test(name = "module_analysis_test", target_under_test = ":example")
    for case, destination, expected in [
        ("reserved", "conf/cyber.pb.conf", "shared Cyber configuration is owned by runtime_product"),
        ("traversal", "conf/traversal/../bad", "unsafe runtime destination"),
        ("foreign", "conf/other/bad", "cannot own"),
        ("foreign_asset", "assets/models/other/model.txt", "cannot own"),
        ("foreign_binary", "bin/other", "cannot own"),
        ("foreign_library", "lib/other.so", "cannot own"),
    ]:
        runtime_module(
            name = case,
            testonly = True,
            tags = ["manual"],
            files = {"tests/example.conf": destination},
        )
        _failure_test(
            name = case + "_analysis_test",
            target_under_test = ":" + case,
            expected = expected,
        )
    native.filegroup(
        name = "empty_component",
        srcs = [],
        testonly = True,
    )
    runtime_module(
        name = "empty_component_module",
        testonly = True,
        tags = ["manual"],
        components = [":empty_component"],
    )
    _failure_test(
        name = "empty_component_analysis_test",
        target_under_test = ":empty_component_module",
        expected = "runtime component target produced no files",
    )
    runtime_module(
        name = "models_foreign_asset",
        module_name = "models",
        testonly = True,
        tags = ["manual"],
        files = {"tests/models/model.txt": "assets/models/other/model.txt"},
    )
    _failure_test(
        name = "models_foreign_asset_analysis_test",
        target_under_test = ":models_foreign_asset",
        expected = "cannot own",
    )
    runtime_product(
        name = "duplicate_layout",
        testonly = True,
        tags = ["manual"],
        modules = [":example", "//runtime/tests/duplicate:example"],
        tools = {},
        python_runtime = [],
        cyber_conf = "tests/example.conf",
    )
    _failure_test(
        name = "duplicate_analysis_test",
        target_under_test = ":duplicate_layout",
        expected = "duplicate runtime module name",
    )
    runtime_product(
        name = "product_override_layout",
        testonly = True,
        modules = [":example"],
        files = {
            "tests/models/model.txt": "conf/example/example.conf",
            "tests/example.conf": "conf/runtime.json",
            ":nested_conf": "conf/core/runtime.env",
        },
        tools = {},
        python_runtime = [],
        cyber_conf = "tests/example.conf",
    )
    _override_test(
        name = "product_override_analysis_test",
        target_under_test = ":product_override_layout",
    )
    native.test_suite(
        name = name,
        tests = [
            ":module_analysis_test",
            ":reserved_analysis_test",
            ":traversal_analysis_test",
            ":foreign_analysis_test",
            ":foreign_asset_analysis_test",
            ":foreign_binary_analysis_test",
            ":foreign_library_analysis_test",
            ":models_foreign_asset_analysis_test",
            ":empty_component_analysis_test",
            ":duplicate_analysis_test",
            ":product_override_analysis_test",
        ],
    )
