// The headless W3DModelDraw family (headless_model_draw.cpp) and the module
// names the headless module factory registers (headless_draw_modules.cpp).
#pragma once

#include "Lib/BaseType.h"

class INI;
class Module;
class ModuleData;
class Thing;

namespace headless {

// The W3D draw module name with this index (W3DModuleFactory::init's order).
const char *modelDrawModuleName(Int nameIndex);

// A W3DModelDraw (or derived) module and its data; science: W3DScienceModelDraw's
// data (RequiredScience).
Module *createModelDraw(Thing *thing, const ModuleData *moduleData);
ModuleData *createModelDrawData(INI *ini, Int nameIndex, Bool science);

} // namespace headless
