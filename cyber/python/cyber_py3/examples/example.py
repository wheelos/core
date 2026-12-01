#!/usr/bin/env python3
"""Run a packaged Python example using its shared runfiles."""

import argparse
import runpy
import sys


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "example",
        choices=(
            "client",
            "listener",
            "parameter",
            "service",
            "talker",
            "time",
            "timer",
        ),
    )
    args = parser.parse_args()
    sys.argv = [args.example]
    runpy.run_module(
        "cyber.python.cyber_py3.examples." + args.example, run_name="__main__"
    )


if __name__ == "__main__":
    main()
