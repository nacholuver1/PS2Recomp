// Host side of the guest ABI (ps2_guest_context.h): the table of host functions every set of game code gets, and
// registration of a set (from a game DLL's exported register function or, in a static build, the set's own register function).
// Host code only.
#pragma once

#include "ps2_runtime.h"

#include <vector>

// The host function table. Filled once; static storage, so sets may keep a copy for the life of the process.
const Ps2HostApi &ps2GuestHostApi();

// Asks the set setId ("resident", "ovl005", "audit") for its range (setBegin, setEnd). Returns PS2_GUEST_OK or the
// set's error (PS2_GUEST_ERR_SET when the function belongs to another set).
int32_t ps2GuestQuery(Ps2GuestRegisterFn registerFn, const char *setId, uint32_t &setBegin, uint32_t &setEnd);

// Lets a set fill `table` (one slot per 4 bytes from `base`; sized by the caller, cleared here). Returns PS2_GUEST_OK or
// the set's error; on an error the table is left empty.
int32_t ps2GuestFill(Ps2GuestRegisterFn registerFn, const char *setId, uint32_t base,
                     std::vector<PS2Runtime::RecompiledFunction> &table);

// The resident set: query, allocate the table from the set's own range, fill it and publish it through the
// g_ps2RecompiledFunctionTable* globals (which the exe defines). Call once, before any guest code runs.
int32_t ps2GuestRegisterResident(Ps2GuestRegisterFn registerFn);

const char *ps2GuestErrorText(int32_t error);
