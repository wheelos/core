variable "CORE_IMAGE_REPO" {
  default = "registry.cn-hangzhou.aliyuncs.com/wheelos/core"
}

variable "CORE_RELEASE_VERSION" {
  default = ""
}

variable "BAZEL_VERSION" {
  default = "8.8.1"
}

group "default" {
  targets = ["dev-amd64-cpu-u22", "dev-amd64-cuda-u22"]
}

target "_image-common" {
  context = "."
  dockerfile = "docker/Dockerfile"
  platforms = ["linux/amd64"]
  args = {
    BAZEL_VERSION = BAZEL_VERSION
  }
  output = ["type=docker"]
}

target "dev-amd64-cpu-u22" {
  inherits = ["_image-common"]
  target = "dev"
  args = {
    BASE_IMAGE = "ubuntu:22.04"
  }
  tags = CORE_RELEASE_VERSION == "" ? ["${CORE_IMAGE_REPO}:dev-x86_64-22.04-cpu"] : ["${CORE_IMAGE_REPO}:${CORE_RELEASE_VERSION}-amd64-u22-cpu"]
}

target "dev-amd64-cuda-u22" {
  inherits = ["_image-common"]
  target = "dev"
  args = {
    BASE_IMAGE = "nvidia/cuda:12.8.1-cudnn-devel-ubuntu22.04"
  }
  tags = CORE_RELEASE_VERSION == "" ? ["${CORE_IMAGE_REPO}:dev-x86_64-22.04-gpu"] : ["${CORE_IMAGE_REPO}:${CORE_RELEASE_VERSION}-amd64-u22-cuda12.8"]
}

target "test-amd64-cpu-u22" {
  inherits = ["_image-common"]
  target = "build"
  args = {
    BASE_IMAGE = "ubuntu:22.04"
  }
  tags = CORE_RELEASE_VERSION == "" ? ["${CORE_IMAGE_REPO}:test-x86_64-22.04-cpu"] : ["${CORE_IMAGE_REPO}:${CORE_RELEASE_VERSION}-test-amd64-u22-cpu"]
}

target "test-amd64-cuda-u22" {
  inherits = ["_image-common"]
  target = "build"
  args = {
    BASE_IMAGE = "nvidia/cuda:12.8.1-cudnn-devel-ubuntu22.04"
  }
  tags = CORE_RELEASE_VERSION == "" ? ["${CORE_IMAGE_REPO}:test-x86_64-22.04-gpu"] : ["${CORE_IMAGE_REPO}:${CORE_RELEASE_VERSION}-test-amd64-u22-cuda12.8"]
}

target "dev-arm64-cpu-u22" {
  inherits = ["_image-common"]
  platforms = ["linux/arm64"]
  target = "dev"
  args = {
    BASE_IMAGE = "ubuntu:22.04"
  }
  tags = CORE_RELEASE_VERSION == "" ? ["${CORE_IMAGE_REPO}:dev-aarch64-22.04-cpu"] : ["${CORE_IMAGE_REPO}:${CORE_RELEASE_VERSION}-arm64-u22-cpu"]
}

target "test-arm64-cpu-u22" {
  inherits = ["_image-common"]
  platforms = ["linux/arm64"]
  target = "build"
  args = {
    BASE_IMAGE = "ubuntu:22.04"
  }
  tags = CORE_RELEASE_VERSION == "" ? ["${CORE_IMAGE_REPO}:test-aarch64-22.04-cpu"] : ["${CORE_IMAGE_REPO}:${CORE_RELEASE_VERSION}-test-arm64-u22-cpu"]
}

target "test-runtime-amd64-cpu-u22" {
  inherits = ["_image-common"]
  target = "runtime"
  args = {
    BASE_IMAGE = "ubuntu:22.04"
  }
  tags = CORE_RELEASE_VERSION == "" ? ["${CORE_IMAGE_REPO}:test-runtime-x86_64-22.04-cpu"] : ["${CORE_IMAGE_REPO}:${CORE_RELEASE_VERSION}-test-runtime-amd64-u22-cpu"]
}

target "test-runtime-arm64-cpu-u22" {
  inherits = ["_image-common"]
  platforms = ["linux/arm64"]
  target = "runtime"
  args = {
    BASE_IMAGE = "ubuntu:22.04"
  }
  tags = CORE_RELEASE_VERSION == "" ? ["${CORE_IMAGE_REPO}:test-runtime-aarch64-22.04-cpu"] : ["${CORE_IMAGE_REPO}:${CORE_RELEASE_VERSION}-test-runtime-arm64-u22-cpu"]
}
