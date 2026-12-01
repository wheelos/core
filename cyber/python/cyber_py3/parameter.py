#!/usr/bin/env python3
"""Compatibility shim for legacy cyber.python.cyber_py3.parameter imports."""

import sys

from pycyber import parameter as _impl

sys.modules[__name__] = _impl
