#include "MirvCommands.h"
#include "AfxBuildInfo.h"
#include "ClientEntitySystem.h"
#include "MirvPovCore.h"
#include "MirvPovMvpMusic.h"
#include "MirvPovBuyMenu.h"
#include "MirvPovKillReward.h"
#include "MirvPovRadar.h"
#include "MirvPovRadio.h"
#include "MirvPovScoreboard.h"
#include "MirvPovTeamID.h"
#include "MirvPovVoice.h"

#include "../shared/StringTools.h"

#include "SceneSystem.h"
#include "SchemaSystem.h"
#include "AfxHookSource2Rs.h"
#include "hlaeFolder.h"
#include "addresses.h"
#include "../deps/release/prop/AfxHookSource/SourceSdkShared.h"

#include "../deps/release/prop/cs2/sdk_src/public/cdll_int.h"
#include "../deps/release/prop/cs2/sdk_src/public/icvar.h"

#include <string>
#include <cstring>
#include <filesystem>

#include <algorithm>

static void PrintMirvPovEnabledBuild()
{
    advancedfx::Message("mirv_pov_mod enabled. Git: %s | Built: %s\n",
        AFX_BUILD_GIT, AFX_BUILD_UTC);
}

extern SOURCESDK::CS2::ISource2EngineToClient * g_pEngineToClient;

bool g_bHookedMirvCommands = false;

struct MirvPovCvarSetting {
	const char * name;
	int value;
	SOURCESDK::CS2::ConVarHandle handle;
	alignas(SOURCESDK::CS2::CVValue_t) unsigned char previousValue[sizeof(SOURCESDK::CS2::CVValue_t)];
	bool previousValueSaved = false;
};

static MirvPovCvarSetting g_MirvPovCvarSettings[] = {
	{ "cl_drawhud_force_radar", 1 },
	{ "cl_radar_square_when_spectating", 0 },
	{ "cl_radar_square_always", 0 },
	{ "cl_radar_show_all_players_when_spectating", 0 },
	{ "cl_trueview_show_status", 0 },
	{ "r_show_build_info", 0 }
};

static void MirvPov_CopyCvarValue(SOURCESDK::CS2::CVValue_t & dst, const SOURCESDK::CS2::CVValue_t & src)
{
	std::memcpy(&dst, &src, sizeof(dst));
}

static void MirvPov_CopyCvarValue(unsigned char * dst, const SOURCESDK::CS2::CVValue_t & src)
{
	std::memcpy(dst, &src, sizeof(src));
}

static SOURCESDK::CS2::CVValue_t * MirvPov_AsCvarValue(unsigned char * value)
{
	return reinterpret_cast<SOURCESDK::CS2::CVValue_t *>(value);
}

static void MirvPov_SetCvar(MirvPovCvarSetting & setting, int value, bool savePreviousValue)
{
	if(!SOURCESDK::CS2::g_pCVar) return;

	if(!setting.handle.IsValid()) setting.handle = SOURCESDK::CS2::g_pCVar->FindConVar(setting.name, false);
	if(!setting.handle.IsValid()) return;

	SOURCESDK::CS2::Cvar_s * cvar = SOURCESDK::CS2::g_pCVar->GetCvar(setting.handle.Get());
	if(!cvar) return;

	SOURCESDK::CS2::CVValue_t newValue = {};
	SOURCESDK::CS2::CVValue_t oldValue = {};
	MirvPov_CopyCvarValue(newValue, cvar->m_Value);
	MirvPov_CopyCvarValue(oldValue, cvar->m_Value);
	newValue.m_i32Value = value;

	if(savePreviousValue && !setting.previousValueSaved) {
		MirvPov_CopyCvarValue(setting.previousValue, oldValue);
		setting.previousValueSaved = true;
	}

	if(oldValue.m_i32Value == value) return;

	MirvPov_CopyCvarValue(cvar->m_Value, newValue);
	SOURCESDK::CS2::g_pCVar->CallChangeCallback(setting.handle, 0, &newValue, &oldValue);
}

static void MirvPov_ApplyCvarSettings()
{
	for(MirvPovCvarSetting & setting : g_MirvPovCvarSettings) {
		MirvPov_SetCvar(setting, setting.value, true);
	}
}

static void MirvPov_RestoreCvarSettings()
{
	if(!SOURCESDK::CS2::g_pCVar) return;

	for(MirvPovCvarSetting & setting : g_MirvPovCvarSettings) {
		if(!setting.previousValueSaved) continue;

		if(!setting.handle.IsValid()) setting.handle = SOURCESDK::CS2::g_pCVar->FindConVar(setting.name, false);
		if(setting.handle.IsValid()) {
			SOURCESDK::CS2::Cvar_s * cvar = SOURCESDK::CS2::g_pCVar->GetCvar(setting.handle.Get());
			if(cvar) {
				SOURCESDK::CS2::CVValue_t oldValue = {};
				SOURCESDK::CS2::CVValue_t * previousValue = MirvPov_AsCvarValue(setting.previousValue);
				MirvPov_CopyCvarValue(oldValue, cvar->m_Value);
				MirvPov_CopyCvarValue(cvar->m_Value, *previousValue);
				SOURCESDK::CS2::g_pCVar->CallChangeCallback(setting.handle, 0, previousValue, &oldValue);
			}
		}

		setting.previousValueSaved = false;
	}
}

