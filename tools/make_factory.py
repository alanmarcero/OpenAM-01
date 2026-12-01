#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Alan Marcero (AM-01)
# The factory bank: every SH-01A backup file in patches/ (SH01A_PATCH<bank>_<number>.PRM), named as the SH-01A
# shows it (bank-number, "1-1" to "8-8"), into dsp/FactoryPatches.inc. The files go in as text and are read with the
# same parser as an import, so the factory bank and an imported file can never disagree.
#     python3 tools/make_factory.py
import pathlib, re

root = pathlib.Path(__file__).resolve().parent.parent
files = []
for f in (root / "patches").glob("*.PRM"):
    m = re.fullmatch(r"SH01A_PATCH(\d+)_(\d+)\.PRM", f.name)
    if m:
        files.append((int(m.group(1)), int(m.group(2)), f))
files.sort()

def c_string(text):
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"').replace("\t", "\\t").replace("\n", "\\n") + '"'

lines = ["/* made by tools/make_factory.py from patches/: do not edit */"]
for bank, number, f in files:
    lines.append("{%s, %s}," % (c_string(f"{bank}-{number}"), c_string(f.read_text())))
(root / "dsp" / "FactoryPatches.inc").write_text("\n".join(lines) + "\n")
print(f"{len(files)} patches")
