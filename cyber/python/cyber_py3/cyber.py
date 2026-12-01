#!/usr/bin/env python3
"""Compatibility shim for legacy cyber.python.cyber_py3.cyber imports."""

import sys

from pycyber import cyber as _impl

sys.modules[__name__] = _impl
