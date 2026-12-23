#include "stdafx.h"
#include "MirvPovChat.h"
#include "MirvPovCore.h"
#include "WrpConsole.h"
#include "../deps/release/prop/cs2/sdk_src/public/cdll_int.h"
#include "../deps/release/Detours/src/detours.h"
#include "../shared/AfxConsole.h"
#include "../shared/binutils.h"
#include <cstring>

extern SOURCESDK::CS2::ISource2EngineToClient * g_pEngineToClient;

namespace {
using ChatHandler = void (__fastcall *)(void *, const unsigned char *);
ChatHandler originalSayText = nullptr;
ChatHandler originalSayText2 = nullptr;

uintptr_t UniqueHandler(HMODULE clientDll, const char * pattern)
{
    Afx::BinUtils::ImageSectionsReader sections(clientDll);
    sections.Next(IMAGE_SCN_MEM_EXECUTE);
    if(sections.Eof()) return 0;
    auto code = sections.GetMemRange();
    auto match = Afx::BinUtils::FindPatternString(code, pattern);
    if(match.IsEmpty()) return 0;
    auto rest = Afx::BinUtils::MemRange(match.Start + 1, code.End);
    return Afx::BinUtils::FindPatternString(rest, pattern).IsEmpty() ? match.Start : 0;
}

bool HidePlayerChat(const unsigned char * message, size_t chatOffset, size_t playerOffset)
{
    if(!message || !MirvPov_IsEnabled() || MirvPovDebug_IsFeatureEnabled("chat")) return false;
    if(!message[chatOffset] || !g_pEngineToClient || !g_pEngineToClient->GetDemoFile()) return false;
    int32_t playerIndex;
    memcpy(&playerIndex, message + playerOffset, sizeof(playerIndex));
    return playerIndex >= 1 && playerIndex <= 64;
}

void __fastcall OnSayText(void * owner, const unsigned char * message)
{
    if(!HidePlayerChat(message, 0x50, 0x54)) originalSayText(owner, message);
}

void __fastcall OnSayText2(void * owner, const unsigned char * message)
{
    if(!HidePlayerChat(message, 0x70, 0x74)) originalSayText2(owner, message);
}
} // namespace

uintptr_t MirvPovChat_GetSayTextHandler(HMODULE clientDll)
{
    // Kill rewards resolve the call at +0x47 even if the entry is already detoured.
    if(!clientDll) return 0;
    static const uintptr_t entry = UniqueHandler(clientDll,
        "48 83 EC 58 8B 42 54 83 F8 FF 74 ?? FF C8 EB ?? "
        "B8 FF FF FF FF 4C 8B 4A 48 49 83 E1 FC 80 7A 50 00");
    return entry;
}

bool MirvPovChat_EnsureHooks(HMODULE clientDll)
{
    if(originalSayText && originalSayText2) return true;
    const auto sayText = MirvPovChat_GetSayTextHandler(clientDll);
    if(!sayText) return false;
    const auto sayText2 = UniqueHandler(clientDll,
        "48 89 4C 24 08 55 41 56 48 8D AC 24 68 F3 FF FF 48 81 EC 98 0D 00 00 "
        "48 8B 0D ?? ?? ?? ?? 4C 8B F2 48 8B 01 FF 90 50 01 00 00 84 C0 74 12 "
        "E8 ?? ?? ?? ?? 80 B8 82 00 00 00 00 0F 85 ?? ?? ?? ?? 41 8B 46 74 "
        "48 89 BC 24 88 0D 00 00 4C 89 A4 24 80 0D 00 00 41 BC FF FF FF FF "
        "4C 89 AC 24 78 0D 00 00 83 F8 FF 74 04 44 8D 60 FF 41 80 7E 70 00");
    if(!sayText2 || DetourTransactionBegin() != NO_ERROR) return false;

    originalSayText = reinterpret_cast<ChatHandler>(sayText);
    originalSayText2 = reinterpret_cast<ChatHandler>(sayText2);
    LONG status = DetourUpdateThread(GetCurrentThread());
    if(status == NO_ERROR) status = DetourAttach(&(PVOID &)originalSayText, OnSayText);
    if(status == NO_ERROR) status = DetourAttach(&(PVOID &)originalSayText2, OnSayText2);
    if(status == NO_ERROR) status = DetourTransactionCommit();
    else DetourTransactionAbort();
    if(status == NO_ERROR) return true;
    originalSayText = nullptr;
    originalSayText2 = nullptr;
    return false;
}

CON_COMMAND(mirv_pov_mod_chat, "Show (1, default) or hide (0) new player text chat during POV demo playback.")
{
    if(args->ArgC() == 2 && (!strcmp(args->ArgV(1), "0") || !strcmp(args->ArgV(1), "1"))) {
        if(!MirvPovDebug_SetFeatureEnabled("chat", args->ArgV(1)[0] == '1')) return;
    } else {
        advancedfx::Message("Usage: mirv_pov_mod_chat 0|1 (0 hides player chat, 1 shows it). Requires mirv_pov_mod 1.\n");
    }
    advancedfx::Message("mirv_pov_mod_chat %d%s\n", MirvPovDebug_IsFeatureEnabled("chat") ? 1 : 0,
        MirvPov_IsEnabled() ? "" : " (POV mod inactive)");
}