float g_fNoFlashAmount = 0.0f;

bool g_bEndOfMatchEnabled = true;
bool g_bEndOfMatchPauseEnabled = false;

MirvGlow g_MirvGlow;
extern void deathMsgPlayers_PrintHelp_Console();

typedef void (__fastcall *g_Original_EOM_t)(u_char* param_1, uint64_t param_2);
g_Original_EOM_t g_Original_EOM = nullptr;

void __fastcall new_EOM(u_char* param_1, uint64_t param_2) {
	if (g_bEndOfMatchEnabled) return g_Original_EOM(param_1, param_2);
}

void mirvEndOfMatch_Console(advancedfx::ICommandArgs* args) {
	const auto arg0 = args->ArgV(0);
	int argc = args->ArgC();

	if(2 <= argc)
	{
		const auto arg1 = args->ArgV(1);
		if(!_stricmp(arg1,"pause")) {
			if(3 <= argc) {
				if (!g_pEngineToClient) {
					advancedfx::Warning("Cannot set demo pause-at-end: engine interface is unavailable.\n");
					return;
				}
				SOURCESDK::CS2::IDemoFile * pDemoPlayer = g_pEngineToClient->GetDemoFile();
				if (!pDemoPlayer) {
					advancedfx::Warning("Cannot set demo pause-at-end: demo player is unavailable.\n");
					return;
				}
				g_bEndOfMatchPauseEnabled = 0 != atoi(args->ArgV(2));
				pDemoPlayer->SetPauseAtEnd(g_bEndOfMatchPauseEnabled);
				return;
			}

			advancedfx::Message(
				"%s pause <0|1> - Enable (1) / disable (0) demo pause at the end of playback. (default: 0)\n"
				"Last set value: %d\n"
				, arg0, g_bEndOfMatchPauseEnabled
			);
			return;
		} else {
			g_bEndOfMatchEnabled = 0 != atoi(arg1);
			return;
		}
	}

	advancedfx::Message(
		"%s <0|1> - Enable (1) / disable (0) end of match scene (default: 1).\n"
		"%s pause - Enable (1) / disable (0) demo pause at the end of playback. (default: 0)\n"
		"Current value (match scene): %d\n"
		, arg0, arg0, g_bEndOfMatchEnabled
	);
}

CON_COMMAND(mirv_endofmatch, "Disables end of match scene.")
{
	mirvEndOfMatch_Console(args);
}

typedef void (__fastcall *g_Original_OnFlashMaxAlphaChanged_t)(u_char* param_1, u_char* param_2, float* param_3);
g_Original_OnFlashMaxAlphaChanged_t g_Original_OnFlashMaxAlphaChanged = nullptr;

void __fastcall new_OnFlashMaxAlphaChanged(u_char* param_1, u_char* param_2, float* param_3) {	
	if (g_fNoFlashAmount == 0.0f) return g_Original_OnFlashMaxAlphaChanged(param_1, param_2, param_3);

	auto newMaxAlpha = *param_3 * (1.0f - g_fNoFlashAmount);
	*param_3 = newMaxAlpha;

	return g_Original_OnFlashMaxAlphaChanged(param_1, param_2, param_3);
}

void mirvNoFlash_Console(advancedfx::ICommandArgs* args) {
	const auto arg0 = args->ArgV(0);
	int argc = args->ArgC();

	if (2 == argc)
	{
		g_fNoFlashAmount = std::clamp((float)atof(args->ArgV(1)), 0.0f, 1.0f);
		return;
	}

	advancedfx::Message(
		"%s <f> - Set the amount of noflash effect in 0.0 - 1.0 range.\n"
		"Where 0 means no reduction = default game behaviour.\n"
		"0.25 = reduce flash by 25%% percent.\n"
		"1 = remove flash completely.\n"
		"Current value: %f\n"
		, arg0, g_fNoFlashAmount 
	);

}

CON_COMMAND(mirv_noflash, "Disables flash overlay.")
{
	mirvNoFlash_Console(args);
}

static void MirvPov_LoadVoiceScript()
{
	std::filesystem::path path(GetHlaeFolder());
	path /= "resources\\AfxHookSource2\\snippets\\mirv_script_voice.js";
    AfxHookSourceRs_Engine_Load(path.string().c_str());
}

