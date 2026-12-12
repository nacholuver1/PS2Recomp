#include "ps2_runtime.h"
#include "runtime/ps2_memory.h"

uint32_t g_ps2RecompiledFunctionTableBase = 0x00000000u;
uint32_t g_ps2RecompiledFunctionTableEnd = 0x01000000u;
uint32_t g_ps2RecompiledFunctionTableSlotCount = 0x01000000u >> 2;

static PS2Runtime::RecompiledFunction g_ps2RecompiledFunctionTableStorage[0x01000000u >> 2] = {};
PS2Runtime::RecompiledFunction *g_ps2RecompiledFunctionTable = g_ps2RecompiledFunctionTableStorage;