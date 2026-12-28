#!/usr/bin/env python3
# Copyright (C) 2026 Rui Nelson
# SPDX-License-Identifier: GPL-2.0-or-later
"""Check real CLI padding output and how the shell scripts name variables."""
import re
import subprocess
import sys
from pathlib import Path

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

# macOS's bash 3.2, in a UTF-8 locale, takes the bytes of a character like the
# ellipsis for part of a variable name written right before it.
root = Path(__file__).resolve().parents[1]
for script in [*root.glob('distrib/scripts-*/*'), *root.glob('Scripts/*.sh')]:
    found = re.search(rb'\$[A-Za-z_][A-Za-z0-9_]*[\x80-\xff]', script.read_bytes())
    assert not found, f'{script.name}: write ${{name}} before non-ASCII text'
print('ok shell variable names')
