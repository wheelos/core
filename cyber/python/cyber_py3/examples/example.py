#!/usr/bin/env python3
"""Run a packaged Python example using its shared runfiles."""

import argparse
import runpy
import sys
from pathlib import Path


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
    runpy.run_path(
        str(Path(__file__).with_name(args.example + ".py")), run_name="__main__"
    )


if __name__ == "__main__":
    main()
