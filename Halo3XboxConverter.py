#!/usr/bin/env python3
"""Halo 3 for the original Xbox: the disc converter (port/xbox/converter/README.md).

    python3 Halo3XboxConverter.py          the window
    python3 Halo3XboxConverter.py --cli    the same without the window (--cli --help lists its options)
"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "port", "xbox", "converter"))

import converter_main  # noqa: E402

if __name__ == "__main__":
    converter_main.main()