CON_COMMAND(mirv_pov_mod_teamid_debug, "Enable rate-limited mirv_pov_mod TeamID diagnostics.")
{
    const int argc = args->ArgC();
    if(1 == argc) {
        advancedfx::Message(
            "mirv_pov_mod_teamid_debug is %d.\nUsage: mirv_pov_mod_teamid_debug <0|1>\n",
            MirvPovTeamID_GetDebug() ? 1 : 0);
        return;
    }

    if(2 == argc) {
        const char * value = args->ArgV(1);
        if(0 == strcmp(value, "1") || 0 == _stricmp(value, "on") || 0 == _stricmp(value, "true")) {
            MirvPovTeamID_SetDebug(true);
            return;
        }
        if(0 == strcmp(value, "0") || 0 == _stricmp(value, "off") || 0 == _stricmp(value, "false")) {
            MirvPovTeamID_SetDebug(false);
            return;
        }
    }

    advancedfx::Message("Usage: mirv_pov_mod_teamid_debug <0|1>\n");
}

CON_COMMAND(mirv_pov_mod_mvp_music_status, "Print MVP music context and event diagnostic counters.")
{
    MirvPovMvpMusic_PrintStatus();
}

CON_COMMAND(mirv_pov_mod_debug_feature, "Configure a mirv_pov_mod feature. Features marked immediate apply now; others apply on the next enable cycle.")
{
    const int argc = args->ArgC();
    if(1 == argc) {
        MirvPovDebug_PrintFeatureStates();
        return;
    }

    if(3 == argc) {
        const char * feature = args->ArgV(1);
        const char * value = args->ArgV(2);
        const bool enable = 0 == strcmp(value, "1")
            || 0 == _stricmp(value, "on")
            || 0 == _stricmp(value, "true");
        const bool disable = 0 == strcmp(value, "0")
            || 0 == _stricmp(value, "off")
            || 0 == _stricmp(value, "false");
        const bool all = 0 == _stricmp(feature, "all");

        if(!enable && !disable) {
            advancedfx::Warning("mirv_pov_mod_debug_feature: value must be 0 or 1.\n");
            return;
        }
        if(!all && !MirvPovDebug_HasFeature(feature)) {
            advancedfx::Warning("mirv_pov_mod_debug_feature: unknown feature '%s'.\n", feature);
            MirvPovDebug_PrintFeatureStates();
            return;
        }
        if(MirvPovDebug_SetFeatureEnabled(feature, enable)) {
            advancedfx::Message(
                "mirv_pov_mod_debug_feature %s %d%s.\n",
                feature,
                enable ? 1 : 0,
                MirvPovDebug_IsFeatureImmediate(feature) ? " (immediate)"
                    : MirvPov_IsEnabled() ? " (pending: run mirv_pov_mod 0, then mirv_pov_mod 1)" : "");
            return;
        }
    }

    advancedfx::Message(
        "Usage: mirv_pov_mod_debug_feature <feature|all> <0|1>\n"
        "Features marked immediate apply now; mvp_music affects subsequent MVP events.\n"
        "Existing audio finishes naturally. Other changes apply after mirv_pov_mod 0, then mirv_pov_mod 1.\n");
    MirvPovDebug_PrintFeatureStates();
}

CON_COMMAND(mirv_pov_debug_feature, "Compatibility alias for mirv_pov_mod_debug_feature.")
{
    mirv_pov_mod_debug_feature(args);
}

CON_COMMAND(mirv_pov_mod_buymenu, "Sync the observed player's native buy menu during demo playback. Disabled by default; requires mirv_pov_mod.")
{
    if(args->ArgC() == 2) {
        const char * value = args->ArgV(1);
        if(!_stricmp(value, "1") || !_stricmp(value, "true") || !_stricmp(value, "on")) {
            MirvPovBuyMenu_SetEnabled(true);
            advancedfx::Message("mirv_pov_mod_buymenu enabled. Requires mirv_pov_mod 1 during demo playback.\n");
            return;
        }
        if(!_stricmp(value, "0") || !_stricmp(value, "false") || !_stricmp(value, "off")) {
            MirvPovBuyMenu_SetEnabled(false);
            advancedfx::Message("mirv_pov_mod_buymenu disabled.\n");
            return;
        }
    }
    advancedfx::Message("Usage: mirv_pov_mod_buymenu <0|1>\nCurrent: %s\nDefault: disabled. Requires mirv_pov_mod 1 during demo playback.\n",
        MirvPovBuyMenu_IsEnabled() ? "enabled" : "disabled");
}

CON_COMMAND(mirv_pov_mod_buymenu_status, "Inspect native POV buy menu simulation and recorded player state.")
{
    MirvPovBuyMenu_PrintStatus();
}

