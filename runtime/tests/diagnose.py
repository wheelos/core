#!/usr/bin/env python3
"""Hermetic Python runtime/runfiles relocation fixture."""

import json
import os
import sys

print(json.dumps([os.environ["WHEELOS_RUNTIME_ROOT"], sys.argv[1:]]))
