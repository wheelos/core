ARG BASE_IMAGE=ubuntu:22.04
FROM ${BASE_IMAGE} AS runtime-base

ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
    ca-certificates python3 python3-pip python3-venv unzip \
    libstdc++6 zlib1g libtinfo6 && rm -rf /var/lib/apt/lists/*

ARG TEST_UID=1000
ARG TEST_GID=1000
RUN groupadd --gid "${TEST_GID}" tester && \
    useradd --uid "${TEST_UID}" --gid "${TEST_GID}" --create-home tester
ENV HOME=/home/tester
USER tester
WORKDIR /tmp

FROM runtime-base AS runtime
USER root
RUN apt-get update && apt-get install -y --no-install-recommends \
    libatomic1 libgomp1 libpcap0.8 && rm -rf /var/lib/apt/lists/*
COPY docker/core_entrypoint.sh /usr/local/bin/core-entrypoint
USER tester

FROM runtime-base AS build-base
USER root
RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential cmake ninja-build curl zip zlib1g-dev patchelf \
    && rm -rf /var/lib/apt/lists/*
ARG BAZEL_VERSION=8.8.1
ARG TARGETARCH
RUN case "${TARGETARCH}" in arm64) arch=arm64 ;; *) arch=x86_64 ;; esac && \
    curl -fsSL --retry 3 --connect-timeout 20 --max-time 180 \
    "https://releases.bazel.build/${BAZEL_VERSION}/release/bazel-${BAZEL_VERSION}-linux-${arch}" \
    -o /usr/local/bin/bazel && chmod +x /usr/local/bin/bazel
RUN PYTHONUSERBASE=/opt/python-userbase python3 -m pip install --user --no-cache-dir protobuf==7.36.2
RUN printf '\n# Load the configured runtime when opening an interactive shell.\n_wheelos_setup="${WHEELOS_SETUP:-/workspace/bazel-bin/robot/bin/setup.bash}"\nif [ -f "$_wheelos_setup" ]; then\n  . "$_wheelos_setup"\nfi\nunset _wheelos_setup\n' >> /etc/bash.bashrc
USER tester
WORKDIR /workspace

FROM build-base AS build
USER root
RUN apt-get update && apt-get install -y --no-install-recommends \
    clang-format-14 git shellcheck valgrind && rm -rf /var/lib/apt/lists/*
RUN python3 -m pip install --no-cache-dir \
    black==24.4.2 flake8==7.0.0 isort==5.13.2
ARG TARGETARCH
RUN case "${TARGETARCH}" in \
      amd64) sha=28285fe7e39ed23dc1a3a525dfcdccbc96c0034ff1d4277905d2672a71b38f13 ;; \
      arm64) sha=c22a44eee37b8927167ee6ee67573303f4e31171e7ec3a8ea021a6a660040437 ;; \
      *) echo "Unsupported Buildifier architecture: ${TARGETARCH}" >&2; exit 1 ;; \
    esac && \
    curl -fsSL --retry 3 --connect-timeout 20 --max-time 180 \
      "https://github.com/bazel-contrib/buildtools/releases/download/v7.1.2/buildifier-linux-${TARGETARCH}" \
      -o /usr/local/bin/buildifier && \
    echo "${sha}  /usr/local/bin/buildifier" | sha256sum -c - && \
    chmod +x /usr/local/bin/buildifier
ENV CLANG_FORMAT_CMD=clang-format-14
COPY docker/core_entrypoint.sh /usr/local/bin/core-entrypoint
USER tester

FROM build-base AS dev
USER root
COPY docker/core_entrypoint.sh /usr/local/bin/core-entrypoint
ENTRYPOINT ["/bin/bash", "/usr/local/bin/core-entrypoint"]
CMD ["sleep", "infinity"]