CON_COMMAND(mirv_pov_mod, "POV HUD with radar, feedback, and native pickup prompts. Offline demo playback only.")
{
	int argc = args->ArgC();
	if(2 == argc) {
		const char * arg1 = args->ArgV(1);
				if(0 == _stricmp(arg1, "true") || 0 == _stricmp(arg1, "1") || 0 == _stricmp(arg1, "on")) {
					HMODULE hClient = GetModuleHandleW(L"client.dll");
					if(!MirvPov_IsEnabled()) MirvPovDebug_ApplyFeatureConfiguration();
					if(MirvPovDebug_IsFeatureEnabled("voice_script")) MirvPov_LoadVoiceScript();
				if(MirvPovDebug_IsFeatureEnabled("cvars")) MirvPov_ApplyCvarSettings();
				if(MirvPovDebug_IsFeatureEnabled("teamid")) MirvPovTeamID_ApplyPatches(hClient);
						MirvPov_Enable(hClient);
					PrintMirvPovEnabledBuild();
					#if AFX_MIRV_POV_DIAGNOSTICS
					advancedfx::Message(
					"Current fix: killreward (HudChat: %s); radio / grenade-radio (HudChat: %s).\n"
					"Radio mode: %d (%s). Switch: mirv_pov_mod_radio_mode 0..6\n",
					MirvPovKillReward_IsAvailable() ? "available" : "unavailable",
					MirvPovRadio_IsAvailable() ? "available" : "unavailable",
						MirvPovRadio_GetMode(),
						MirvPovRadio_GetModeDescription(MirvPovRadio_GetMode()));
					#endif
			return;
		}
		if(0 == _stricmp(arg1, "false") || 0 == _stricmp(arg1, "0") || 0 == _stricmp(arg1, "off")) {
			MirvPov_Disable();
			MirvPov_RestoreCvarSettings();
			advancedfx::Message("mirv_pov_mod disabled.\n");
			return;
		}
	}
	advancedfx::Message(
		"Usage: mirv_pov_mod 0|1 (also accepts false|true or off|on)\n"
			"  true  - Enable POV HUD, native pickup prompts, teammate competitive radar colors, smoke-visible teammates, red enemies\n"
			"  false - Disable and restore original behavior\n"
			"Current: %s\n"
			"Note: Use mirv_pov_mod_scoreboard 1 to enable demo scoreboard sync. Offline demo only. Restores POV cvars on disable.\n"
			"Use mirv_pov_mod_buymenu 1 to enable native buy menu simulation (disabled by default).\n"
			, MirvPov_IsEnabled() ? "enabled" : "disabled"
		);
}

CON_COMMAND(mirv_pov_mod_death_feedback, "Enable POV death black screen and death banner. Enabled by default.")
{
	int argc = args->ArgC();
	if(2 == argc) {
		const char * arg1 = args->ArgV(1);
		if(0 == _stricmp(arg1, "true") || 0 == _stricmp(arg1, "1") || 0 == _stricmp(arg1, "on")) {
			MirvPov_SetDeathFeedbackEnabled(true);
			advancedfx::Message("mirv_pov_mod_death_feedback enabled.\n");
			return;
		}
		if(0 == _stricmp(arg1, "false") || 0 == _stricmp(arg1, "0") || 0 == _stricmp(arg1, "off")) {
			MirvPov_SetDeathFeedbackEnabled(false);
			advancedfx::Message("mirv_pov_mod_death_feedback disabled.\n");
			return;
		}
	}
	advancedfx::Message(
		"Usage: mirv_pov_mod_death_feedback true|false\n"
		"  true  - Enable POV death black screen and death banner\n"
		"  false - Disable POV death black screen and death banner\n"
		"Current: %s\n"
			, MirvPov_IsDeathFeedbackEnabled() ? "enabled" : "disabled"
	);
}

CON_COMMAND(mirv_pov_mod_scoreboard, "Sync demo POV scoreboard key to +showscores. Disabled by default.")
{
	int argc = args->ArgC();
	if(2 == argc) {
		const char * arg1 = args->ArgV(1);
		if(0 == _stricmp(arg1, "true") || 0 == _stricmp(arg1, "1") || 0 == _stricmp(arg1, "on")) {
			MirvPovScoreboard_SetEnabled(true);
			advancedfx::Message("mirv_pov_mod_scoreboard enabled.\n");
			return;
		}
		if(0 == _stricmp(arg1, "false") || 0 == _stricmp(arg1, "0") || 0 == _stricmp(arg1, "off")) {
			MirvPovScoreboard_SetEnabled(false);
			advancedfx::Message("mirv_pov_mod_scoreboard disabled.\n");
			return;
		}
	}
	advancedfx::Message(
		"Usage: mirv_pov_mod_scoreboard true|false\n"
		"  true  - Enable scoreboard sync from current POV target's demo ButtonScore\n"
		"  false - Disable scoreboard sync and close +showscores\n"
		"Current: %s\n"
			, MirvPovScoreboard_IsEnabled() ? "enabled" : "disabled"
	);
}

