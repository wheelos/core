# Release validation

Use the isolated Ubuntu 22.04 build and runtime stages documented in
[release and verification](release-and-verification.md). They run as the
invoking UID/GID and preserve separate build, package and installed-runtime
evidence. The native package is `//:core_deb`, installed at
`/opt/wheelos/core`; the Python wheel is a separate deliverable.

The IPC runtime matrix requires private IPC, 1 GiB shared memory and unlimited
memlock. io_uring validation additionally needs an appropriate seccomp policy.
Do not treat a skipped baseline, auditwheel, GPU or io_uring check as a pass.
Use real customer recordings only when explicitly supplied; the synthetic
record fixture validates the plumbing, not sensor accuracy or performance.
