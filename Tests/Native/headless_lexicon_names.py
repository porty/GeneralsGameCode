"""The headless function lexicon registers W3DFunctionLexicon's table names in
its order (name key IDs depend on it): compare the two files' string tables.

    python3 headless_lexicon_names.py W3DFunctionLexicon.cpp headless_function_lexicon.cpp
"""
import re
import sys


def tables(path):
    text = open(path, encoding="latin-1").read()
    text = re.sub(r"//[^\n]*", "", text)
    found = {}
    for name, body in re.findall(r"TableEntry\s+(\w+)\s*\[\s*\]\s*=\s*\{(.*?)\};", text, re.S):
        found[name] = re.findall(r'\{\s*NAMEKEY_INVALID\s*,\s*"([^"]+)"', body)
    return found


w3d, headless = tables(sys.argv[1]), tables(sys.argv[2])
ok = set(w3d) == {"gameWinDrawTable", "layoutInitTable"} and w3d == headless
for name in sorted(set(w3d) | set(headless)):
    print(f"{name}: W3D {len(w3d.get(name, []))} names, headless {len(headless.get(name, []))} names")
print("PASS" if ok else "FAIL: the tables differ")
sys.exit(0 if ok else 1)