CON_COMMAND(mirv_pov_mod_voice, "Select POV player voice routing: team (default), all, enemy, or off.")
{
	int argc = args->ArgC();
	if(2 == argc) {
		const char * arg1 = args->ArgV(1);
		if(0 == _stricmp(arg1, "team") || 0 == _stricmp(arg1, "all") || 0 == _stricmp(arg1, "enemy")) {
			MirvPovVoice_SetMode(0 == _stricmp(arg1, "all") ? MirvPovVoiceMode::All
				: 0 == _stricmp(arg1, "enemy") ? MirvPovVoiceMode::Enemy : MirvPovVoiceMode::Team);
			advancedfx::Message("mirv_pov_mod_voice %s.\n", MirvPovVoice_GetModeName());
			return;
		}
		if(0 == _stricmp(arg1, "true") || 0 == _stricmp(arg1, "1") || 0 == _stricmp(arg1, "on")) {
			MirvPovVoice_SetEnabled(true);
			advancedfx::Message("mirv_pov_mod_voice %s.\n", MirvPovVoice_GetModeName());
			return;
		}
		if(0 == _stricmp(arg1, "false") || 0 == _stricmp(arg1, "0") || 0 == _stricmp(arg1, "off")) {
			MirvPovVoice_SetEnabled(false);
			advancedfx::Message("mirv_pov_mod_voice disabled.\n");
			return;
		}
	}
	advancedfx::Message(
		"Usage: mirv_pov_mod_voice team|all|enemy|off\n"
		"  team  - Listen to the current POV team (default)\n"
		"  all   - Listen to all players\n"
		"  enemy - Listen to the opposing playing team\n"
		"  off   - Restore the original voice masks and disable synthetic speaking\n"
		"  true/1/on resumes the selected mode; false/0 is an alias for off.\n"
		"  The voice HUD follows the selected mode; agent radio lines are unaffected.\n"
		"  Setting tv_listen_voice_indices to 0 while routing disables mirv_pov_mod_voice and clears both voice masks.\n"
		"Current: %s\n"
			, MirvPovVoice_GetModeName()
	);
}

///////////////////////////////////////////////////////////////////////////////

bool g_bMirvFovEnabled = false;
float g_fMirvFovValue = 90.0;
float g_bMirvFovHandleZoom = true;
float g_fMirvFovMinUnzoomedFov = 90.0;

extern float GetLastCameraFov();

bool MirvFovOverride(float &fov) {
	if(g_bMirvFovEnabled) {
		if(!g_bMirvFovHandleZoom || g_fMirvFovMinUnzoomedFov <= fov) {
			fov = g_fMirvFovValue;
			return true;
		}
	}
	return false;
}

CON_COMMAND(mirv_fov,"allows overriding FOV (Field Of View) of the camera")
{
	int argc = args->ArgC();

	if(2 <= argc)
	{
		char const * arg1 = args->ArgV(1);

		if(!_stricmp(arg1,"default"))
		{
			g_bMirvFovEnabled = false;
			return;
		}
		else
		if(!_stricmp(arg1,"handleZoom"))
		{
			if(3 <= argc)
			{
				const char * arg2 = args->ArgV(2);

				if(!_stricmp(arg2, "enabled"))
				{
					if(4 <= argc)
					{
						const char * arg3 = args->ArgV(3);

						g_bMirvFovHandleZoom = 0 != atoi(arg3);
						return;
					}

					advancedfx::Message(
						"Usage:\n"
						"mirv_fov handleZoom enabled 0|1 - Enable (1), disable (0).\n"
						"Current value: %s\n",
						g_bMirvFovHandleZoom ? "1" : "0"
					);
					return;
				}
				else
				if(!_stricmp(arg2, "minUnzoomedFov"))
				{
					if(4 <= argc)
					{
						const char * arg3 = args->ArgV(3);

						if(!_stricmp(arg3, "current"))
						{
							g_fMirvFovMinUnzoomedFov = GetLastCameraFov();
							return;
						}
						else if(StringIsEmpty(arg3) || !StringIsAlphas(arg3))
						{
							g_fMirvFovMinUnzoomedFov = atof(arg3);
							return;
						}
					}

					advancedfx::Message(
						"Usage:\n"
						"mirv_fov handleZoom minUnzoomedFov current - Set current fov as threshold.\n"
						"mirv_fov handleZoom minUnzoomedFov <f> - Set floating point value <f> as threshold.\n"
						"Current value: %f\n",
						g_fMirvFovMinUnzoomedFov
					);
					return;
				}
			}

			advancedfx::Message(
				"Usage:\n"
				"mirv_fov handleZoom enabled [...] - Whether to enable zoom handling (if enabled mirv_fov is only active if it's not below minUnzoomedFov (not zoomed)).\n"
				"mirv_fov handleZoom minUnzoomedFov [...] - Zoom detection threshold.\n"
			);
			return;
		}
		if(StringIsEmpty(arg1) || !StringIsAlphas(arg1))
		{
			g_bMirvFovEnabled = true;
			g_fMirvFovValue = atof(arg1);
			return;
		}
	}

	advancedfx::Message(
		"Usage:\n"
		"mirv_fov <f> - Override fov with given floating point value <f>.\n"
		"mirv_fov default - Revert to the game's default behaviour.\n"
		"mirv_fov handleZoom [...] - Handle zooming (e.g. AWP in CS:GO).\n"
	);
	{
		advancedfx::Message("Current value: ");

		if(!g_bMirvFovEnabled)
			advancedfx::Message("default (currently: %f)\n", GetLastCameraFov());
		else
			advancedfx::Message("%f\n", g_fMirvFovValue);
	}
}

