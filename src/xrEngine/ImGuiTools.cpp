#include "stdafx.h"
#include "ImGuiLanguage.h"
#include "ImGuiTools.h"
#include "ImGuiManager.h"

#include <imgui.h>
#include <imgui_internal.h>
#include <imgui_user.h>

#include "ImGuiLanguage.inl"
ENGINE_API bool g_ui_show_red_debug_text = false;

namespace
{
	bool ShowDemo = false;
	bool ShowMetrics = false;
	bool ShowStyleEditor = false;
	bool ShowIDStack = false;
	bool ShowDebugLog = false;
	bool ShowAbout = false;
	bool ShowPerformance = false;

	int ThemeIndex = 0;
	float FontScale = 1.0f;

	void ApplyTheme(int Index)
	{
		ThemeIndex = Index;

		if (Index == 1)
		{
			XRay::ImGui::MakeRedTheme();
		}
		else if (Index == 2)
		{
			ImGui::StyleColorsDark();
		}
		else if (Index == 3)
		{
			ImGui::StyleColorsLight();
		}
		else
		{
			XRay::ImGui::MakeEditorTheme();
		}

		ImGui::GetStyle().FontScaleMain = FontScale;
	}

	void ApplyFontScale(float Scale)
	{
		FontScale = Scale;
		ImGui::GetStyle().FontScaleMain = Scale;
	}
}

void ImGuiTools::DrawMenu()
{
	DrawEditorLanguage();
	if (!ImGui::BeginMenu("ImGui"))
	{
		return;
	}

	ImGui::TextDisabled("Dear ImGui %s", IMGUI_VERSION);

	ImGui::MenuItem(DevText("Demo window"), nullptr, &ShowDemo);
	ImGui::MenuItem(DevText("Metrics / Debugger"), nullptr, &ShowMetrics);
	ImGui::MenuItem(DevText("Style Editor"), nullptr, &ShowStyleEditor);
	ImGui::MenuItem(DevText("ID Stack Tool"), nullptr, &ShowIDStack);
	ImGui::MenuItem(DevText("Debug Log"), nullptr, &ShowDebugLog);
	ImGui::MenuItem(DevText("About ImGui"), nullptr, &ShowAbout);

	ImGui::Separator();

	ImGui::MenuItem(DevText("Performance overlay"), nullptr, &ShowPerformance);

	ImGui::MenuItem(DevText("Show red debug text (errors, alerts, stats, animations)"), nullptr, &g_ui_show_red_debug_text);
	ImGui::SetItemTooltip("Red debug overlays: log errors like '! attempt to use non-existent INFOPORTION', perf alerts, Client/Server stats and MSTATE animation info. Off by default.");

	if (ImGui::BeginMenu(DevText("Theme")))
	{
		if (ImGui::MenuItem(DevText("Editor (default)"), nullptr, ThemeIndex == 0))
		{
			ApplyTheme(0);
		}

		if (ImGui::MenuItem(DevText("Red"), nullptr, ThemeIndex == 1))
		{
			ApplyTheme(1);
		}

		if (ImGui::MenuItem(DevText("ImGui Dark"), nullptr, ThemeIndex == 2))
		{
			ApplyTheme(2);
		}

		if (ImGui::MenuItem(DevText("ImGui Light"), nullptr, ThemeIndex == 3))
		{
			ApplyTheme(3);
		}

		ImGui::EndMenu();
	}

	float NewScale = FontScale;

	if (ImGui::SliderFloat(DevText("UI scale"), &NewScale, 0.75f, 2.0f, "%.2f"))
	{
		ApplyFontScale(NewScale);
	}

	if (ImGui::MenuItem(DevText("Reset UI scale"), nullptr, false, !fsimilar(FontScale, 1.0f)))
	{
		ApplyFontScale(1.0f);
	}

	ImGuiIO& IO = ImGui::GetIO();

	bool KeyboardNav = (IO.ConfigFlags & ImGuiConfigFlags_NavEnableKeyboard) != 0;
	if (ImGui::MenuItem(DevText("Keyboard navigation"), nullptr, &KeyboardNav))
	{
		if (KeyboardNav)
		{
			IO.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
		}
		else
		{
			IO.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;
		}
	}

	bool Docking = (IO.ConfigFlags & ImGuiConfigFlags_DockingEnable) != 0;
	if (ImGui::MenuItem(DevText("Docking"), nullptr, &Docking))
	{
		if (Docking)
		{
			IO.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
		}
		else
		{
			IO.ConfigFlags &= ~ImGuiConfigFlags_DockingEnable;
		}
	}

	ImGui::Separator();

	if (ImGui::MenuItem(DevText("Save layout (imgui.ini)")))
	{
		ImGui::SaveIniSettingsToDisk(IO.IniFilename);
	}

	if (ImGui::MenuItem(DevText("Reload layout")))
	{
		ImGui::LoadIniSettingsFromDisk(IO.IniFilename);
	}

	if (ImGui::MenuItem(DevText("Reset layout")))
	{
		ImGui::LoadIniSettingsFromMemory("", 0);
	}

	ImGui::TextDisabled("Ini: %s", IO.IniFilename != nullptr ? IO.IniFilename : "(none)");

	ImGui::EndMenu();
}

