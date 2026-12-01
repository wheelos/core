#!/usr/bin/env python3
"""Compatibility shim for legacy cyber.python.cyber_py3._internal imports."""

import sys

from pycyber import _internal as _impl

sys.modules[__name__] = _impl