bool shouldGlowProjectile(const char* className, int team) {
	if (team != 2 && team != 3) return true;

	bool shouldGlow = true;
	std::string teamStr = team == 2 ? "t" : "ct";

	if (!_stricmp(className, "smokegrenade_projectile")) {
		shouldGlow = g_MirvGlow.nades["smokes"][teamStr];

	} else if (!_stricmp(className, "hegrenade_projectile")) {
		shouldGlow = g_MirvGlow.nades["grenades"][teamStr];

	} else if (!_stricmp(className, "flashbang_projectile")) {
		shouldGlow = g_MirvGlow.nades["flashbangs"][teamStr];

	} else if (!_stricmp(className, "molotov_projectile")) {
		shouldGlow = g_MirvGlow.nades["molotovs"][teamStr];

	} else if (!_stricmp(className, "decoy_projectile")) {
		shouldGlow = g_MirvGlow.nades["decoys"][teamStr];
	}

	return shouldGlow;
}

typedef void (__fastcall *g_Original_setGlowProps_t)(u_char* glowProperty, int param_2, float param_3);
g_Original_setGlowProps_t g_Original_setGlowProps = nullptr;

void new_setGlowProps (u_char* glowProperty, int param_2, float param_3) {
	SOURCESDK::CS2::Cvar_s * handle_show_xray = SOURCESDK::CS2::g_pCVar->GetCvar(SOURCESDK::CS2::g_pCVar->FindConVar("spec_show_xray", false).Get());

	if (handle_show_xray != nullptr && handle_show_xray->m_Value.m_bValue == true) {
		auto shouldGlow = true;
		CEntityInstance* resolvedPlayerPawn = 0;

		auto ent = (CEntityInstance*)(glowProperty - g_clientDllOffsets.C_BaseModelEntity.m_Glow);
		auto name = ent->GetClassName();
		auto team = ent->GetTeam();
		auto handle = ent->GetHandle();

		if (handle.IsValid() && g_MirvGlow.entities.find(handle.ToInt()) != g_MirvGlow.entities.end()) {
			shouldGlow = g_MirvGlow.entities[handle.ToInt()];
		} else if (StringEndsWith(name, "_projectile") && (team == 2 || team == 3)) {
			shouldGlow = shouldGlowProjectile(name, team);
		} else if (ent->IsPlayerPawn()) {
			resolvedPlayerPawn = ent;
		} else {
			auto ownerHandle = SOURCESDK::CS2::CEntityHandle::CEntityHandle(*(uint32_t*)((u_char*)ent + g_clientDllOffsets.C_BaseEntity.m_hOwnerEntity));
			if (ownerHandle.IsValid()) {
				auto ownerEnt = (CEntityInstance*)g_GetEntityFromIndex(*g_pEntityList,ownerHandle.GetEntryIndex());
				if (0 != ownerEnt && ownerEnt->IsPlayerPawn()) {
					resolvedPlayerPawn = ownerEnt;
				}
			} else {
				auto sceneNode = *(u_char**)(ent + g_clientDllOffsets.C_BaseEntity.m_pGameSceneNode);
				auto parentNode = *(u_char**)(sceneNode + g_clientDllOffsets.CGameSceneNode.m_pParent);
				if (0 != parentNode) {
					auto parentEnt = *(CEntityInstance**)(parentNode + g_clientDllOffsets.CGameSceneNode.m_pOwner);
					if (0 != parentEnt && parentEnt->IsPlayerPawn()) {
						resolvedPlayerPawn = parentEnt;
					}
				};
			}
		}

		if (0 != resolvedPlayerPawn) {
			auto controllerHandle = resolvedPlayerPawn->GetPlayerControllerHandle();
			if (controllerHandle.IsValid()) {
				if(auto controller = (CEntityInstance*)g_GetEntityFromIndex(*g_pEntityList,controllerHandle.GetEntryIndex())) {
					auto steamId = controller->GetSteamId();

					if (g_MirvGlow.players.find(steamId) != g_MirvGlow.players.end()) shouldGlow = g_MirvGlow.players[steamId];
				}
			}
		}

		if (!shouldGlow) return g_Original_setGlowProps(glowProperty, 0, param_3);
	}

	return g_Original_setGlowProps(glowProperty, param_2, param_3);
}

