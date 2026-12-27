#!/usr/bin/env python3
"""Regenerate src/data/ClassRulesDefault.inc (the built-in fallback) from data/.../classes.json."""
import os
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
src = os.path.join(ROOT, "data", "SKSE", "Plugins", "SkyrimWarband", "classes.json")
dst = os.path.join(ROOT, "src", "data", "ClassRulesDefault.inc")
text = open(src, encoding="utf-8").read()
assert ')JSON"' not in text
with open(dst, "w", encoding="utf-8", newline="\n") as f:
    f.write("// Generated from data/SKSE/Plugins/SkyrimWarband/classes.json. Do not edit by hand: change the JSON,\n"
            "// regenerate with tools/gen_class_rules_default.py. tests/ClassTests.cpp fails when the two drift apart.\n"
            'R"JSON(' + text + ')JSON"\n')
print("wrote", dst)
