#include "stdafx.h"

#include "MirvPanorama.h"
#include "WrpConsole.h"
#include "addresses.h"

#include "../deps/release/prop/cs2/sdk_src/public/tier1/utlmap.h"
#include "../deps/release/prop/cs2/sdk_src/public/tier1/utlstring.h"
#include "../deps/release/prop/cs2/sdk_src/public/tier1/utlvector.h"
#include "../shared/StringTools.h"

#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

// credit https://github.com/danielkrupinski/Osiris
// for some of the panorama related code

namespace {

typedef uint8_t CStyleSymbol;

struct CStyleProperty {
	const char* GetDescription(CStyleSymbol sym) {
		typedef const char* (__fastcall *fn_t)(void* This, CStyleSymbol sym);
		return ((fn_t)(*(void***)this)[AFXADDR_GET(cs2_panorama_CStyleProperty_GetDescription_vtable_idx)])(this, sym);
	}

	bool ParseValue (CStyleSymbol symbol, const char* value) {
		typedef bool (__fastcall * fn_t)(void * This, CStyleSymbol symbol, const char* value);
		return ((fn_t)(*(void***)this)[AFXADDR_GET(cs2_panorama_CStyleProperty_Parse_vtable_idx)])(this, symbol, value);
	}
};

typedef void (__fastcall * g_CPanelStyleSetPropertyOwned_t)(void * This, void * property);
typedef void (__fastcall * g_CPanelStyleClearProperty_t)(void * This, uint8_t symbol);
typedef void (__fastcall * g_CPanelStyleClearAllProperties_t)(void * This);
typedef void (__fastcall * g_CUIPanelApplyStyles_t)(void * This, bool applyChildren);
typedef void (__fastcall * g_CUIPanelAfterStylesApplied_t)(void * This, bool changed, uint8_t repaintLevel, bool children, bool applyChildStyles);
typedef void (__fastcall * g_CUIPanelMarkLayoutDirty_t)(void * This);

struct IUIStyleFactory {
	static IUIStyleFactory* GetFactory() {
		auto engine = MirvPanorama_GetUIEngine();

		if (nullptr == engine || nullptr == *engine) {
			advancedfx::Warning("pUIEngine is null\n");
			return nullptr;
		}

		if (AFXADDR_INVALID == AFXADDR_GET(cs2_panorama_CUIEngine_UIStyleFactory_vtable_idx)) {
			return nullptr;
		}

		typedef IUIStyleFactory* (__fastcall *UIStyleFactory_t)(void* ptr);
		const auto uiStyleFactory = (UIStyleFactory_t)((*(void***)(*engine))[AFXADDR_GET(cs2_panorama_CUIEngine_UIStyleFactory_vtable_idx)]);
		return uiStyleFactory(*engine);
	}

	bool BRegisteredAlias(CStyleSymbol sym) {
		typedef bool (__fastcall *fn_t)(void* This, CStyleSymbol sym);
		return ((fn_t)(*(void***)this)[AFXADDR_GET(cs2_panorama_IUIStyleFactory_BRegisteredAlias_vtable_idx)])(this, sym);
	}

	CStyleSymbol GetPropertyNameForAlias(CStyleSymbol sym) {
		typedef CStyleSymbol* (__fastcall *fn_t)(void* This, CStyleSymbol* out, CStyleSymbol sym);
		CStyleSymbol result = 0xFF;
		((fn_t)(*(void***)this)[AFXADDR_GET(cs2_panorama_IUIStyleFactory_GetPropertyNameForAlias_vtable_idx)])(this, &result, sym);
		return result;
	}

	CStyleProperty* CreateStyleProperty(CStyleSymbol sym) {
		typedef CStyleProperty* (__fastcall *fn_t)(void* This, CStyleSymbol sym);
		return ((fn_t)(*(void***)this)[AFXADDR_GET(cs2_panorama_IUIStyleFactory_CreateStyleProperty_vtable_idx)])(this, sym);
	}

