#pragma once
#include "ModuleHost.h"
namespace revenant_compat {
// Exact loaded-image validation; never identifies a build from its file name.
const char* IdentifySupportedBuild(HMODULE module) noexcept;
}
