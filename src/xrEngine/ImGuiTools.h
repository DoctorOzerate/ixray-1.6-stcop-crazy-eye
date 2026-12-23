#pragma once

// Built-in Dear ImGui utility windows and options exposed from the engine developer menu:
// Demo, Metrics/Debugger, Style Editor, ID Stack Tool, Debug Log, About, performance overlay,
// themes, UI scale, and imgui.ini layout operations.
namespace ImGuiTools
{
	void Register();
	void DrawMenu();
	void Render();
}