typedef bool (__fastcall * org_shouldGlow_t)(u_char* glowProperty);
org_shouldGlow_t org_shouldGlow = nullptr;

bool new_shouldGlow(u_char* glowProperty) {
	auto result = org_shouldGlow(glowProperty);
	if (0 == *(u_char**)(glowProperty + AFXADDR_GET(cs2_client_CGlowProperty_pUnkObject_offset))) return result;

	auto ent = (CEntityInstance*)(glowProperty - g_clientDllOffsets.C_BaseModelEntity.m_Glow);
	auto handle = ent->GetHandle();

	if (handle.IsValid() && g_MirvGlow.entities.find(handle.ToInt()) != g_MirvGlow.entities.end()) {
		result = g_MirvGlow.entities[handle.ToInt()];
	}

	return result;
}

CON_COMMAND(mirv_glow, "Manage glow drawing.")
{
    int argC = args->ArgC();
    const char * arg0 = args->ArgV(0);

    if (2 <= argC) {
        const char * arg1 = args->ArgV(1);
        if (!_stricmp("projectiles", arg1)) {
            if (3 <= argC) {
                auto arg2 = afxUtils::stringToLowerCase(args->ArgV(2));

				if (g_MirvGlow.nades.find(arg2) != g_MirvGlow.nades.end()) {
					if (4 <= argC) {
						auto arg3 = afxUtils::stringToLowerCase(args->ArgV(3));
						auto nade = g_MirvGlow.nades[arg2];
						if (nade.find(arg3) != nade.end()) {
							if (5 <= argC) {
								g_MirvGlow.nades[arg2][arg3] = 0 != atoi(args->ArgV(4));
								return;
							}
							advancedfx::Message(
								"%s %s %s %s 0|1\n"
								"Current Value: %s\n"
								, arg0, arg1, arg2.c_str(), arg3.c_str(), nade[arg3] ? "1" : "0"
							);
							return;
						}
					}

					advancedfx::Message(
						"%s %s %s T  0|1 - Enable (1) / disable (0) glow for T %s.\n"
						"%s %s %s CT 0|1 - Enable (1) / disable (0) glow for CT %s.\n"
						, arg0, arg1, arg2.c_str(), arg1
						, arg0, arg1, arg2.c_str(), arg1
					);
					return;
				}
            }

			advancedfx::Message(
				"%s %s smokes     T  0|1 - Enable (1) / disable (0) glow for T smokes.\n"
				"%s %s smokes     CT 0|1 - Enable (1) / disable (0) glow for CT smokes.\n"
				"%s %s grenades   T  0|1 - Enable (1) / disable (0) glow for T grenades.\n"
				"%s %s grenades   CT 0|1 - Enable (1) / disable (0) glow for CT grenades.\n"
				"%s %s flashbangs T  0|1 - Enable (1) / disable (0) glow for T flashbangs.\n"
				"%s %s flashbangs CT 0|1 - Enable (1) / disable (0) glow for CT flashbangs.\n"
				"%s %s molotovs   T  0|1 - Enable (1) / disable (0) glow for T molotovs.\n"
				"%s %s molotovs   CT 0|1 - Enable (1) / disable (0) glow for CT molotovs.\n"
				"%s %s decoys     T  0|1 - Enable (1) / disable (0) glow for T decoys.\n"
				"%s %s decoys     CT 0|1 - Enable (1) / disable (0) glow for CT decoys.\n"
				, arg0, arg1
				, arg0, arg1
				, arg0, arg1
				, arg0, arg1
				, arg0, arg1
				, arg0, arg1
				, arg0, arg1
				, arg0, arg1
				, arg0, arg1
				, arg0, arg1
			);
			return;
        } else if (!_stricmp("players", arg1)) {
            if (3 <= argC) {
                const char * arg2 = args->ArgV(2);
                if (!_stricmp("set", arg2) && 5 <= argC) {
                    const char * arg3 = args->ArgV(3);
                    if(StringIBeginsWith(arg3,"x")) arg3++;
                    g_MirvGlow.players[strtoull(arg3,nullptr,10)] = 0 != atoi(args->ArgV(4));
                    return;
                }
                else if (!_stricmp("remove", arg2) && 4 <= argC) {
                    const char * arg3 = args->ArgV(3);
                    if(StringIBeginsWith(arg3,"x")) arg3++;                    
                    g_MirvGlow.players.erase(strtoull(arg3,nullptr,10));
                    return;
                }
                else if (!_stricmp("print", arg2)) {
                    for(auto it = g_MirvGlow.players.begin(); it != g_MirvGlow.players.end(); it++) {
                        advancedfx::Message("x%llu: %i\n",it->first,it->second ? 1 : 0);
                    }
                    return;
                }                
                else if (!_stricmp("help", arg2)) {
                    deathMsgPlayers_PrintHelp_Console();
					return;
				}
            }
			advancedfx::Message(
				"%s %s set x<ullXuid> 0|1 - Enable (1) / disable (0) glow for given player.\n"
				"%s %s remove x<ullXuid> - Remove entry from list.\n"
				"%s %s print - Print entries.\n"
				"%s %s help - Print players info.\n"
				, arg0, arg1
				, arg0, arg1
				, arg0, arg1
				, arg0, arg1
			);
            return;
        } else if (!_stricmp("entities", arg1)) {
            if (3 <= argC) {
                const char * arg2 = args->ArgV(2);
                if (!_stricmp("set", arg2) && 5 <= argC) {
                    auto arg3 = (uint32_t)strtoul(args->ArgV(3), nullptr, 10);
                    g_MirvGlow.entities[arg3] = 0 != atoi(args->ArgV(4));
                    return;
                }
                else if (!_stricmp("remove", arg2) && 4 <= argC) {
                    auto arg3 = (uint32_t)strtoul(args->ArgV(3), nullptr, 10);
                    g_MirvGlow.entities.erase(arg3);
                    return;
                }
                else if (!_stricmp("print", arg2)) {
                    for(auto it = g_MirvGlow.entities.begin(); it != g_MirvGlow.entities.end(); it++) {
                        advancedfx::Message("%u: %i\n",it->first,it->second ? 1 : 0);
                    }
                    return;
                }                
            }
			advancedfx::Message(
				"%s %s set <uHandle> 0|1 - Enable (1) / disable (0) glow for given entity.\n"
				"%s %s remove <uHandle> - Remove entry from list.\n"
				"%s %s print - Print entries.\n"
				"Tip: use mirv_listentities to get handles.\n"
				, arg0, arg1
				, arg0, arg1
				, arg0, arg1
			);
            return;
        }
    }

    advancedfx::Message(
        "%s projectiles [...] - Control glow per projectiles.\n"
		"%s players [...] - Control glow per player.\n"
		"%s entities [...] - Control glow per entity.\n"
        , arg0
        , arg0
        , arg0
    );
}

