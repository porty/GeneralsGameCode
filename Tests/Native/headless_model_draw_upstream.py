"""An alarm for upstream changes to W3DModelDraw.cpp, which HeadlessModelDraw.cpp
ports (its logic part). It reads the port only for the INI field tables; it
does not check the port's behaviour (native_headless_map does, on synthetic
models: bones, turrets, transitions, pausing, animation modes, durations):

1. The INI field tables (W3DModelDrawModuleData's fields and the condition
   state block's fields) must name the same fields in the same order with the
   same parse functions (renamed W3DModelDrawModuleData/ModelConditionInfo
   offsets aside), so both parse the INI alike and create the same name keys.
2. The W3DModelDraw.cpp functions the port follows are fingerprinted (their
   tokens without comments and logging): a change to any of them in
   W3DModelDraw.cpp fails here until HeadlessModelDraw.cpp is brought in step
   and the fingerprint renewed (run with --update to print the new ones).
   Changing the port's copy does not fail here.

    python3 headless_model_draw_upstream.py W3DModelDraw.cpp HeadlessModelDraw.cpp [--update]
"""
import hashlib
import re
import sys

# The W3DModelDraw.cpp functions the port follows (signature prefixes).
PORTED = [
    "static void parseAnimation(",
    "static void parseShowHideSubObject(",
    "static void parseWeaponBoneName(",
    "static void parseParticleSysBone(",
    "static void parseRealRange(",
    "static void parseLowercaseNameKey(",
    "static void parseBoneNameKey(",
    "static Bool doesStateExist(",
    "void W3DModelDrawModuleData::parseConditionState(",
    "void W3DModelDrawModuleData::validateStuffForTimeAndWeather(",
    "const Vector3* W3DModelDrawModuleData::getAttachToDrawableBoneOffset(",
    "static Bool findSingleBone(",
    "static Bool findSingleSubObj(",
    "static Bool doSingleBoneName(",
    "void ModelConditionInfo::validateStuff(",
    "void ModelConditionInfo::validateCachedBones(",
    "void ModelConditionInfo::validateWeaponBarrelInfo(",
    "void ModelConditionInfo::validateTurretInfo(",
    "const Matrix3D* ModelConditionInfo::findPristineBone(",
    "Bool ModelConditionInfo::findPristineBonePos(",
    "void ModelConditionInfo::addPublicBone(",
    "void ModelConditionInfo::clear(",
    "W3DModelDraw::W3DModelDraw(",
    "void W3DModelDraw::setModelState(",
    "void W3DModelDraw::adjustAnimation(",
    "Real W3DModelDraw::getCurrentAnimFraction(",
    "void W3DModelDraw::adjustTransformMtx(",
    "void W3DModelDraw::replaceModelConditionState(",
    "Bool W3DModelDraw::getProjectileLaunchOffset(",
    "Int W3DModelDraw::getPristineBonePositionsForConditionState(",
    "Int W3DModelDraw::getCurrentBonePositions(",
    "Bool W3DModelDraw::getCurrentWorldspaceClientBonePositions(",
    "Int W3DModelDraw::getBarrelCount(",
    "void W3DModelDraw::setAnimationCompletionTime(",
    "void W3DModelDraw::setAnimationLoopDuration(",
    "Bool W3DModelDraw::setCurAnimDurationInMsec(",
    "void W3DModelDraw::doDrawModule(",
    "void W3DModelDraw::adjustAnimSpeedToMovementSpeed(",
    "Real W3DModelDraw::getCurAnimDistanceCovered(",
    "void W3DModelDraw::setAnimationFrame(",
    "void W3DModelDraw::setPauseAnimation(",
    "HAnimClass* W3DAnimationInfo::getAnimHandle(",
    "static Bool turretNamesDiffer(",
    "static Bool isAnimationComplete(",
]

