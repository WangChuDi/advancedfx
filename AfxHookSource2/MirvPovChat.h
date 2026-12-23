#pragma once

#include <Windows.h>
#include <cstdint>

uintptr_t MirvPovChat_GetSayTextHandler(HMODULE clientDll);
bool MirvPovChat_EnsureHooks(HMODULE clientDll);