	void FreeStyleProperty(CStyleProperty* prop) {
		typedef void (__fastcall *fn_t)(void* This, CStyleProperty* prop);
		((fn_t)(*(void***)this)[AFXADDR_GET(cs2_panorama_IUIStyleFactory_FreeStyleProperty_vtable_idx)])(this, prop);
	}

	const SOURCESDK::CS2::CUtlVector<SOURCESDK::CS2::CUtlString>& GetSortedPropertyAndAliasNames() {
		typedef const SOURCESDK::CS2::CUtlVector<SOURCESDK::CS2::CUtlString>* (__fastcall *fn_t)(void* This);
		return *((fn_t)(*(void***)this)[AFXADDR_GET(cs2_panorama_IUIStyleFactory_GetSortedPropertyAndAliasNames_vtable_idx)])(this);
	}
};

struct CPanel2D {
	const char* getClassName() {
		void * pClientClass = ((void * (__fastcall *)(void *)) (*(void***)this)[AFXADDR_GET(cs2_client_CPanel2D_GetClientClass_vtable_idx)]) (this);

		if(pClientClass) {
			return *(const char**)((unsigned char*)pClientClass + AFXADDR_GET(cs2_client_CPanel2D_ClientClass_pszName_offset));
		}

		return nullptr;
	}
};

CStyleSymbol FindStyleSymbol(const char* name) {
	typedef uint8_t* (__fastcall *Resolve_t)(uint8_t*, const char*);
	if (auto resolve = (Resolve_t)AFXADDR_GET(cs2_panorama_CStyleSymbol_Resolve)) {
		CStyleSymbol result = 0xFF;
		resolve(&result, name);
		return result;
	}

	auto symbols = (SOURCESDK::CS2::CUtlMap<SOURCESDK::CS2::CUtlString, uint8_t>*)AFXADDR_GET(cs2_panorama_g_StylePropertySymbols);
	if (!symbols) return 0xFF;
	for (int i = 0; i < symbols->numElements; ++i) {
		if (std::strcmp(symbols->memory[i].key.Get(), name) == 0) return symbols->memory[i].value;
	}
	return 0xFF;
}

void helpStyles_Console(const char* styleName) {
	auto factory = IUIStyleFactory::GetFactory();
	if (!factory) {
		advancedfx::Warning("AFXWARNING: Panorama style factory is unavailable.\n");
		return;
	}

	if (nullptr != styleName) {
		auto symbol = FindStyleSymbol(styleName);
		CStyleProperty* property = symbol == 0xFF ? nullptr : factory->CreateStyleProperty(symbol);
		if (!property) {
			advancedfx::Warning("Unknown style property '%s'.\n", styleName);
			return;
		}

		const char* desc = property->GetDescription(symbol);
		if (nullptr != desc) {
			advancedfx::Message("%s\n", desc);
		} else {
			advancedfx::Message("No description available\n");
		}

		factory->FreeStyleProperty(property);
		return;
	}

	const auto& names = factory->GetSortedPropertyAndAliasNames();
	std::unordered_map<CStyleSymbol, const char*> symbolNames;

	for (int i = 0; i < names.Count(); ++i) {
		const char* name = names[i].Get();
		if (!name) continue;
		auto symbol = FindStyleSymbol(name);
		if (symbol != 0xFF) symbolNames[symbol] = name;
	}

	for (int i = 0; i < names.Count(); ++i) {
		const char* name = names[i].Get();
		if (!name) continue;

		auto symbol = FindStyleSymbol(name);
		if (factory->BRegisteredAlias(symbol)) {
			auto parent = factory->GetPropertyNameForAlias(symbol);
			auto it = symbolNames.find(parent);
			const char* parentName = it != symbolNames.end() ? it->second : "?";
			advancedfx::Message("%i/%i: %s (alias to %s)\n", i, symbol, name, parentName);
		} else {
			advancedfx::Message("%i/%i: %s\n", i, symbol, name);
		}
	}
}

struct CUIPanel {
	bool setStyle(const char* name, const char* value) {
		auto factory = IUIStyleFactory::GetFactory();
		auto setPropertyOwned = (g_CPanelStyleSetPropertyOwned_t)AFXADDR_GET(cs2_panorama_CPanelStyle_SetPropertyOwned);
		if (!factory || !setPropertyOwned) {
			advancedfx::Warning("Cannot set style.\n");
			return false;
		}

		auto symbol = FindStyleSymbol(name);
		CStyleProperty* property = symbol == 0xFF ? nullptr : factory->CreateStyleProperty(symbol);

		if (!property) {
			advancedfx::Warning("Unknown style property '%s'.\n", name);
			return false;
		}

		if (!property->ParseValue(symbol, value)) {
			factory->FreeStyleProperty(property);
			advancedfx::Warning("Invalid value for style property '%s': %s\n", name, value);
			return false;
		}

		setPropertyOwned((u_char*)this + CS2::PanoramaUIPanel::panelStyle, property);
		return true;
	}

