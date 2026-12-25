# Doxygen and Sphinx reference docs

This directory contains the Sphinx/Doxygen source for the generated API and
implementation reference.

It is not the primary entry point for new users. For installation and day-to-day
usage, prefer the operational documentation under:

- [docs/README.md](../README.md)
- [docs/getting-started/installation.md](../getting-started/installation.md)
- [docs/getting-started/quickstart.md](../getting-started/quickstart.md)
- [C++ application guide](../development/cpp-application.md)
- [Python applications guide](../guides/python/index.md)

## Build locally

From this directory in the documentation build environment:

```bash
python3 -m pip install -r requirements.txt
make html
```

The target runs Doxygen and Sphinx together. The generated site is written to
`build/html`. The Documentation workflow builds this target on documentation
changes and uploads `wheelos-core-api-reference`.
