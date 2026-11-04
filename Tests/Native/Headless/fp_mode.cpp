// setFPMode, which INI::load calls before parsing so Real values are read in the
// simulation floating-point state. Production defines it in GameLogic.cpp, whose
// unit needs the whole simulation; this is its non-Windows branch verbatim.
// Delete this file when GameLogic.cpp joins the native build.
#include "Utility/compat.h"
#include "Common/SimulationFloatingPoint.h"
#include "GameLogic/FPUControl.h"

#include <cstdlib>

void setFPMode()
{
	if (!resetSimulationFloatingPoint()) std::abort();
}
