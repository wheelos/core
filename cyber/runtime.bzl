"""Bazel declarations for a runtime using the native Cyber tools."""

load("//runtime:runtime.bzl", "runtime_layout", _runtime_module = "runtime_module")

cyber_module = _runtime_module

def cyber_runtime(name, modules, **kwargs):
    runtime_layout(name = name, modules = modules, **kwargs)
