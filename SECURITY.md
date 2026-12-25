# Security policy

Report suspected vulnerabilities privately. Do not publish exploit details,
credentials, customer data, or a public proof of concept before the project has
coordinated disclosure.

## Report a vulnerability

Use [GitHub private vulnerability reporting][private-report] for this
repository.

[private-report]: https://github.com/wheelos/core/security/advisories/new

If private reporting is unavailable in the GitHub interface, open a minimal
issue that only asks for a private security contact. Do not include the
vulnerability details in that issue.

Include:

- affected commit, release, or package;
- affected component and runtime configuration;
- impact and realistic attack or failure scenario;
- minimal reproduction steps;
- relevant logs or crash evidence with secrets removed;
- whether a known mitigation exists.

## Scope

In scope:

- Cyber runtime and public APIs;
- transport, discovery, scheduling, component loading, and record handling;
- native tools under `cyber/tools`;
- `pycyber` Python bindings and distribution artifacts;
- build, packaging, and release scripts that affect published artifacts.

Application-specific logic, vehicle interfaces, and third-party dependencies
may be owned by other projects. Report the issue upstream when appropriate and
notify the WheelOS maintainers if a Core component is affected.

## Handling

Maintainers will keep the report private while reproducing the issue, identify
affected versions and required fixes, coordinate a release, and publish a
GitHub security advisory. Credit is included unless the reporter requests
otherwise.

Do not test against systems or data you do not own or have explicit permission
to assess.
