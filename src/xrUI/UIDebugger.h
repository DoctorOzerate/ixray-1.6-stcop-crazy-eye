#pragma once

#ifdef DEBUG_DRAW

class CUIWindow;

// In-game UI inspector/editor drawn with ImGui over the engine UI.
// Enabled with the ui_dbg_ui console variable (EditorUI::UI_General).
namespace UIDebugger
{
	// Called once per ImGui frame from the "UIDEBUG" subscription.
	void Render();

	// True while the UI Debugger is enabled.
	bool IsEnabled();

	// Hooks filled by CUIWindow / CUIXmlInit: draw order and XML origin of widgets.
	bool HideTexture(CUIWindow* window);
	void OnWindowCreated(CUIWindow* Window);
	void OnWindowDrawn(CUIWindow* Window);
	void OnWindowDestroyed(CUIWindow* Window);
	// XmlNodePath is an absolute structural path ("root[0]/static[2]") captured from the
	// loaded (merged) XML document. XmlX/XmlY/XmlWidth/XmlHeight are the raw attribute
	// values at load time and are used to verify the node before quick-save writes to it.
	void SetWindowSource(CUIWindow* Window, const char* XmlFile, const char* XmlPath, const char* XmlNodePath,
		float XmlX, float XmlY, float XmlWidth, float XmlHeight);
}

#endif