	bool clearStyle(const char* name) {
		auto symbol = FindStyleSymbol(name);

		if (symbol == 0xFF) {
			advancedfx::Warning("Unknown style property '%s'.\n", name);
			return false;
		}

		if (auto factory = IUIStyleFactory::GetFactory()) {
			if (factory->BRegisteredAlias(symbol)) {
				auto parentSym = factory->GetPropertyNameForAlias(symbol);
				if (parentSym != 0xFF) symbol = parentSym;
			}
		}

		void* style = (u_char*)this + CS2::PanoramaUIPanel::panelStyle;
		((g_CPanelStyleClearProperty_t)(*(void***)style)[AFXADDR_GET(cs2_panorama_CPanelStyle_ClearProperty_vtable_idx)])(style, symbol);
		applyStyles();
		return true;
	}

	void clearAllStyles() {
		void* style = (u_char*)this + CS2::PanoramaUIPanel::panelStyle;
		((g_CPanelStyleClearAllProperties_t)(*(void***)style)[AFXADDR_GET(cs2_panorama_CPanelStyle_ClearAllProperties_vtable_idx)])(style);
		applyStyles();
	}

	void applyStyles() {
		((g_CUIPanelApplyStyles_t)(*(void***)this)[AFXADDR_GET(cs2_panorama_CUIPanel_ApplyStyles_vtable_idx)])(this, true);

		// Clearing already removes the computed property, so ApplyStyles sees no change and doesn't repaint.
		// Mirror what SetProperty does at the end: repaint and recompute the panel's cached "has property" flags.
		((g_CUIPanelAfterStylesApplied_t)(*(void***)this)[AFXADDR_GET(cs2_panorama_CUIPanel_AfterStylesApplied_vtable_idx)])(this, true, 0, true, false);

		// Mark layout dirty (sets panel+0x228 |= 3).
		((g_CUIPanelMarkLayoutDirty_t)(*(void***)this)[AFXADDR_GET(cs2_panorama_CUIPanel_MarkLayoutDirty_vtable_idx)])(this);
	}
};

u_char* GetHudPanel() {
	auto hud = MirvPanorama_GetHudPanel();
	return hud && *hud ? ((u_char***)hud)[0][1] : nullptr;
}

short FindSymbol(int type, const char* name) {
	auto engine = MirvPanorama_GetUIEngine();
	auto slot = AFXADDR_GET(cs2_client_CUIEngine_FindSymbol_vtable_idx);
	if (!engine || !*engine || slot == AFXADDR_INVALID) return -1;

	typedef short (__fastcall *FindSymbol_t)(void*, int, const char*);
	auto findSymbol = (FindSymbol_t)(*(void***)(*engine))[slot];
	return findSymbol(*engine, type, name);
}

bool hasCssClass(u_char* panel, short classSym) {
	if (!panel || -1 == classSym) return false;

	const auto& classes = *(const SOURCESDK::CS2::CUtlVector<short>*)(panel + AFXADDR_GET(cs2_client_CUIPanel_m_vecClasses_offset));
	int count = classes.Count();
	if (count <= 0 || !classes.Base()) return false;

	for (int i = 0; i < count; ++i) {
		if (classes[i] == classSym) return true;
	}
	return false;
}

bool panelMatchesFilter(u_char* panel, const char* id, const char* className, const std::vector<short>& cssClassSyms) {
	if (nullptr != id) {
		const auto panelId = *(char**)(panel + CS2::PanoramaUIPanel::panelId);
		if (nullptr == panelId || strcmp(panelId, id) != 0) return false;
	}

	if (nullptr != className) {
		auto panel2D = *(CPanel2D**)(panel + AFXADDR_GET(cs2_client_CUIPanel_m_pClientPanel_offset));
		auto panelClassName = panel2D ? panel2D->getClassName() : nullptr;
		if (nullptr == panelClassName || strcmp(panelClassName, className) != 0) return false;
	}

	for (short sym : cssClassSyms) {
		if (!hasCssClass(panel, sym)) return false;
	}

	return true;
}

void findPanelsRecursive(u_char* panel, const char* id, const char* className, const std::vector<short>& cssClassSyms, std::vector<u_char*>& res) {
	if (nullptr == panel) return;

	if (panelMatchesFilter(panel, id, className, cssClassSyms)) {
		res.emplace_back(panel);
	}

	const auto childrenAddr = panel + CS2::PanoramaUIPanel::children;
	auto childrenCount = *(int*)childrenAddr;
	if (0 >= childrenCount || nullptr == ((u_char***)childrenAddr)[1]) return;

	for (int i = 0; i < childrenCount; ++i) {
		findPanelsRecursive(((u_char***)childrenAddr)[1][i], id, className, cssClassSyms, res);
	}
}

std::vector<u_char*> FindPanels(u_char* rootPanel, const char* id, const char* className, const std::vector<std::string>& cssClasses) {
	std::vector<u_char*> res;
	if (!rootPanel) return res;

	std::vector<short> cssClassSyms;
	for (const auto& cls : cssClasses) {
		short sym = FindSymbol(0, cls.c_str());
		if (-1 == sym) return res;
		cssClassSyms.emplace_back(sym);
	}

	findPanelsRecursive(rootPanel, id, className, cssClassSyms, res);
	return res;
}

struct Style_Console {
	std::string name;
	std::string value;
};

void applyStyleProperty_Console(advancedfx::ICommandArgs * args) {
	int argc = args->ArgC();

	std::string panelId = "";
	std::string panelClassName = "";
	std::vector<std::string> panelCssClasses;

	std::vector<Style_Console> styles;

	bool resetAll = false;
	std::vector<std::string> resetStyles;

	for (int i = 1; i < argc; ++i)
	{
		const char * argI = args->ArgV(i);
		if (0 == _stricmp(argI, "reset"))
		{
			resetAll = true;
		}
		else if (StringIBeginsWith(argI, "reset="))
		{
			std::string list = argI + strlen("reset=");
			size_t start = 0;
			while (start <= list.size()) {
				size_t end = list.find(',', start);
				if (end == std::string::npos) end = list.size();
				if (end > start) resetStyles.emplace_back(list.substr(start, end - start));
				start = end + 1;
			}
		}
		else if (StringIBeginsWith(argI, "panelId="))
		{
			if (panelId.empty()) panelId = argI + strlen("panelId=");
		}
		else if (StringIBeginsWith(argI, "panelClassName="))
		{
			if (panelClassName.empty()) panelClassName = argI + strlen("panelClassName=");
		}
		else if (StringIBeginsWith(argI, "panelCssClass="))
		{
			std::string list = argI + strlen("panelCssClass=");
			size_t start = 0;
			while (start <= list.size()) {
				size_t end = list.find(',', start);
				if (end == std::string::npos) end = list.size();
				if (end > start) panelCssClasses.emplace_back(list.substr(start, end - start));
				start = end + 1;
			}
		}
		else if (const char * value = strchr(argI, '='))
		{
			styles.emplace_back(Style_Console{std::string(argI, value), value + 1});
		}
		else
		{
			advancedfx::Warning("Expected <property>=<value>, got: %s\n", argI);
			return;
		}
	}

	if (panelId.empty() && panelClassName.empty() && panelCssClasses.empty()) {
		advancedfx::Warning("panelId / panelClassName / panelCssClass cannot be empty.\n");
		return;
	}

	if (styles.empty() && !resetAll && resetStyles.empty()) {
		advancedfx::Warning("Did not match any style property.\n");
		return;
	}

	auto parentPanel = GetHudPanel();
	if (!parentPanel) {
		advancedfx::Warning("Root panel is 0\n");
		return;
	}

	auto targetPanels = FindPanels(
		parentPanel,
		panelId.empty() ? nullptr : panelId.c_str(),
		panelClassName.empty() ? nullptr : panelClassName.c_str(),
		panelCssClasses
	);

	if (targetPanels.empty()) {
		advancedfx::Warning("Could not find matching panel.\n");
		return;
	}

	if (resetAll) {
		for (auto panel : targetPanels) {
			((CUIPanel*)panel)->clearAllStyles();
		}
	}

	for (auto & name : resetStyles) {
		for (auto panel : targetPanels) {
			if (!((CUIPanel*)panel)->clearStyle(name.c_str())) break;
		}
	}

	for (auto & style : styles) {
		for (auto panel : targetPanels) {
			if (!((CUIPanel*)panel)->setStyle(style.name.c_str(), style.value.c_str())) break;
		}
	}
}

} // namespace