typedef void* (__fastcall * ForceUpdateSkybox_t)(void* This);
extern ForceUpdateSkybox_t org_ForceUpdateSkybox;

bool getAddressesFromClient() {
	if (0 == AFXADDR_GET(cs2_client_OnFlashMaxAlphaChanged)
		|| 0 == AFXADDR_GET(cs2_client_EOM)
		|| 0 == AFXADDR_GET(cs2_client_SetGlowProps))
		return false;

	g_Original_OnFlashMaxAlphaChanged = (g_Original_OnFlashMaxAlphaChanged_t)AFXADDR_GET(cs2_client_OnFlashMaxAlphaChanged);
	g_Original_EOM = (g_Original_EOM_t)AFXADDR_GET(cs2_client_EOM);
	g_Original_setGlowProps = (g_Original_setGlowProps_t)AFXADDR_GET(cs2_client_SetGlowProps);

	// Optional, hooked when available:
	org_shouldGlow = (org_shouldGlow_t)AFXADDR_GET(cs2_client_CGlowProperty_ShouldGlow);
	org_ForceUpdateSkybox = (ForceUpdateSkybox_t)AFXADDR_GET(cs2_client_C_EnvSky_ForceUpdateSkybox);

	return true;
}

void HookMirvCommands(HMODULE clientDll) {
	if (g_bHookedMirvCommands) return;

	if (!getAddressesFromClient()) return;

	DetourTransactionBegin();
    DetourUpdateThread(GetCurrentThread());

	DetourAttach(&(PVOID&)g_Original_OnFlashMaxAlphaChanged, new_OnFlashMaxAlphaChanged);
	DetourAttach(&(PVOID&)g_Original_EOM, new_EOM);
	DetourAttach(&(PVOID&)g_Original_setGlowProps, new_setGlowProps);
	if (org_shouldGlow) DetourAttach(&(PVOID&)org_shouldGlow, new_shouldGlow);
	if (org_ForceUpdateSkybox) DetourAttach(&(PVOID&)org_ForceUpdateSkybox, new_ForceUpdateSkybox);

	if(NO_ERROR != DetourTransactionCommit()) {
		ErrorBox("Failed to detour MirvCommands functions.");
		return;
	}

	g_bHookedMirvCommands = true;
};

