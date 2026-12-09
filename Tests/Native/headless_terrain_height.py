"""The headless terrain logic's height arithmetic is a copy of the renderer's
BaseHeightMapRenderObjClass::getHeightMapHeight (sharing the code would move
float arithmetic the VC6 build compiles, whose x87 code cannot be checked
here). This keeps the copy in step: both functions' tokens from "float
height;" to the end must be the same, up to the copy's three spellings (the
up normal helper, the clip height over the logic height map, and its unused
d10 marked). The renderer's file is the native shadow's copy of
BaseHeightMap.cpp (build/native_shadow/...), which native builds compile.

    python3 headless_terrain_height.py BaseHeightMap.cpp HeadlessTerrain.cpp
"""
import re
import sys


def body(path, signature):
    text = open(path, encoding="latin-1").read()
    start = text.index(signature)
    brace = text.index("{", start)
    depth, i = 0, brace
    while True:
        if text[i] == "{":
            depth += 1
        elif text[i] == "}":
            depth -= 1
            if depth == 0:
                break
        i += 1
    code = text[brace + 1:i]
    code = re.sub(r"//[^\n]*", "", code)
    code = re.sub(r"/\*.*?\*/", "", code, flags=re.S)
    tokens = re.findall(r"[A-Za-z_]\w*|\d+\.\d*f?|\d+|->|[-+*/=<>!&|]=|&&|\|\||\S", code)
    text = " ".join(tokens)
    return text[text.index("float height ;"):]


renderer = body(sys.argv[1], "Real BaseHeightMapRenderObjClass::getHeightMapHeight(")
copy = body(sys.argv[2], "Real heightMapHeight(")
up = "if ( normal ) { normal -> x = 0.0f ; normal -> y = 0.0f ; normal -> z = 1.0f ; }"
renderer = renderer.replace(up, "upNormal ( normal ) ;")
renderer = renderer.replace("getClipHeight ( ix , iy )", "clipHeight ( logicHeightMap , ix , iy )")
copy = copy.replace("( void ) d10 ;", "")
copy = " ".join(copy.split())
renderer = " ".join(renderer.split())
if renderer == copy:
    print("PASS: the height arithmetic matches BaseHeightMapRenderObjClass::getHeightMapHeight")
    sys.exit(0)
a, b = renderer.split(), copy.split()
n = next((k for k in range(min(len(a), len(b))) if a[k] != b[k]), min(len(a), len(b)))
print("FAIL: the copies differ at token", n)
print("renderer:", " ".join(a[max(0, n - 12):n + 12]))
print("headless:", " ".join(b[max(0, n - 12):n + 12]))
sys.exit(1)