# Fingerprints of the PORTED functions as HeadlessModelDraw.cpp follows them.
EXPECTED = {
    "void W3DModelDraw::adjustAnimSpeedToMovementSpeed(": "285f65475860183e",
    "Real W3DModelDraw::getCurAnimDistanceCovered(": "e6cd5277d4cba714",
    "void W3DModelDraw::setAnimationLoopDuration(": "f3e52cc18d49525e",
    "Bool W3DModelDraw::setCurAnimDurationInMsec(": "f96bb76a832eaa54",
    "void W3DModelDraw::doDrawModule(": "d0f912af92310f48",
    "static void parseAnimation(": "21f669ed599b23dc",
    "static void parseShowHideSubObject(": "9fcd9d14a985dab8",
    "static void parseWeaponBoneName(": "486288294b2288fc",
    "static void parseParticleSysBone(": "57853f39030277bf",
    "static void parseRealRange(": "b880b970ab753384",
    "static void parseLowercaseNameKey(": "dba794ac75191919",
    "static void parseBoneNameKey(": "85eee6a598f66c01",
    "static Bool doesStateExist(": "e0144a1b3f6fcaec",
    "void W3DModelDrawModuleData::parseConditionState(": "23f93532f9c11fc9",
    "void W3DModelDrawModuleData::validateStuffForTimeAndWeather(": "0d3357f80d6c3680",
    "const Vector3* W3DModelDrawModuleData::getAttachToDrawableBoneOffset(": "b1cf4708512ff194",
    "static Bool findSingleBone(": "8d88c6406063fa84",
    "static Bool findSingleSubObj(": "4e22cfc42d3a0ca3",
    "static Bool doSingleBoneName(": "a1040de2c0d86c33",
    "void ModelConditionInfo::validateStuff(": "539dca0f0378d017",
    "void ModelConditionInfo::validateCachedBones(": "d1aa0861cd4eb38e",
    "void ModelConditionInfo::validateWeaponBarrelInfo(": "ffc30c8f856af0b9",
    "void ModelConditionInfo::validateTurretInfo(": "53a31075b628618c",
    "const Matrix3D* ModelConditionInfo::findPristineBone(": "05dcc24bd42786a5",
    "Bool ModelConditionInfo::findPristineBonePos(": "18f9167d27c68812",
    "void ModelConditionInfo::addPublicBone(": "73b15a5d6962c621",
    "void ModelConditionInfo::clear(": "32ad10138cb6f4d1",
    "W3DModelDraw::W3DModelDraw(": "6a0e38bab7e3c221",
    "void W3DModelDraw::setModelState(": "4f1794302809c01a",
    "void W3DModelDraw::adjustAnimation(": "e5c7a66cad00bf05",
    "Real W3DModelDraw::getCurrentAnimFraction(": "3c9e4884c99091a1",
    "void W3DModelDraw::adjustTransformMtx(": "2868234ba89742e6",
    "void W3DModelDraw::replaceModelConditionState(": "8210e565d3e16801",
    "Bool W3DModelDraw::getProjectileLaunchOffset(": "0927b0abe050bde1",
    "Int W3DModelDraw::getPristineBonePositionsForConditionState(": "0dddc237144f9617",
    "Int W3DModelDraw::getCurrentBonePositions(": "c8d4d8f4d0a1ba42",
    "Bool W3DModelDraw::getCurrentWorldspaceClientBonePositions(": "b2b94ca6ec1204b8",
    "Int W3DModelDraw::getBarrelCount(": "53679f85907adab6",
    "void W3DModelDraw::setAnimationCompletionTime(": "d55817f502cce858",
    "void W3DModelDraw::setAnimationFrame(": "6aea23facb95240a",
    "void W3DModelDraw::setPauseAnimation(": "bf6ff34026f944cb",
    "HAnimClass* W3DAnimationInfo::getAnimHandle(": "f2e61b22e638e402",
    "static Bool turretNamesDiffer(": "41a80a2f850047f3",
    "static Bool isAnimationComplete(": "c02759d7bde9966d",
}

LOGGING = re.compile(r"\b(CRCDEBUG_LOG|BONEPOS_LOG|BONEPOS_DUMPMATRIX3D|BONEPOS_DUMPREAL|DUMPMATRIX3D|DUMPREAL|DEBUG_LOG)\s*\(\(.*?\)\)\s*;|\b(BONEPOS_DUMPMATRIX3D|DUMPMATRIX3D|BONEPOS_DUMPREAL|DUMPREAL)\s*\([^;]*\)\s*;", re.S)


def strip(text):
    text = re.sub(r"//[^\n]*", "", text)
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return text


def body(text, signature):
    start = text.find(signature)
    if start < 0:
        return None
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
    return text[start:i + 1]


def fingerprint(code):
    code = LOGGING.sub("", code)
    tokens = re.findall(r"[A-Za-z_]\w*|\d+\.\d*f?|\d+|->|::|[-+*/=<>!&|]=|&&|\|\||<<|>>|\S", code)
    return hashlib.sha256(" ".join(tokens).encode()).hexdigest()[:16]


def fields(text, table_marker):
    start = text.index(table_marker)
    end = text.index("{ nullptr, nullptr, nullptr, 0 }", start)
    rows = re.findall(r'\{\s*"(\w+)"\s*,\s*([\w:]+)\s*,\s*([^,]+?)\s*,', text[start:end])
    out = []
    for name, parse, user in rows:
        parse = parse.replace("W3DModelDrawModuleData::", "ModelDrawModuleData::")
        user = re.sub(r"\bTheAnimModeNames\b", "kAnimModeNames", user)
        user = re.sub(r"\bACBitsNames\b", "kACBitsNames", user)
        user = user.replace("(void*)", "(void *)").replace(" ", "")
        out.append((name, parse, user))
    return out


w3d = strip(open(sys.argv[1], encoding="latin-1").read())
port = strip(open(sys.argv[2], encoding="latin-1").read())
update = "--update" in sys.argv
ok = True

for label, w3d_marker, port_marker in [
    ("module data fields", "dataFieldParse[] =", "kModelDrawFields[] ="),
    ("condition state fields", "myFieldParse[] =", "myFieldParse[] ="),
]:
    a, b = fields(w3d, w3d_marker), fields(port, port_marker)
    if a == b:
        print(f"ok   {label}: {len(a)} fields, same order and parsers")
    else:
        ok = False
        print(f"FAIL {label} differ:")
        for x, y in zip(a, b):
            if x != y:
                print("   W3DModelDraw:", x, "  headless:", y)
        if len(a) != len(b):
            print(f"   {len(a)} fields in W3DModelDraw.cpp, {len(b)} in the port")

for signature in PORTED:
    code = body(w3d, signature)
    if code is None:
        ok = False
        print(f"FAIL {signature} is no longer in W3DModelDraw.cpp")
        continue
    fp = fingerprint(code)
    if update:
        print(f'    "{signature}": "{fp}",')
    elif EXPECTED.get(signature) != fp:
        ok = False
        print(f"FAIL {signature} changed in W3DModelDraw.cpp (fingerprint {fp}); bring HeadlessModelDraw.cpp in step, then renew it")
if not update:
    print(f"{'PASS' if ok else 'FAIL'}: {len(PORTED)} ported functions checked")
sys.exit(0 if ok or update else 1)
