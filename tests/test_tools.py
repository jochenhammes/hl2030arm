#!/usr/bin/env python3
# Copyright (C) 2026 Rui Nelson
# SPDX-License-Identifier: GPL-2.0-or-later
"""Check real CLI padding output."""
import subprocess
import sys

RAW = sys.argv[1]
for width in (1, 7, 9, 4661):
    stride = (width + 7) // 8
    blank = bytes(stride)
    padding = blank[:-1] + bytes([(1 << (8 - width % 8)) - 1])
    header = f'P4\n{width} 1\n'.encode()
    a = subprocess.check_output([RAW], input=header + blank)
    b = subprocess.check_output([RAW], input=header + padding)
    assert a == b, f'padding changed the printed bitmap for width {width}'
print('ok PBM padding')
