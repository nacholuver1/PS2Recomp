#include "ps2_runtime.h"
#include "runtime/ps2_memory.h"

#include <algorithm>

// For Unit tests link ps2_runtime without the generated runner source.
uint32_t g_ps2RecompiledFunctionTableBase = 0x00000000u;
uint32_t g_ps2RecompiledFunctionTableEnd = PS2_RAM_SIZE;
uint32_t g_ps2RecompiledFunctionTableSlotCount = PS2_RAM_SIZE >> 2;

static PS2Runtime::RecompiledFunction g_ps2RecompiledFunctionTableStorage[PS2_RAM_SIZE >> 2] = {};
PS2Runtime::RecompiledFunction *g_ps2RecompiledFunctionTable = g_ps2RecompiledFunctionTableStorage;

void reset_ps2_test_function_table()
{
    std::fill(g_ps2RecompiledFunctionTable,
              g_ps2RecompiledFunctionTable + g_ps2RecompiledFunctionTableSlotCount,
              nullptr);
}