CON_COMMAND(mirv_panorama, "")
{
	const auto arg0 = args->ArgV(0);
	int argc = args->ArgC();

	if (2 <= argc)
	{
		const char * arg1 = args->ArgV(1);

		if (0 == _stricmp("panelStyle", arg1)) {
			if (3 <= argc) {
				advancedfx::CSubCommandArgs subArgs(args, 2);
				applyStyleProperty_Console(&subArgs);
			} else {
				advancedfx::Message(
					"%s %s <option> <option>\n"
					"Where <option> at least 2 arguments are required: panelId or className or cssClass and property to set.\n"
					"%s %s:\n"
					"\tpanelId=<str>\n"
					"\tpanelClassName=<str>\n"
					"\tpanelCssClass=<str>\n"
					"\t<property>=<value> - Any Panorama CSS property, value as in a .css files. Quote it if it contains spaces.\n"
					"\treset - Remove all styles set from code.\n"
					"\treset=<property> | <property1>,<property2>... - Remove only the listed styles set from code.\n"
					"Resets are applied before setting new values.\n"
					"Examples:\n"
					"%s %s panelId=trueview_row opacity=0 background-color=blue\n"
					"%s %s panelId=trueview_row reset=opacity // Reset only opacity\n"
					"%s %s panelId=trueview_row reset opacity=0 // Reset all and set opacity\n"
					"%s %s panelClassName=HudPerfStatsBasics opacity=0\n"
					"%s %s panelClassName=CSGOHudHintText panelCssClass=low-priority \"border=2px solid red\"\n"
					"Warning: if matching by className or cssClass the style would be applied to all instances.\n"
					, arg0, arg1
					, arg0, arg1
					, arg0, arg1
					, arg0, arg1
					, arg0, arg1
					, arg0, arg1
					, arg0, arg1
				);
			}
			return;
		}
		else if (0 == _stricmp("help", arg1)) {
			if (3 <= argc) {
				const char * arg2 = args->ArgV(2);
				if (0 == _stricmp("styles", arg2)) {
					helpStyles_Console(4 <= argc ? args->ArgV(3) : nullptr);
					return;
				}
			}
			advancedfx::Message(
				"%s help styles - List available panorama style properties.\n"
				"%s help styles <property> - Print description for a specific style property.\n"
				, arg0, arg0
			);
			return;
		}
	}

	advancedfx::Message(
		"%s panelStyle [...] - Set or reset style for specific panorama panel.\n"
		"%s help [...] - Print help.\n"
		, arg0
		, arg0
	);
}
