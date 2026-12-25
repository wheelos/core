# Contributing to WheelOS Core

Contributions are welcome. Start by choosing the workflow that matches your
change:

- **Usage question:** follow the [support guide](SUPPORT.md) before opening a
  bug report.
- **Documentation:** improve an existing task page or example next to its
  source. Keep commands executable and link to the authoritative source.
- **Runtime or tools:** read the relevant implementation, configuration, and
  tests before changing behavior. Add or update adjacent tests.
- **Build, package, or release work:** use the dedicated validation workflow
  instead of running release steps ad hoc.
- **Security-sensitive issue:** do not publish exploit details in a public
  issue. Follow the [security policy](SECURITY.md) and use GitHub private
  vulnerability reporting.

## Local setup

The supported development path uses the Ubuntu 22.04 CPU container:

```bash
docker pull registry.cn-hangzhou.aliyuncs.com/wheelos/core:dev-x86_64-22.04-cpu
bash docker/enter_container.sh
```

Build the development runtime before running examples:

```bash
bazel build //:core
source bazel-bin/core/bin/setup.bash
```

## Validate your change

Repository lint and release tools, including `clang-format`, `buildifier`,
Python linters, ShellCheck, Git, and Valgrind, are installed in the CPU test
image rather than the development image. Exit the development container and
enter the test container from the host before running these checks:

```bash
docker pull registry.cn-hangzhou.aliyuncs.com/wheelos/core:test-x86_64-22.04-cpu
CORE_MODE=test bash docker/enter_container.sh
```

Use the narrowest relevant check first:

| Change | Command |
| --- | --- |
| C++ or BUILD file | `bash scripts/lint/lint.sh --cpp` |
| Python | `bash scripts/lint/lint.sh --py` |
| Shell | `bash scripts/lint/lint.sh --sh` |
| Message implementation | `bazel test //cyber/message/...` |
| Development runtime | `bazel build //:core` |
| CI baseline | `bash scripts/release/ubuntu2204_baseline.sh` |

The release and packaging workflows have additional prerequisites. Follow
[release qualification](docs/validation/release-qualification.md) before
changing release artifacts.

See [Testing and debugging Core](docs/development/testing.md) for test layers,
fixture requirements, container entry points, and failure-preservation rules.

## Pull requests

Keep a pull request focused on one behavior or documentation outcome. Include:

- the problem or user workflow being changed;
- the public contract affected, if any;
- the commands or tests used to verify it;
- migration or compatibility notes for user-visible changes.

Do not report an unexecuted test as passed. If a check was unavailable, state
what was not run and why.

## Documentation changes

Documentation follows the repository's
[documentation guide](docs/project/contributing.md). Task pages should state
their runtime mode, prerequisites, commands, expected result, and next step.
API signatures belong in the generated reference documentation.

Validate the documentation site after changing navigation or Markdown:

```bash
python3 -m pip install -r requirements-docs.txt
python3 -m mkdocs build --strict --clean
```
