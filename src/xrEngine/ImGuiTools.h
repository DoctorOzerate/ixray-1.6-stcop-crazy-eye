#pragma once
#include "ExportDefines.h"

// Built-in Dear ImGui utility windows and options exposed from the engine developer menu:
// Demo, Metrics/Debugger, Style Editor, ID Stack Tool, Debug Log, About, performance overlay,
// themes, UI scale, and imgui.ini layout operations.
// Engine-wide switch for the red DEBUG_DRAW stat labels drawn over the game (CLevel::OnRender).
// Toggled from ImGui -> "Show red debug labels"; hidden by default.
extern ENGINE_API bool g_ui_show_red_debug_text;

namespace ImGuiTools
{
	void Register();
	void DrawMenu();
	void Render();
}
