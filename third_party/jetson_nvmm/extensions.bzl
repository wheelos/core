"""Bzlmod extension exposing Jetson Multimedia API NVMM headers and libraries."""

def _jetson_nvmm_repository_impl(repository_ctx):
    include_dir = "/usr/src/jetson_multimedia_api/include"
    lib_dir = "/usr/lib/aarch64-linux-gnu/nvidia"
    has_nvmm = (
        repository_ctx.path(include_dir + "/nvbufsurface.h").exists and
        repository_ctx.path(lib_dir + "/libnvbufsurface.so").exists
    )
    if not has_nvmm:
        repository_ctx.file(
            "BUILD.bazel",
            """load("@rules_cc//cc:defs.bzl", "cc_library")

package(default_visibility = ["//visibility:public"])

cc_library(
    name = "nvbufsurface",
    target_compatible_with = ["@platforms//:incompatible"],
)
""",
        )
        return

    repository_ctx.symlink(include_dir, "include")
    repository_ctx.symlink(lib_dir + "/libnvbufsurface.so", "lib/libnvbufsurface.so")
    repository_ctx.symlink(
        lib_dir + "/libnvbufsurftransform.so",
        "lib/libnvbufsurftransform.so",
    )
    repository_ctx.file(
        "BUILD.bazel",
        """load("@rules_cc//cc:defs.bzl", "cc_library")

package(default_visibility = ["//visibility:public"])

cc_library(
    name = "nvbufsurface",
    hdrs = [
        "include/nvbufsurface.h",
        "include/nvbufsurftransform.h",
    ],
    includes = ["include"],
    linkopts = [
        "-L/usr/lib/aarch64-linux-gnu/nvidia",
        "-Wl,-rpath,/usr/lib/aarch64-linux-gnu/nvidia",
        "-lnvbufsurface",
        "-lnvbufsurftransform",
    ],
    linkstatic = False,
)
""",
    )

jetson_nvmm_repository = repository_rule(
    implementation = _jetson_nvmm_repository_impl,
    local = True,
    configure = True,
)

def _jetson_nvmm_extension_impl(_ctx):
    jetson_nvmm_repository(name = "jetson_nvmm")

jetson_nvmm = module_extension(
    implementation = _jetson_nvmm_extension_impl,
)