void ImGuiTools::Render()
{
	if (ShowDemo)
	{
		ImGui::ShowDemoWindow(&ShowDemo);
	}

	if (ShowMetrics)
	{
		ImGui::ShowMetricsWindow(&ShowMetrics);
	}

	if (ShowIDStack)
	{
		ImGui::ShowIDStackToolWindow(&ShowIDStack);
	}

	if (ShowDebugLog)
	{
		ImGui::ShowDebugLogWindow(&ShowDebugLog);
	}

	if (ShowAbout)
	{
		ImGui::ShowAboutWindow(&ShowAbout);
	}

	if (ShowStyleEditor)
	{
		ImGui::SetNextWindowSize(ImVec2(520.0f, 640.0f), ImGuiCond_FirstUseEver);

		if (ImGui::Begin("ImGui Style Editor", &ShowStyleEditor))
		{
			ImGui::ShowStyleEditor();
		}

		ImGui::End();
	}

	if (ShowPerformance)
	{
		if (ImGui::Begin("ImGui performance", &ShowPerformance))
		{
			ImGuiIO& IO = ImGui::GetIO();
			ImGuiContext& Context = *ImGui::GetCurrentContext();
			const ImDrawData* DrawData = ImGui::GetDrawData();

			ImGui::Text("FPS: %.1f   (%.2f ms)", IO.Framerate, IO.Framerate > 0.0f ? 1000.0f / IO.Framerate : 0.0f);
			ImGui::Text("Display: %.0f x %.0f", IO.DisplaySize.x, IO.DisplaySize.y);

			if (DrawData != nullptr)
			{
				ImGui::Text("Draw lists: %d   vertices: %d   indices: %d", DrawData->CmdListsCount, DrawData->TotalVtxCount, DrawData->TotalIdxCount);
			}

			ImGui::Text("Windows: %d   Fonts: %d", Context.Windows.Size, IO.Fonts->Fonts.Size);
			ImGui::Text("Mouse: %.0f, %.0f   Cursor: %s", IO.MousePos.x, IO.MousePos.y, IO.MouseDrawCursor ? "software" : "os");
			ImGui::Text("Nav: %s   Docking: %s   Capture mouse: %s   keyboard: %s",
				(IO.ConfigFlags & ImGuiConfigFlags_NavEnableKeyboard) ? "on" : "off",
				(IO.ConfigFlags & ImGuiConfigFlags_DockingEnable) ? "on" : "off",
				IO.WantCaptureMouse ? "yes" : "no",
				IO.WantCaptureKeyboard ? "yes" : "no");
		}

		ImGui::End();
	}
}

void ImGuiTools::Register()
{
	CImGuiManager::Instance().Subscribe("ImGuiTools", CImGuiManager::ERenderPriority::eLow, []()
	{
		ImGuiTools::Render();
	});
}
