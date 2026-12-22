#!/usr/bin/env python3
"""Print the JSystem sources configure.py builds: `libs <path>` (MkddJSystemLib) or `src <path>` (JSystemLib)."""
import os, re
s = open(os.path.join(os.path.dirname(__file__), "..", "configure.py")).read()
root = None
for m in re.finditer(r'\b(\w+Lib|Rel)\(|Object\(\w+, *"(JSystem/[^"]+)"', s):
    if m[1]:
        root = {"MkddJSystemLib": "libs", "JSystemLib": "src"}.get(m[1])
    elif root and os.path.exists(("libs/jsystem/" if root == "libs" else "src/") + m[2]):
        print(root, m[2])
