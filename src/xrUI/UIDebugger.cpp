#include "stdafx.h"
#include "../xrEngine/ImGuiLanguage.h"
#include "../xrCore/DebuggerSearch.h"
#include "UIDebugger.h"
#include "../xrCore/FullCommandLine.h"
#include "ui_base.h"
#include "Widgets/UIWindow.h"
#include "Widgets/UIStatic.h"
#include "Widgets/UI3tButton.h"
#include "Widgets/UILines.h"
#include "Widgets/UIProgressBar.h"
#include "Widgets/UITrackBar.h"
#include "Widgets/UICheckButton.h"
#include "Widgets/UIComboBox.h"
#include "Widgets/UICustomEdit.h"
#include "Widgets/UITabControl.h"
#include "Widgets/UITabButton.h"
#include "Widgets/UIScrollView.h"
#include "Widgets/UIListWnd.h"
#include "Widgets/UIFrameLineWnd.h"
#include "Widgets/UIFrameWindow.h"
#include "UITextureMaster.h"
#include "UIXmlInit.h"
#include "xrUIXmlParser.h"
#include "../xrEngine/GameFont.h"
#include "../xrEngine/FontManager.h"
#include "../xrEngine/ImGuiManager.h"
#include "../xrEngine/XR_IOConsole.h"

#include <imgui_internal.h>
#include <algorithm>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <typeinfo>

#ifdef DEBUG_DRAW

namespace
{
	constexpr size_t UndoLimit = 128;

	constexpr int HandleNone = 0;
	constexpr int HandleLeft = 1;
	constexpr int HandleRight = 2;
	constexpr int HandleTop = 4;
	constexpr int HandleBottom = 8;
	constexpr float HandleHitRadius = 8.0f;

	struct SWidgetState
	{
		Fvector2 Pos = {};
		Fvector2 Size = {};
		bool Visible = true;
		bool Enabled = true;
		bool Valid = false;
	};

	struct SWidgetSource
	{
		shared_str XmlFile;
		shared_str XmlPath;
		// Absolute structural path in the loaded document ("root[0]/static[2]") and the raw
		// geometry attributes used by Quick save to find and verify the node in the file.
		xr_string XmlNodePath;
		float XmlX = 0.0f;
		float XmlY = 0.0f;
		float XmlWidth = 0.0f;
		float XmlHeight = 0.0f;
	};

	struct SUndoStep
	{
		CUIWindow* Window = nullptr;
		SWidgetState Before;
		SWidgetState After;
		xr_string Action;
	};

	// One committed edit shown in the History window and appended to ui_debugger_history.txt.
	// Text fields are copied so the entry stays readable after ui_reload / widget destruction.
	struct SHistoryEntry
	{
		u32 Seq = 0;
		xr_string Timestamp;
		xr_string Action;
		xr_string WidgetLabel;
		xr_string WidgetType;
		xr_string NodePath;
		xr_string XmlFile;
		xr_string Summary;
		CUIWindow* Window = nullptr;
		SWidgetState Before;
		SWidgetState After;
		bool HasState = false;
	};

	struct SDebuggerState
	{
		CUIWindow* Selected = nullptr;
		CUIWindow* Hovered = nullptr;
		CUIWindow* ContextMenuWindow = nullptr;
		bool ContextMenuRequest = false;

		// Canvas drag / resize.
		CUIWindow* DragWindow = nullptr;
		int DragHandle = HandleNone;
		ImVec2 DragMouseStart = {};
		SWidgetState DragBefore;

		// Inspector numeric edit in progress.
		CUIWindow* EditWindow = nullptr;
		SWidgetState EditBefore;
		xr_string EditAction;

		xr_vector<SUndoStep> Undo;
		xr_vector<SUndoStep> Redo;

		xr_map<CUIWindow*, SWidgetState> Initial;
		xr_map<CUIWindow*, SWidgetSource> Sources;

		// Widgets in draw order as collected since the previous ImGui frame.
		xr_vector<CUIWindow*> Drawn;
		xr_hash_set<CUIWindow*> DrawnSet;
        xr_hash_set<CUIWindow*> TemporaryChildren;
        CUIWindow* PendingDetach=nullptr;
		xr_vector<CUIWindow*> NextDrawn;

		// Periodic snapshot of all live windows (used for the hidden/undrawn tree view).
		xr_vector<CUIWindow*> Alive;
		xr_hash_set<CUIWindow*> AliveSet;
		u32 AliveStamp = 0;

		char Filter[128] = {};
		bool HideAllTextures = false;
        xr_map<CUIWindow*,bool> HiddenTextures;
        bool ShowAllBounds = false;
		bool ShowLabels = false;
		bool ShowUndrawn = false;
		bool ShowInternalParts = false;
		bool SnapToGrid = false;
		float GridSize = 8.0f;

		// Display forest of the widget tree: nearest displayed ancestor -> children in draw order.
		xr_map<CUIWindow*, xr_vector<CUIWindow*>> TreeChildren;
		xr_vector<CUIWindow*> TreeRoots;

		bool RectClipboardValid = false;
		Fvector2 RectClipboardPos = {};
		Fvector2 RectClipboardSize = {};

		// Texture color override: some widgets (map spots) recompute their color every frame.
		CUIWindow* PinnedColorWindow = nullptr;
		u32 PinnedTextureColor = 0;

		// Texture picker (names and groups from ui\textures_descr).
		xr_vector<shared_str> TextureNames;
		xr_vector<shared_str> TextureGroups;
		bool TextureListsLoaded = false;
		int TextureGroup = -1;
		char TextureFilter[128] = {};
		// Composite widgets build their textures from a base name + part suffixes
		// (CUIFrameLineWnd: _b/_back/_e, CUIFrameWindow: _back/_l/_r/_t/_b/_lt/_rb/_rt/_lb).
		xr_vector<shared_str> FrameLineBaseNames;
		bool FrameLineBaseNamesLoaded = false;
		xr_vector<shared_str> FrameWindowBaseNames;
		bool FrameWindowBaseNamesLoaded = false;

		// Style clipboard (colors / alignment / stretch of a CUIStatic).
		bool StyleClipboardValid = false;
		u32 StyleTextColor = 0;
		u32 StyleTextureColor = 0;
		bool StyleStretch = false;
		int StyleTextAlign = 0;
		int StyleVAlign = 0;

		bool RevealSelected = false;
		bool ShowAncestorBounds = false;

		// Solo mode: hides every other root subtree until toggled off or UI reloaded.
		bool SoloActive = false;
		xr_vector<CUIWindow*> SoloHidden;

		// Tree helpers: +1 = expand all nodes this frame, -1 = collapse all.
		int TreeExpandRequest = 0;
		bool OnlyEdited = false;
		bool ShowChanges = false;
		bool ShowHistory = false;
		xr_vector<SHistoryEntry> ChangeHistory;
		u32 NextHistorySeq = 1;
		int SelectedHistorySeq = 0;
		xr_vector<xr_string> SavedHistoryLines;
		bool SavedHistoryLoaded = false;

		// Type filter (index in TypeNames, -1 = all types).
		xr_vector<xr_string> TypeNames;
		int TypeFilter = -1;

		// Magnet snapping to sibling edges/centers while moving.
		bool SnapToSiblings = false;

		// Overlay alpha / UI hints.
		float BoundsAlpha = 70.0f;
		bool HideHints = false;

		// Arrow-key nudge step.
		float NudgeStep = 0.5f;

		// Selection history (Back / Forward).
		CUIWindow* LastSelected = nullptr;
		xr_vector<CUIWindow*> HistoryBack;
		xr_vector<CUIWindow*> HistoryForward;

		// Clipboard for position / size separately.
		bool PosClipboardValid = false;
		Fvector2 PosClipboard = {};
		bool SizeClipboardValid = false;
		Fvector2 SizeClipboard = {};

		// Last texture applied from the picker (for Next/Prev texture).
		shared_str LastTextureName;

		// Set by Window -> Undock; next frame restores a floating default rect.
		bool UndockResetPending = false;

		// Re-select widget by its node path after Reload UI.
		shared_str ReselectNode;
		int ReselectTries = 0;

		u32 FrameCounter = 0;
		double StatusUntil = 0.0;
		char Status[256] = {};
	};

	SDebuggerState& State()
	{
		// Intentionally leaked: CUIWindow destructors may run during shutdown.
		static SDebuggerState* Instance = new SDebuggerState();
		return *Instance;
	}

	void GoSelectionBack();
	void GoSelectionForward();
	void QuickSaveChangedXml();
	void DrawChangesWindow();
	void DrawHistoryWindow();
	void DrawWidgetContextMenu(CUIWindow* Window);
	xr_string WindowLabel(CUIWindow* Window);
	const char* TypeName(CUIWindow* Window);

	bool IsAlive(CUIWindow* Window)
	{
		return Window != nullptr && CUIWindow::IsAliveWindow(Window);
	}

	// xr_strcpy(char[N], src) is strncpy_s(..., N) which raises the invalid
	// parameter handler when src is longer than N. Truncate instead.
	void CopyTextSafe(char* Destination, size_t DestinationSize, const char* Source)
	{
		if (Destination == nullptr || DestinationSize == 0)
		{
			return;
		}

		strncpy_s(Destination, DestinationSize, Source != nullptr ? Source : "", _TRUNCATE);
	}

	SWidgetState CaptureState(CUIWindow* Window)
	{
		SWidgetState Result;

		if (Window != nullptr)
		{
			Result.Pos = Window->GetWndPos();
			Result.Size = Window->GetWndSize();
			Result.Visible = Window->IsShown();
			Result.Enabled = Window->IsEnabled();
			Result.Valid = true;
		}

		return Result;
	}

	bool SameState(const SWidgetState& A, const SWidgetState& B)
	{
		return fabsf(A.Pos.x - B.Pos.x) < 0.01f && fabsf(A.Pos.y - B.Pos.y) < 0.01f &&
			fabsf(A.Size.x - B.Size.x) < 0.01f && fabsf(A.Size.y - B.Size.y) < 0.01f &&
			A.Visible == B.Visible && A.Enabled == B.Enabled;
	}

	void ApplyState(CUIWindow* Window, const SWidgetState& NewState)
	{
		Window->SetWndPos(NewState.Pos);
		Window->SetWndSize(NewState.Size);
		Window->SetVisible(NewState.Visible);
		Window->Enable(NewState.Enabled);
	}

	void SetStatus(const char* Text)
	{
		SDebuggerState& S = State();
		CopyTextSafe(S.Status, sizeof(S.Status), Text);
		S.StatusUntil = ImGui::GetTime() + 4.0;
	}

	void ClearLayoutPointers();
	void ResetAfterReload()
	{
		ClearLayoutPointers();
		State().HiddenTextures.clear();
		State().HideAllTextures=false;
		// ui_reload invalidates XML caches and recreates HUD windows: every widget pointer
		// kept in the debugger state may be dangling after this call.
		SDebuggerState& S = State();

		S.Selected = nullptr;
		S.Hovered = nullptr;
		S.DragWindow = nullptr;
		S.DragHandle = HandleNone;
		S.EditWindow = nullptr;
		S.PinnedColorWindow = nullptr;
		S.Drawn.clear();
		S.DrawnSet.clear();
		S.NextDrawn.clear();
		S.Undo.clear();
		S.Redo.clear();
		S.TextureListsLoaded = false;
		S.TextureNames.clear();
		S.TextureGroups.clear();
		S.TextureGroup = -1;
		S.FrameLineBaseNames.clear();
		S.FrameLineBaseNamesLoaded = false;
		S.FrameWindowBaseNames.clear();
		S.FrameWindowBaseNamesLoaded = false;
		S.SoloActive = false;
		S.SoloHidden.clear();
		S.Alive.clear();
		S.AliveSet.clear();
		S.AliveStamp = 0;
		S.TypeNames.clear();
		S.TypeFilter = -1;
		S.HistoryBack.clear();
		S.HistoryForward.clear();
		S.LastSelected = nullptr;
		S.LastTextureName = nullptr;
		S.ContextMenuWindow = nullptr;
		S.ContextMenuRequest = false;
		S.TreeChildren.clear();
		S.TreeRoots.clear();
		S.EditAction.clear();
		S.SavedHistoryLoaded = false;

		// The journal survives ui_reload as text; live widget pointers are detached so stale
		// addresses can never be reused for Select / Restore before.
		for (SHistoryEntry& Entry : S.ChangeHistory)
		{
			Entry.Window = nullptr;
		}
	}

	void ReloadUI()
	{
		SDebuggerState& S = State();
		shared_str Reselect;

		if (S.Selected != nullptr && IsAlive(S.Selected))
		{
			Reselect = S.Selected->WindowNodeName();
		}

		Console->Execute("ui_reload");
		ResetAfterReload();
		S.ReselectNode = Reselect;
		S.ReselectTries = 0;
	}

	void CopyToClipboard(const char* Text, const char* What)
	{
		ImGui::SetClipboardText(Text != nullptr ? Text : "");

		char Buf[160];
		xr_sprintf(Buf, "Copied: %s", What != nullptr ? What : "text");
		SetStatus(Buf);
	}

	void MakeTimestamp(char* Out, size_t OutSize)
	{
		const std::time_t Now = std::time(nullptr);
		std::tm Local{};
		localtime_s(&Local, &Now);
		std::strftime(Out, OutSize, "%Y-%m-%d %H:%M:%S", &Local);
	}

	xr_string DescribeStateChange(const SWidgetState& Before, const SWidgetState& After)
	{
		xr_string Text;
		char Buf[96];

		auto Append = [&Text, &Buf](float OldValue, float NewValue, const char* Name)
		{
			if (fabsf(OldValue - NewValue) <= 0.01f)
				return;
			xr_sprintf(Buf, sizeof(Buf), "%s %.2f -> %.2f", Name, OldValue, NewValue);
			if (!Text.empty())
				Text += "; ";
			Text += Buf;
		};

		Append(Before.Pos.x, After.Pos.x, "x");
		Append(Before.Pos.y, After.Pos.y, "y");
		Append(Before.Size.x, After.Size.x, "width");
		Append(Before.Size.y, After.Size.y, "height");

		if (Before.Visible != After.Visible)
		{
			if (!Text.empty())
				Text += "; ";
			Text += After.Visible ? "visible off -> on" : "visible on -> off";
		}

		if (Before.Enabled != After.Enabled)
		{
			if (!Text.empty())
				Text += "; ";
			Text += After.Enabled ? "enabled off -> on" : "enabled on -> off";
		}

		return Text.empty() ? xr_string("(no state difference)") : Text;
	}

	xr_string InferEditAction(const SWidgetState& Before, const SWidgetState& After)
	{
		const bool bMoved = fabsf(Before.Pos.x - After.Pos.x) > 0.01f || fabsf(Before.Pos.y - After.Pos.y) > 0.01f;
		const bool bResized = fabsf(Before.Size.x - After.Size.x) > 0.01f || fabsf(Before.Size.y - After.Size.y) > 0.01f;
		const bool bVisible = Before.Visible != After.Visible;
		const bool bEnabled = Before.Enabled != After.Enabled;

		if (bMoved && !bResized && !bVisible && !bEnabled)
			return xr_string("Move");
		if (bResized && !bMoved && !bVisible && !bEnabled)
			return xr_string("Resize");
		if (bVisible && !bMoved && !bResized && !bEnabled)
			return xr_string("Toggle visibility");
		if (bEnabled && !bMoved && !bResized && !bVisible)
			return xr_string("Toggle enabled");
		return xr_string("Edit widget");
	}

	xr_string HistoryLogPath()
	{
		string_path Path{};
		FS.update_path(Path, "$app_data_root$", "ui_debugger_history.txt");
		return xr_string(Path);
	}

	void AppendHistoryLineToFile(const xr_string& Line)
	{
		const xr_string Path = HistoryLogPath();
		std::ifstream Probe(Path.c_str(), std::ios::binary);
		bool bEmpty = true;

		if (Probe.good())
		{
			Probe.seekg(0, std::ios::end);
			bEmpty = static_cast<std::streamoff>(Probe.tellg()) <= 0;
		}

		Probe.close();
		std::ofstream Out(Path.c_str(), std::ios::binary | std::ios::app);
		if (!Out)
			return;

		if (bEmpty)
		{
			Out << "UI Debugger change history\r\n";
			Out << "Format: #seq | date time | action | widget (type) | changes | node | xml\r\n";
			Out << "--------------------------------------------------------------------------------\r\n";
		}

		Out << Line.c_str() << "\r\n";
	}

	void LoadSavedHistoryFile()
	{
		SDebuggerState& S = State();
		S.SavedHistoryLines.clear();
		S.SavedHistoryLoaded = true;

		const xr_string Path = HistoryLogPath();
		std::ifstream In(Path.c_str(), std::ios::binary);
		if (!In)
			return;

		std::string Raw;
		while (std::getline(In, Raw))
		{
			while (!Raw.empty() && (Raw.back() == '\r' || Raw.back() == '\n'))
				Raw.pop_back();
			if (Raw.empty())
				continue;
			S.SavedHistoryLines.push_back(xr_string(Raw.c_str()));
		}

		constexpr size_t MaxSavedLines = 4000;
		if (S.SavedHistoryLines.size() > MaxSavedLines)
			S.SavedHistoryLines.erase(S.SavedHistoryLines.begin(), S.SavedHistoryLines.begin() + (S.SavedHistoryLines.size() - MaxSavedLines));
	}

	// Journals one committed UI change. Window may be null for global notes (Quick save XML).
	void RecordHistory(CUIWindow* Window, const SWidgetState& Before, const SWidgetState& After, const char* Action, const char* Detail = nullptr)
	{
		SDebuggerState& S = State();
		SHistoryEntry Entry;
		Entry.Seq = S.NextHistorySeq++;

		char Stamp[32] = {};
		MakeTimestamp(Stamp, sizeof(Stamp));
		Entry.Timestamp = Stamp;
		Entry.Action = Action != nullptr ? xr_string(Action) : InferEditAction(Before, After);
		Entry.Before = Before;
		Entry.After = After;

		if (Window != nullptr && IsAlive(Window))
		{
			Entry.Window = Window;
			Entry.HasState = true;
			Entry.WidgetLabel = WindowLabel(Window);
			Entry.WidgetType = TypeName(Window);
			const char* Node = Window->WindowNodeName().c_str();
			if (Node != nullptr)
			{
				Entry.NodePath = Node;
			}
			const auto SourceIt = S.Sources.find(Window);
			if (SourceIt != S.Sources.end())
			{
				if (!SourceIt->second.XmlNodePath.empty())
					Entry.NodePath = SourceIt->second.XmlNodePath;
				const char* XmlFile = SourceIt->second.XmlFile.c_str();
				if (XmlFile != nullptr)
					Entry.XmlFile = XmlFile;
			}
			Entry.Summary = Detail != nullptr ? xr_string(Detail) : DescribeStateChange(Before, After);
		}
		else
		{
			Entry.WidgetLabel = "(global)";
			Entry.WidgetType = "UI Debugger";
			Entry.Summary = Detail != nullptr ? xr_string(Detail) : xr_string("(no widget state)");
		}

		if (Entry.Summary.empty())
			Entry.Summary = "(no state difference)";

		xr_string OneLine = Entry.Summary;
		for (char& Ch : OneLine)
		{
			if (Ch == '\r' || Ch == '\n')
				Ch = ' ';
		}

		char Prefix[32];
		xr_sprintf(Prefix, sizeof(Prefix), "#%u | ", Entry.Seq);
		xr_string Line = Prefix;
		Line += Entry.Timestamp;
		Line += " | ";
		Line += Entry.Action;
		Line += " | ";
		Line += Entry.WidgetLabel;
		Line += " (";
		Line += Entry.WidgetType;
		Line += ") | ";
		Line += OneLine;
		if (!Entry.NodePath.empty())
		{
			Line += " | node=";
			Line += Entry.NodePath;
		}
		if (!Entry.XmlFile.empty())
		{
			Line += " | xml=";
			Line += Entry.XmlFile;
		}
		AppendHistoryLineToFile(Line);

		S.ChangeHistory.push_back(Entry);
		constexpr size_t MaxSessionHistory = 4000;
		if (S.ChangeHistory.size() > MaxSessionHistory)
			S.ChangeHistory.erase(S.ChangeHistory.begin());

		S.SavedHistoryLoaded = false;
	}

	void RecordHistoryNote(const char* Action, const char* Detail)
	{
		SWidgetState Empty;
		RecordHistory(nullptr, Empty, Empty, Action, Detail);
	}

	void PushUndo(CUIWindow* Window, const SWidgetState& Before, const char* Action = nullptr)
	{
		if (Window == nullptr)
		{
			return;
		}

		const SWidgetState After = CaptureState(Window);
		if (SameState(Before, After))
		{
			return;
		}

		SDebuggerState& S = State();
		SUndoStep Step;
		Step.Window = Window;
		Step.Before = Before;
		Step.After = After;
		Step.Action = Action != nullptr ? xr_string(Action) : InferEditAction(Before, After);
		S.Undo.push_back(Step);

		if (S.Undo.size() > UndoLimit)
		{
			S.Undo.erase(S.Undo.begin());
		}

		S.Redo.clear();
		RecordHistory(Window, Before, After, Step.Action.c_str());
	}

	void FinishEdit()
	{
		SDebuggerState& S = State();

		if (S.EditWindow != nullptr)
		{
			const xr_string Action = S.EditAction.empty() ? xr_string("Inspector edit") : S.EditAction;
			PushUndo(S.EditWindow, S.EditBefore, Action.c_str());
			S.EditWindow = nullptr;
			S.EditAction.clear();
		}
	}

	void DoUndo()
	{
		SDebuggerState& S = State();

		while (!S.Undo.empty())
		{
			const SUndoStep Step = S.Undo.back();
			S.Undo.pop_back();

			if (!IsAlive(Step.Window))
			{
				continue;
			}

			const SWidgetState BeforeUndo = CaptureState(Step.Window);
			ApplyState(Step.Window, Step.Before);
			xr_string Action = "Undo: ";
			Action += Step.Action.empty() ? xr_string("Edit widget") : Step.Action;
			RecordHistory(Step.Window, BeforeUndo, Step.Before, Action.c_str());
			S.Redo.push_back(Step);
			break;
		}
	}

	void DoRedo()
	{
		SDebuggerState& S = State();

		while (!S.Redo.empty())
		{
			const SUndoStep Step = S.Redo.back();
			S.Redo.pop_back();

			if (!IsAlive(Step.Window))
			{
				continue;
			}

			const SWidgetState BeforeRedo = CaptureState(Step.Window);
			ApplyState(Step.Window, Step.After);
			xr_string Action = "Redo: ";
			Action += Step.Action.empty() ? xr_string("Edit widget") : Step.Action;
			RecordHistory(Step.Window, BeforeRedo, Step.After, Action.c_str());
			S.Undo.push_back(Step);
			break;
		}
	}

	bool IsGenericNodeName(const char* Node)
	{
		if (Node == nullptr || Node[0] == 0)
		{
			return true;
		}

		static const char* const Generic[] = {
			"button", "static", "text", "auto_static", "btn_static", "item", "window", "caption", "hint", "frame"
		};

		for (const char* Token : Generic)
		{
			if (_stricmp(Node, Token) == 0)
			{
				return true;
			}
		}

		return false;
	}

	// Non-allocating text peek (CUIStatic::GetText() would create CUILines for every empty static).
	xr_string WidgetTextUtf8(CUIWindow* Window, size_t MaxChars = 48)
	{
		CUIStatic* Static = dynamic_cast<CUIStatic*>(Window);
		if (Static == nullptr)
		{
			return xr_string();
		}

		const char* Raw = Static->PeekText();
		if (Raw == nullptr || Raw[0] == 0)
		{
			return xr_string();
		}

		const xr_string Utf8 = Platform::ANSI_TO_UTF8(xr_string(Raw));
		xr_string Clean;
		size_t Count = 0;
		bool LastSpace = true;

		for (size_t i = 0; i < Utf8.size();)
		{
			const unsigned char Ch = static_cast<unsigned char>(Utf8[i]);
			size_t Step = 1;

			if ((Ch & 0x80) != 0)
			{
				if ((Ch & 0xE0) == 0xC0)
					Step = 2;
				else if ((Ch & 0xF0) == 0xE0)
					Step = 3;
				else if ((Ch & 0xF8) == 0xF0)
					Step = 4;
				if (i + Step > Utf8.size())
					Step = 1;
			}

			if (Step == 1 && (Ch < 0x20 || Ch == ' '))
			{
				if (!LastSpace)
				{
					Clean += ' ';
					LastSpace = true;
				}
				++i;
				continue;
			}

			if (Count >= MaxChars)
			{
				while (!Clean.empty() && Clean.back() == ' ')
					Clean.pop_back();
				Clean += "...";
				break;
			}

			Clean.append(Utf8.c_str() + i, Step);
			++Count;
			LastSpace = false;
			i += Step;
		}

		while (!Clean.empty() && Clean.back() == ' ')
			Clean.pop_back();

		return Clean;
	}

	xr_string WindowLabel(CUIWindow* Window)
	{
		if (Window->WindowName().size() != 0)
		{
			return xr_string(Window->WindowName().c_str());
		}

		const char* Node = Window->WindowNodeName().c_str();
		xr_string NodeLeaf;
		if (Node != nullptr && Node[0] != 0)
		{
			const char* Colon = strrchr(Node, ':');
			NodeLeaf = Colon != nullptr ? Colon + 1 : Node;
		}

		const xr_string Text = WidgetTextUtf8(Window);

		if (CUITabButton* Tab = dynamic_cast<CUITabButton*>(Window))
		{
			if (!Text.empty() && Tab->m_btn_id.size() != 0 && xr_strcmp(Text.c_str(), Tab->m_btn_id.c_str()) != 0)
			{
				return Text + " [" + Tab->m_btn_id.c_str() + "]";
			}
			if (!Text.empty())
			{
				return Text;
			}
			if (Tab->m_btn_id.size() != 0)
			{
				return xr_string(Tab->m_btn_id.c_str());
			}
		}

		if (!Text.empty() && (NodeLeaf.empty() || IsGenericNodeName(NodeLeaf.c_str())))
		{
			return Text;
		}
		if (!NodeLeaf.empty())
		{
			return NodeLeaf;
		}
		if (!Text.empty())
		{
			return Text;
		}

		const char* Type = TypeName(Window);
		if (Type != nullptr && strstr(Type, "CUIInteractiveBackground<CUIFrameLineWnd>") != nullptr)
		{
			return xr_string("frame background");
		}
		if (Type != nullptr && strstr(Type, "CUIInteractiveBackground<CUIFrameWindow>") != nullptr)
		{
			return xr_string("frame window background");
		}
		if (Type != nullptr && strstr(Type, "CUI_IB_Static") != nullptr)
		{
			return xr_string("button background");
		}

		return xr_string("service part");
	}

	const char* TypeName(CUIWindow* Window)
	{
		const char* Raw = typeid(*Window).name();

		if (strncmp(Raw, "class ", 6) == 0)
		{
			Raw += 6;
		}
		else if (strncmp(Raw, "struct ", 7) == 0)
		{
			Raw += 7;
		}

		return Raw;
	}

	// CUIInteractiveBackground<...> and derived widgets (CUI_IB_Static, CUITrackBar, ...).
	bool IsInteractiveBackground(CUIWindow* Window)
	{
		return Window != nullptr &&
			(dynamic_cast<CUI_IB_FrameLineWnd*>(Window) != nullptr ||
			 dynamic_cast<CUI_IB_FrameWindow*>(Window) != nullptr ||
			 dynamic_cast<CUI_IB_Static*>(Window) != nullptr);
	}

	// Service parts are unnamed, textless internals of composite widgets: interactive button
	// backgrounds (CUIInteractiveBackground<...>) and the state visuals they draw directly.
	// They are listed only with View -> Show internal / service parts; by default a composite
	// control reads as one tree item (e.g. a PDA tab button instead of button + unnamed frame).
	bool IsInternalPart(CUIWindow* Window)
	{
		if (Window == nullptr)
		{
			return false;
		}
		if (Window->WindowName().size() != 0 || Window->WindowNodeName().size() != 0)
		{
			return false;
		}

		for (CUIWindow* Probe = Window; Probe != nullptr; Probe = Probe->GetParent())
		{
			if (IsInteractiveBackground(Probe))
			{
				return true;
			}
		}

		return false;
	}

	bool IsServicePartHidden(CUIWindow* Window)
	{
		return !State().ShowInternalParts && IsInternalPart(Window);
	}

	bool IsModified(CUIWindow* Window)
	{
		SDebuggerState& S = State();

		const auto It = S.Initial.find(Window);
		if (It == S.Initial.end())
		{
			return false;
		}

		return !SameState(It->second, CaptureState(Window));
	}

	bool MatchesFilter(CUIWindow* Window, const char* Filter)
	{
		if (DebuggerSearch::Contains(WindowLabel(Window).c_str(), Filter))
		{
			return true;
		}

		if (DebuggerSearch::Contains(Window->WindowNodeName().c_str(), Filter))
		{
			return true;
		}

		if (DebuggerSearch::Contains(TypeName(Window), Filter))
		{
			return true;
		}

		SDebuggerState& S = State();
		const auto It = S.Sources.find(Window);

		if (It != S.Sources.end() && DebuggerSearch::Contains(It->second.XmlFile.c_str(), Filter))
		{
			return true;
		}

		if (CUIStatic* Static = dynamic_cast<CUIStatic*>(Window))
		{
			const char* Text = Static->PeekText();

			if (Text && *Text && DebuggerSearch::Contains(Platform::ANSI_TO_UTF8(xr_string(Text)).c_str(), Filter))
			{
				return true;
			}
		}

		return false;
	}

	bool MatchesTypeFilter(CUIWindow* Window)
	{
		SDebuggerState& S = State();

		if (S.TypeFilter < 0 || S.TypeFilter >= int(S.TypeNames.size()))
		{
			return true;
		}

		return xr_strcmp(TypeName(Window), S.TypeNames[S.TypeFilter].c_str()) == 0;
	}

	ImVec4 ColorToVec(u32 Color)
	{
		return ImVec4(
			float((Color >> 16) & 0xFF) / 255.0f,
			float((Color >> 8) & 0xFF) / 255.0f,
			float(Color & 0xFF) / 255.0f,
			float((Color >> 24) & 0xFF) / 255.0f);
	}

	u32 ColorFromVec(const ImVec4& Color)
	{
		return color_argb(
			u32(Color.w * 255.0f + 0.5f),
			u32(Color.x * 255.0f + 0.5f),
			u32(Color.y * 255.0f + 0.5f),
			u32(Color.z * 255.0f + 0.5f));
	}

	void GetScaledRect(CUIWindow* Window, ImVec2& Min, ImVec2& Max)
	{
		Fvector2 AbsPos;
		Window->GetAbsolutePos(AbsPos);

		const Fvector2 Size = Window->GetWndSize();
		const float Zx = ui_core::get_current_zx();
		const float Zy = ui_core::get_current_zy();

		Min = ImVec2(AbsPos.x * Zx, AbsPos.y * Zy);
		Max = ImVec2((AbsPos.x + Size.x) * Zx, (AbsPos.y + Size.y) * Zy);
	}

	CUIWindow* PickWindowAt(const ImVec2& MousePos)
	{
		SDebuggerState& S = State();

		for (auto It = S.Drawn.rbegin(); It != S.Drawn.rend(); ++It)
		{
			CUIWindow* Window = *It;
			if (IsServicePartHidden(Window))
			{
				continue;
			}
			const Fvector2 Size = Window->GetWndSize();

			if (Size.x <= 0.0f || Size.y <= 0.0f)
			{
				continue;
			}

			ImVec2 Min;
			ImVec2 Max;
			GetScaledRect(Window, Min, Max);

			if (MousePos.x >= Min.x && MousePos.x <= Max.x && MousePos.y >= Min.y && MousePos.y <= Max.y)
			{
				return Window;
			}
		}

		return nullptr;
	}

	struct SHandle
	{
		int Mask;
		ImVec2 Pos;
	};

	void GetHandlePositions(const ImVec2& Min, const ImVec2& Max, SHandle Out[8])
	{
		const float Cx = (Min.x + Max.x) * 0.5f;
		const float Cy = (Min.y + Max.y) * 0.5f;

		Out[0] = { HandleLeft | HandleTop, ImVec2(Min.x, Min.y) };
		Out[1] = { HandleTop, ImVec2(Cx, Min.y) };
		Out[2] = { HandleRight | HandleTop, ImVec2(Max.x, Min.y) };
		Out[3] = { HandleRight, ImVec2(Max.x, Cy) };
		Out[4] = { HandleRight | HandleBottom, ImVec2(Max.x, Max.y) };
		Out[5] = { HandleBottom, ImVec2(Cx, Max.y) };
		Out[6] = { HandleLeft | HandleBottom, ImVec2(Min.x, Max.y) };
		Out[7] = { HandleLeft, ImVec2(Min.x, Cy) };
	}

	int HitTestHandles(CUIWindow* Window, const ImVec2& MousePos)
	{
		ImVec2 Min;
		ImVec2 Max;
		GetScaledRect(Window, Min, Max);

		SHandle Handles[8];
		GetHandlePositions(Min, Max, Handles);

		int BestMask = HandleNone;
		float BestDistance = HandleHitRadius * HandleHitRadius;

		for (const SHandle& Handle : Handles)
		{
			const float Dx = MousePos.x - Handle.Pos.x;
			const float Dy = MousePos.y - Handle.Pos.y;
			const float Distance = Dx * Dx + Dy * Dy;

			if (Distance <= BestDistance)
			{
				BestDistance = Distance;
				BestMask = Handle.Mask;
			}
		}

		return BestMask;
	}

	ImGuiMouseCursor HandleCursor(int Handle)
	{
		if (Handle == (HandleLeft | HandleTop) || Handle == (HandleRight | HandleBottom))
		{
			return ImGuiMouseCursor_ResizeNWSE;
		}

		if (Handle == (HandleRight | HandleTop) || Handle == (HandleLeft | HandleBottom))
		{
			return ImGuiMouseCursor_ResizeNESW;
		}

		if (Handle == HandleLeft || Handle == HandleRight)
		{
			return ImGuiMouseCursor_ResizeEW;
		}

		return ImGuiMouseCursor_ResizeNS;
	}

	void StartDrag(CUIWindow* Window, int Handle, const ImVec2& MousePos)
	{
		SDebuggerState& S = State();
		S.DragWindow = Window;
		S.DragHandle = Handle;
		S.DragMouseStart = MousePos;
		S.DragBefore = CaptureState(Window);
	}

#include "Guides.inl"
	void UpdateDrag(const ImVec2& MousePos)
	{
		SDebuggerState& S = State();

		const float Dx = (MousePos.x - S.DragMouseStart.x) / ui_core::get_current_zx();
		const float Dy = (MousePos.y - S.DragMouseStart.y) / ui_core::get_current_zy();

		Fvector2 Pos = S.DragBefore.Pos;
		Fvector2 Size = S.DragBefore.Size;

		if (S.DragHandle == HandleNone)
		{
			Pos.x += Dx;
			Pos.y += Dy;
		}
		else
		{
			if (S.DragHandle & HandleLeft)
			{
				Pos.x += Dx;
				Size.x -= Dx;
			}

			if (S.DragHandle & HandleRight)
			{
				Size.x += Dx;
			}

			if (S.DragHandle & HandleTop)
			{
				Pos.y += Dy;
				Size.y -= Dy;
			}

			if (S.DragHandle & HandleBottom)
			{
				Size.y += Dy;
			}

			if (Size.x < 1.0f)
			{
				if (S.DragHandle & HandleLeft)
				{
					Pos.x = S.DragBefore.Pos.x + S.DragBefore.Size.x - 1.0f;
				}

				Size.x = 1.0f;
			}

			if (Size.y < 1.0f)
			{
				if (S.DragHandle & HandleTop)
				{
					Pos.y = S.DragBefore.Pos.y + S.DragBefore.Size.y - 1.0f;
				}

				Size.y = 1.0f;
			}
		}

        const auto rawPos=Pos, rawSize=Size;
		if (S.SnapToGrid && S.GridSize > 0.01f)
		{
			const float G = S.GridSize;

			if (S.DragHandle == HandleNone)
			{
				Pos.x = floorf(Pos.x / G + 0.5f) * G;
				Pos.y = floorf(Pos.y / G + 0.5f) * G;
			}
			else
			{
				float L = Pos.x;
				float T = Pos.y;
				float R = Pos.x + Size.x;
				float B = Pos.y + Size.y;

				if (S.DragHandle & HandleLeft)
				{
					L = floorf(L / G + 0.5f) * G;
				}

				if (S.DragHandle & HandleRight)
				{
					R = floorf(R / G + 0.5f) * G;
				}

				if (S.DragHandle & HandleTop)
				{
					T = floorf(T / G + 0.5f) * G;
				}

				if (S.DragHandle & HandleBottom)
				{
					B = floorf(B / G + 0.5f) * G;
				}

				Pos.x = L;
				Pos.y = T;
				Size.x = (R - L) < 1.0f ? 1.0f : (R - L);
				Size.y = (B - T) < 1.0f ? 1.0f : (B - T);
			}
		}

		// Magnet snapping to sibling edges / centers while moving.
		if (S.SnapToSiblings && S.DragHandle == HandleNone)
		{
			CUIWindow* Parent = S.DragWindow->GetParent();

			if (Parent != nullptr)
			{
				constexpr float SnapThreshold = 4.0f;
				const float L = Pos.x;
				const float T = Pos.y;
				const float R = Pos.x + Size.x;
				const float B = Pos.y + Size.y;
				const float Cx = (L + R) * 0.5f;
				const float Cy = (T + B) * 0.5f;

				float BestDx = SnapThreshold + 1.0f;
				float BestDy = SnapThreshold + 1.0f;

				for (CUIWindow* Sibling : Parent->GetChildWndList())
				{
					if (Sibling == S.DragWindow || !IsAlive(Sibling) || !Sibling->IsShown())
					{
						continue;
					}

					const Fvector2 SP = Sibling->GetWndPos();
					const Fvector2 SS = Sibling->GetWndSize();

					if (SS.x <= 0.0f || SS.y <= 0.0f)
					{
						continue;
					}

					const float SL = SP.x;
					const float SR = SP.x + SS.x;
					const float SCx = (SL + SR) * 0.5f;
					const float ST = SP.y;
					const float SB = SP.y + SS.y;
					const float SCy = (ST + SB) * 0.5f;

					const float Dx[3] = { SL - L, SR - R, SCx - Cx };
					const float Dy[3] = { ST - T, SB - B, SCy - Cy };

					for (int i = 0; i < 3; ++i)
					{
						if (fabsf(Dx[i]) < fabsf(BestDx))
						{
							BestDx = Dx[i];
						}

						if (fabsf(Dy[i]) < fabsf(BestDy))
						{
							BestDy = Dy[i];
						}
					}
				}

				if (fabsf(BestDx) <= SnapThreshold)
				{
					Pos.x += BestDx;
				}

				if (fabsf(BestDy) <= SnapThreshold)
				{
					Pos.y += BestDy;
				}
			}
		}

		// Shift while resizing: keep the original aspect ratio.
		if (S.DragHandle != HandleNone && ImGui::GetIO().KeyShift && S.DragBefore.Size.x > 0.0f && S.DragBefore.Size.y > 0.0f)
		{
			const float Aspect = S.DragBefore.Size.x / S.DragBefore.Size.y;

			if (Size.x / Size.y > Aspect)
			{
				Size.y = Size.x / Aspect;
			}
			else
			{
				Size.x = Size.y * Aspect;
			}

			if (S.DragHandle & HandleLeft)
			{
				Pos.x = S.DragBefore.Pos.x + S.DragBefore.Size.x - Size.x;
			}

			if (S.DragHandle & HandleTop)
			{
				Pos.y = S.DragBefore.Pos.y + S.DragBefore.Size.y - Size.y;
			}
		}

        SnapGuides(Pos,Size,rawPos,rawSize);
		S.DragWindow->SetWndPos(Pos);
		S.DragWindow->SetWndSize(Size);
	}

	bool IsMouseOverAnyImGuiWindow(const ImVec2& MousePos)
	{
		(void)MousePos;
		ImGuiContext* Context = ImGui::GetCurrentContext();

		if (Context == nullptr)
		{
			return false;
		}

		// Use ImGui's own hit testing instead of scanning Context->Windows rectangles:
		// it skips NoInputs windows ("Main" game image host), tooltips, and the hit-test
		// hole of the passthru DockSpaceViewport_Main dockspace. Scanning raw rects treated
		// those fullscreen hosts as hovered and blocked all canvas picking/dragging.
		ImGuiWindow* Hovered = Context->HoveredWindow;
		return Hovered != nullptr && (Hovered->Flags & ImGuiWindowFlags_NoInputs) == 0;
	}

	// A floating debugger window dragged mostly off-screen loses its title/menu bar and can
	// never be moved back. Keep a strip of its title bar reachable.
	void ClampFloatingDebuggerWindow()
	{
		if (ImGui::IsWindowDocked())
		{
			return;
		}

		const ImGuiViewport* Viewport = ImGui::GetMainViewport();

		if (Viewport == nullptr)
		{
			return;
		}

		const ImVec2 WorkMin = Viewport->WorkPos;
		const ImVec2 WorkMax = ImVec2(Viewport->WorkPos.x + Viewport->WorkSize.x, Viewport->WorkPos.y + Viewport->WorkSize.y);
		const ImVec2 Pos = ImGui::GetWindowPos();
		const ImVec2 Size = ImGui::GetWindowSize();

		constexpr float KeepVisibleX = 96.0f;
		constexpr float KeepVisibleY = 28.0f;

		const float MinX = WorkMin.x - Size.x + KeepVisibleX;
		const float MaxX = WorkMax.x - KeepVisibleX;
		const float MinY = WorkMin.y;
		const float MaxY = WorkMax.y - KeepVisibleY;

		const float NewX = ImClamp(Pos.x, ImMin(MinX, MaxX), ImMax(MinX, MaxX));
		const float NewY = ImClamp(Pos.y, ImMin(MinY, MaxY), ImMax(MinY, MaxY));

		if (NewX != Pos.x || NewY != Pos.y)
		{
			ImGui::SetWindowPos(ImVec2(NewX, NewY));
		}
	}

#include "LayoutLab.inl"

	void ProcessInput(const ImVec2& MousePos)
	{
		SDebuggerState& S = State();
		ImGuiIO& IO = ImGui::GetIO();

		// The canvas is only usable while ImGui owns the cursor (Alt toggles capture).
		// Without capture the cursor is hidden and MousePos is stale, so a game click must
		// never select or drag a widget on the canvas.
		if (!CImGuiManager::Instance().IsCapturingInputs())
		{
            Guides().cancel();
            Lab().box=Lab().pick=false;
			S.Hovered = nullptr;

			if (S.DragWindow != nullptr)
			{
				if (IsAlive(S.DragWindow))
					ApplyState(S.DragWindow, S.DragBefore);
				S.DragWindow = nullptr;
				S.DragHandle = HandleNone;
			}

			return;
		}

		// Do not use IO.WantCaptureMouse here: ImGui includes "mouse_any_down" in it, so it is
		// true on every mouse-down frame and would reject every canvas click. Use the hovered
		// window test (plus open popups) instead.
		const bool PopupOpen = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
		const bool OverImGuiWindow = PopupOpen || IsMouseOverAnyImGuiWindow(MousePos);

		S.Hovered = nullptr;
        if(GuideInput(MousePos,OverImGuiWindow))return;
		if (!OverImGuiWindow)
		{
			S.Hovered = PickWindowAt(MousePos);
		}

		const bool selecting=Lab().box || Lab().pick || IO.KeyCtrl;
        LayoutInput(MousePos,OverImGuiWindow);
        int HoveredHandle = HandleNone;
		if (!OverImGuiWindow && S.Selected != nullptr && IsAlive(S.Selected))
		{
			HoveredHandle = HitTestHandles(S.Selected, MousePos);
		}

		if (HoveredHandle != HandleNone)
		{
			ImGui::SetMouseCursor(HandleCursor(HoveredHandle));
		}

		if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !OverImGuiWindow && !selecting)
		{
			if (HoveredHandle != HandleNone && S.Selected != nullptr)
			{
				if(!Locked(S.Selected)) StartDrag(S.Selected, HoveredHandle, MousePos);
			}
			else if (S.Hovered != nullptr)
			{
				S.Selected = S.Hovered;
				S.RevealSelected = true;
				if(!Locked(S.Hovered)) StartDrag(S.Hovered, HandleNone, MousePos);
			}
		}

		if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && !OverImGuiWindow && S.Hovered != nullptr)
		{
			S.Selected = S.Hovered;
			S.ContextMenuWindow = S.Hovered;
			S.ContextMenuRequest = true;
		}

		if (IO.KeyCtrl && !IO.KeyShift && !IO.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_S, false))
		{
			QuickSaveChangedXml();
		}

		if (S.DragWindow != nullptr)
		{
			if (!IsAlive(S.DragWindow))
			{
				S.DragWindow = nullptr;
				S.DragHandle = HandleNone;
			}
			else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
			{
				ApplyState(S.DragWindow, S.DragBefore);
				S.DragWindow = nullptr;
				S.DragHandle = HandleNone;
			}
			else if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
			{
				UpdateDrag(MousePos);
			}
			else
			{
				const char* Action = S.DragHandle == HandleNone ? "Move (canvas drag)" : "Resize (canvas handles)";
				PushUndo(S.DragWindow, S.DragBefore, Action);
				S.DragWindow = nullptr;
				S.DragHandle = HandleNone;
			}
		}

		if (!IO.WantTextInput)
		{
			// Tab / Shift+Tab: cycle through the widgets drawn in the last frame.
			if (ImGui::IsKeyPressed(ImGuiKey_Tab) && !S.Drawn.empty())
			{
				int Current = -1;

				for (int i = 0; i < int(S.Drawn.size()); ++i)
				{
					if (S.Drawn[i] == S.Selected)
					{
						Current = i;
						break;
					}
				}

				const int Count = int(S.Drawn.size());

				if (IO.KeyShift)
				{
					Current = Current <= 0 ? Count - 1 : Current - 1;
				}
				else
				{
					Current = (Current < 0 || Current + 1 >= Count) ? 0 : Current + 1;
				}

				S.Selected = S.Drawn[Current];
				S.RevealSelected = true;
			}

			if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z))
			{
				DoUndo();
			}

			if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y) ||
				ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z))
			{
				DoRedo();
			}

			if (ImGui::IsKeyChordPressed(ImGuiMod_Alt | ImGuiKey_LeftArrow))
			{
				GoSelectionBack();
			}
			else if (ImGui::IsKeyChordPressed(ImGuiMod_Alt | ImGuiKey_RightArrow))
			{
				GoSelectionForward();
			}

			if (!Locked(S.Selected) && ImGui::IsKeyPressed(ImGuiKey_H) && S.Selected != nullptr && IsAlive(S.Selected))
			{
				const SWidgetState Before = CaptureState(S.Selected);
				S.Selected->SetVisible(!S.Selected->IsShown());
				PushUndo(S.Selected, Before, "Toggle visibility (H)");
			}

			if (S.DragWindow == nullptr && S.Selected != nullptr && IsAlive(S.Selected) && !Locked(S.Selected))
			{
				if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_C))
				{
					S.RectClipboardValid = true;
					S.RectClipboardPos = S.Selected->GetWndPos();
					S.RectClipboardSize = S.Selected->GetWndSize();
					SetStatus("Rect copied");
				}

				if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_V) && S.RectClipboardValid)
				{
					const SWidgetState Before = CaptureState(S.Selected);
					S.Selected->SetWndPos(S.RectClipboardPos);
					S.Selected->SetWndSize(S.RectClipboardSize);
					PushUndo(S.Selected, Before, "Paste rect (Ctrl+V)");
				}

				float Step = S.NudgeStep;
				if (IO.KeyShift)
				{
					Step *= 10.0f;
				}
				else if (IO.KeyCtrl)
				{
					Step *= 0.2f;
				}

				float Nx = 0.0f;
				float Ny = 0.0f;

				if (!IO.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_LeftArrow))
				{
					Nx -= Step;
				}

				if (!IO.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_RightArrow))
				{
					Nx += Step;
				}

				if (!IO.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_UpArrow))
				{
					Ny -= Step;
				}

				if (!IO.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_DownArrow))
				{
					Ny += Step;
				}

				if (Nx != 0.0f || Ny != 0.0f)
				{
					const SWidgetState Before = CaptureState(S.Selected);
					Fvector2 Pos = S.Selected->GetWndPos();
					Pos.x += Nx;
					Pos.y += Ny;
					S.Selected->SetWndPos(Pos);
					PushUndo(S.Selected, Before, "Nudge (arrow keys)");
				}
			}
		}
	}

	bool IsAncestorOf(CUIWindow* Ancestor, CUIWindow* Window)
	{
		for (CUIWindow* Parent = Window != nullptr ? Window->GetParent() : nullptr; Parent != nullptr; Parent = Parent->GetParent())
		{
			if (Parent == Ancestor)
			{
				return true;
			}
		}

		return false;
	}

	bool MoveWindowInParentList(CUIWindow* Window, bool ToFront)
	{
		CUIWindow* Parent = Window->GetParent();

		if (Parent == nullptr)
		{
			return false;
		}

		xrCriticalSectionGuard Guard(&Parent->csUi);
		auto& Children = Parent->GetChildWndList();
		const auto It = std::find(Children.begin(), Children.end(), Window);

		if (It == Children.end())
		{
			return false;
		}

		Children.erase(It);

		if (ToFront)
		{
			Children.push_back(Window);
		}
		else
		{
			Children.insert(Children.begin(), Window);
		}

		return true;
	}

	void GoSelectionBack()
	{
		SDebuggerState& S = State();

		while (!S.HistoryBack.empty())
		{
			CUIWindow* Window = S.HistoryBack.back();
			S.HistoryBack.pop_back();

			if (!IsAlive(Window))
			{
				continue;
			}

			if (S.Selected != nullptr && IsAlive(S.Selected))
			{
				S.HistoryForward.push_back(S.Selected);
			}

			S.Selected = Window;
			S.LastSelected = Window;
			S.RevealSelected = true;
			break;
		}
	}

	void GoSelectionForward()
	{
		SDebuggerState& S = State();

		while (!S.HistoryForward.empty())
		{
			CUIWindow* Window = S.HistoryForward.back();
			S.HistoryForward.pop_back();

			if (!IsAlive(Window))
			{
				continue;
			}

			if (S.Selected != nullptr && IsAlive(S.Selected))
			{
				S.HistoryBack.push_back(S.Selected);
			}

			S.Selected = Window;
			S.LastSelected = Window;
			S.RevealSelected = true;
			break;
		}
	}

	CUIWindow* GetAdjacentSameType(CUIWindow* Window, int Delta)
	{
		SDebuggerState& S = State();
		const char* Type = TypeName(Window);

		xr_vector<CUIWindow*> SameType;

		for (CUIWindow* Other : S.Drawn)
		{
			if (IsAlive(Other) && xr_strcmp(TypeName(Other), Type) == 0)
			{
				SameType.push_back(Other);
			}
		}

		if (SameType.empty())
		{
			return nullptr;
		}

		int Index = -1;

		for (int i = 0; i < int(SameType.size()); ++i)
		{
			if (SameType[i] == Window)
			{
				Index = i;
				break;
			}
		}

		if (Index < 0)
		{
			return SameType[0];
		}

		return SameType[(Index + Delta + int(SameType.size())) % int(SameType.size())];
	}

	void AppendSubtreeText(CUIWindow* Window, int Depth, xr_string& Out)
	{
		Out.append(Depth * 2, ' ');
		Out += WindowLabel(Window).c_str();
		Out += " [";
		Out += TypeName(Window);
		Out += "] ";

		char Buf[160];
		const Fvector2 Pos = Window->GetWndPos();
		const Fvector2 Size = Window->GetWndSize();
		xr_sprintf(Buf, "x=%.1f y=%.1f w=%.1f h=%.1f\n", Pos.x, Pos.y, Size.x, Size.y);
		Out += Buf;

		for (CUIWindow* Child : Window->GetChildWndList())
		{
			if (IsAlive(Child))
			{
				AppendSubtreeText(Child, Depth + 1, Out);
			}
		}
	}

	CUIWindow* GetSibling(CUIWindow* Window, int Delta)
	{
		CUIWindow* Parent = Window->GetParent();

		if (Parent == nullptr)
		{
			return nullptr;
		}

		auto& Children = Parent->GetChildWndList();
		const int Count = int(Children.size());

		if (Count == 0)
		{
			return nullptr;
		}

		const auto It = std::find(Children.begin(), Children.end(), Window);
		if (It == Children.end())
		{
			return nullptr;
		}

		int Index = int(It - Children.begin());

		for (int Step = 0; Step < Count; ++Step)
		{
			Index = (Index + Delta + Count) % Count;
			CUIWindow* Candidate = Children[Index];

			if (Candidate != nullptr && IsAlive(Candidate))
			{
				return Candidate;
			}
		}

		return nullptr;
	}

	int CountSubtree(CUIWindow* Window)
	{
		int Count = 1;

		for (CUIWindow* Child : Window->GetChildWndList())
		{
			if (IsAlive(Child))
			{
				Count += CountSubtree(Child);
			}
		}

		return Count;
	}

	void SetChildrenVisible(CUIWindow* Window, bool Visible)
	{
		for (CUIWindow* Child : Window->GetChildWndList())
		{
			if (!IsAlive(Child))
			{
				continue;
			}

			Child->SetVisible(Visible);
			SetChildrenVisible(Child, Visible);
		}
	}

	void RestoreSolo();

	void EnterSolo(CUIWindow* Selected)
	{
		SDebuggerState& S = State();

		if (Selected == nullptr)
		{
			return;
		}

		RestoreSolo();

		for (CUIWindow* Window : S.Drawn)
		{
			if (!IsAlive(Window) || !Window->IsShown())
			{
				continue;
			}

			CUIWindow* Parent = Window->GetParent();

			// Only hide roots: their subtrees stop drawing with them.
			if (Parent != nullptr && S.DrawnSet.contains(Parent))
			{
				continue;
			}

			if (Window == Selected || IsAncestorOf(Window, Selected) || IsAncestorOf(Selected, Window))
			{
				continue;
			}

			Window->SetVisible(false);
			S.SoloHidden.push_back(Window);
		}

		S.SoloActive = true;
	}

	void RestoreSolo()
	{
		SDebuggerState& S = State();

		for (CUIWindow* Window : S.SoloHidden)
		{
			if (IsAlive(Window))
			{
				Window->SetVisible(true);
			}
		}

		S.SoloHidden.clear();
		S.SoloActive = false;
	}

	void DrawTree(CUIWindow* Window)
	{
		SDebuggerState& S = State();

		if (!IsAlive(Window))
		{
			return;
		}

		const auto ChildrenIt = S.TreeChildren.find(Window);
		const bool HasChildren = ChildrenIt != S.TreeChildren.end() && !ChildrenIt->second.empty();

		ImGuiTreeNodeFlags Flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;

		if (!HasChildren)
		{
			Flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
		}

		if (Window == S.Selected)
		{
			Flags |= ImGuiTreeNodeFlags_Selected;
		}

		if (S.RevealSelected && Window != S.Selected && IsAncestorOf(Window, S.Selected))
		{
			ImGui::SetNextItemOpen(true, ImGuiCond_Always);
		}
		else if (S.TreeExpandRequest != 0)
		{
			ImGui::SetNextItemOpen(S.TreeExpandRequest > 0, ImGuiCond_Always);
		}

		const xr_string Label = WindowLabel(Window);
		const bool IsOpen = ImGui::TreeNodeEx(static_cast<void*>(Window), Flags, "%s", Label.c_str());
		const bool Hovered = ImGui::IsItemHovered();
		const bool Clicked = ImGui::IsItemClicked();
		const bool Toggled = ImGui::IsItemToggledOpen();

		if (Clicked && !Toggled)
		{
			S.Selected = Window;
		}

		if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
		{
			S.Selected = Window;
		}

		if (ImGui::BeginPopupContextItem("##ui_debug_widget_ctx"))
		{
			S.ContextMenuWindow = Window;
			DrawWidgetContextMenu(Window);
			ImGui::EndPopup();
		}

		const bool Modified = IsModified(Window);

		ImGui::SameLine();

		if (!Window->IsShown())
		{
			ImGui::TextDisabled("[hidden] %s", TypeName(Window));
		}
		else if (Modified)
		{
			ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.3f, 1.0f), "%s *", TypeName(Window));
		}
		else
		{
			ImGui::TextDisabled("%s", TypeName(Window));
		}

		if (Hovered)
		{
			const shared_str& Node = Window->WindowNodeName();
			if (Node.size() != 0)
			{
				ImGui::SetTooltip("%s", Node.c_str());
			}
		}

		if (IsOpen && HasChildren)
		{
			for (CUIWindow* Child : ChildrenIt->second)
			{
				if (IsAlive(Child))
				{
					DrawTree(Child);
				}
			}

			ImGui::TreePop();
		}
	}

	// Builds the tree hierarchy by logical ownership: every displayed widget is attached to its
	// nearest displayed ancestor. Undrawn wrappers that only forward Draw() to their child
	// (CUIInteractiveBackground draws its current state directly) are transparent here, so the
	// child stays grouped under the real control instead of becoming an orphan "(unnamed)" root.
	void RebuildTreeForest()
	{
		SDebuggerState& S = State();
		S.TreeChildren.clear();
		S.TreeRoots.clear();

		xr_vector<CUIWindow*> Nodes;
		xr_hash_set<CUIWindow*> NodeSet;
		auto AddNode = [&Nodes, &NodeSet](CUIWindow* Window)
		{
			if (Window == nullptr || !IsAlive(Window) || IsServicePartHidden(Window))
			{
				return;
			}
			if (NodeSet.insert(Window).second)
			{
				Nodes.push_back(Window);
			}
		};

		for (CUIWindow* Window : S.Drawn)
		{
			AddNode(Window);
		}

		if (S.ShowUndrawn)
		{
			for (CUIWindow* Window : S.Alive)
			{
				AddNode(Window);
			}
		}

		for (CUIWindow* Window : Nodes)
		{
			CUIWindow* LogicalParent = nullptr;

			for (CUIWindow* Parent = Window->GetParent(); Parent != nullptr; Parent = Parent->GetParent())
			{
				if (NodeSet.contains(Parent))
				{
					LogicalParent = Parent;
					break;
				}
			}

			if (LogicalParent != nullptr)
			{
				S.TreeChildren[LogicalParent].push_back(Window);
			}
			else
			{
				S.TreeRoots.push_back(Window);
			}
		}
	}

	void DrawTreePanel()
	{
		SDebuggerState& S = State();

		if (ImGui::SmallButton(DevText("Expand all")))
		{
			S.TreeExpandRequest = 1;
		}

		ImGui::SameLine();

		if (ImGui::SmallButton(DevText("Collapse all")))
		{
			S.TreeExpandRequest = -1;
		}

		ImGui::SameLine();
		ImGui::TextDisabled("alive %d", int(S.Alive.size()));

		if (S.Filter[0] != 0 || S.OnlyEdited || S.TypeFilter >= 0)
		{
			xr_vector<CUIWindow*> Found;
			xr_hash_set<CUIWindow*> Seen;

			auto Collect = [&](CUIWindow* Window)
			{
				if (IsAlive(Window) && !IsServicePartHidden(Window) && !Seen.contains(Window) && MatchesFilter(Window, S.Filter) && MatchesTypeFilter(Window) && (!S.OnlyEdited || IsModified(Window)))
				{
					Seen.insert(Window);
					Found.push_back(Window);
				}
			};

			for (CUIWindow* Window : S.Drawn)
			{
				Collect(Window);
			}

			for (CUIWindow* Window : S.Alive)
			{
				Collect(Window);
			}

			ImGui::TextDisabled("%d match(es)", int(Found.size()));

			for (CUIWindow* Window : Found)
			{
				ImGui::PushID(Window);

				const xr_string Label = WindowLabel(Window) + "  " + TypeName(Window);
				if (ImGui::Selectable(Label.c_str(), Window == S.Selected))
				{
					S.Selected = Window;
					S.RevealSelected = true;
				}

				if (ImGui::IsItemHovered())
				{
					ImGui::SetTooltip("%s", Window->WindowNodeName().c_str());
				}

				ImGui::PopID();
			}

			S.TreeExpandRequest = 0;
			return;
		}

		RebuildTreeForest();

		for (CUIWindow* Root : S.TreeRoots)
		{
			DrawTree(Root);
		}

		if (S.TreeRoots.empty())
		{
			ImGui::TextDisabled(DevText("Nothing was drawn this frame."));
		}

		S.RevealSelected = false;
		S.TreeExpandRequest = 0;
	}

	void EnsureTextureListsLoaded()
	{
		SDebuggerState& S = State();

		if (!S.TextureListsLoaded)
		{
			CUITextureMaster::GetTextureNames(S.TextureNames);
			CUITextureMaster::GetTextureGroups(S.TextureGroups);
			S.TextureListsLoaded = true;
		}
	}

	bool TexturePassesPickerFilter(const shared_str& Name, const char* GroupProbe = nullptr)
	{
		SDebuggerState& S = State();

		if (!DebuggerSearch::Contains(Name.c_str(), S.TextureFilter))
		{
			return false;
		}

		if (S.TextureGroup >= 0 && S.TextureGroup < int(S.TextureGroups.size()))
		{
			const shared_str GroupName(GroupProbe != nullptr ? GroupProbe : Name.c_str());
			const char* Group = CUITextureMaster::GetTextureGroup(GroupName);

			if (Group == nullptr || xr_strcmp(Group, S.TextureGroups[S.TextureGroup].c_str()) != 0)
			{
				return false;
			}
		}

		return true;
	}

	enum class ETextureTarget : u8
	{
		Static,
		FrameLine,
		FrameWindow
	};

	bool TextureListContains(const xr_string& Name)
	{
		SDebuggerState& S = State();
		const shared_str Key(Name.c_str());

		const auto It = std::lower_bound(S.TextureNames.begin(), S.TextureNames.end(), Key,
			[](const shared_str& Left, const shared_str& Right) { return xr_strcmp(Left.c_str(), Right.c_str()) < 0; });

		return It != S.TextureNames.end() && xr_strcmp(It->c_str(), Key.c_str()) == 0;
	}

	// Base names are derived from descriptor keys: CUIFrameLineWnd::InitTexture uses
	// base + _b/_back/_e, CUIFrameWindow::InitTextureEx uses base + _back/_l/_r/_t/_b/_lt/_rb/_rt/_lb.
	void EnsureCompositeTextureLists()
	{
		SDebuggerState& S = State();
		EnsureTextureListsLoaded();

		if (!S.FrameLineBaseNamesLoaded)
		{
			S.FrameLineBaseNamesLoaded = true;
			S.FrameLineBaseNames.clear();

			for (const shared_str& Name : S.TextureNames)
			{
				const char* Text = Name.c_str();
				const size_t Length = xr_strlen(Text);

				if (Length <= 5 || xr_strcmp(Text + Length - 5, "_back") != 0)
					continue;

				const xr_string Base(Text, static_cast<u32>(Length - 5));
				if (TextureListContains(Base + "_b") && TextureListContains(Base + "_e"))
					S.FrameLineBaseNames.emplace_back(Base.c_str());
			}
		}

		if (!S.FrameWindowBaseNamesLoaded)
		{
			S.FrameWindowBaseNamesLoaded = true;
			S.FrameWindowBaseNames.clear();

			static constexpr const char* PartSuffixes[] = { "_l", "_r", "_t", "_b", "_lt", "_rb", "_rt", "_lb" };

			for (const shared_str& Name : S.TextureNames)
			{
				const char* Text = Name.c_str();
				const size_t Length = xr_strlen(Text);

				if (Length <= 5 || xr_strcmp(Text + Length - 5, "_back") != 0)
					continue;

				const xr_string Base(Text, static_cast<u32>(Length - 5));
				bool AllParts = true;

				for (const char* Suffix : PartSuffixes)
				{
					if (!TextureListContains(Base + Suffix))
					{
						AllParts = false;
						break;
					}
				}

				if (AllParts)
					S.FrameWindowBaseNames.emplace_back(Base.c_str());
			}
		}
	}

	const xr_vector<shared_str>& GetTexturePickerNames(ETextureTarget Target)
	{
		SDebuggerState& S = State();
		EnsureTextureListsLoaded();

		if (Target == ETextureTarget::FrameLine)
		{
			EnsureCompositeTextureLists();
			return S.FrameLineBaseNames;
		}

		if (Target == ETextureTarget::FrameWindow)
		{
			EnsureCompositeTextureLists();
			return S.FrameWindowBaseNames;
		}

		return S.TextureNames;
	}

	bool TextureCandidatePassesFilter(ETextureTarget Target, const shared_str& Name)
	{
		if (Target == ETextureTarget::Static)
			return TexturePassesPickerFilter(Name);

		const xr_string GroupProbe = xr_string(Name.c_str()) + "_back";
		return TexturePassesPickerFilter(Name, GroupProbe.c_str());
	}

	bool ApplyPickedTexture(ETextureTarget Target, CUIWindow* Window, const shared_str& Name)
	{
		if (Window == nullptr || !IsAlive(Window))
			return false;

		if (Target == ETextureTarget::Static)
		{
			CUIStatic* Static = dynamic_cast<CUIStatic*>(Window);
			if (Static == nullptr)
				return false;
			Static->InitTexture(Name.c_str());
		}
		else if (Target == ETextureTarget::FrameLine)
		{
			CUIFrameLineWnd* FrameLine = dynamic_cast<CUIFrameLineWnd*>(Window);
			if (FrameLine == nullptr)
				return false;
			FrameLine->InitTexture(Name.c_str(), "hud\\default", false);
		}
		else
		{
			CUIFrameWindow* FrameWindow = dynamic_cast<CUIFrameWindow*>(Window);
			if (FrameWindow == nullptr)
				return false;
			FrameWindow->InitTextureEx(Name.c_str(), "hud\\default", false);
		}

		State().LastTextureName = Name;

		char Buf[256];
		xr_sprintf(Buf, "Texture applied: %s", Name.c_str());
		SetStatus(Buf);
		return true;
	}

	void ApplyNextTexture(ETextureTarget Target, CUIWindow* Window, int Delta)
	{
		SDebuggerState& S = State();
		const xr_vector<shared_str>& Source = GetTexturePickerNames(Target);

		xr_vector<shared_str> Candidates;
		for (const shared_str& Name : Source)
		{
			if (TextureCandidatePassesFilter(Target, Name))
				Candidates.push_back(Name);
		}

		if (Candidates.empty())
		{
			SetStatus("No textures match the current filter");
			return;
		}

		// Prefer the texture the widget actually uses now, so the first Next/Prev starts next to it.
		shared_str CurrentName = S.LastTextureName;

		if (Target == ETextureTarget::FrameLine)
		{
			if (CUIFrameLineWnd* FrameLine = dynamic_cast<CUIFrameLineWnd*>(Window))
			{
				if (FrameLine->GetTextureName().size() != 0)
					CurrentName = FrameLine->GetTextureName();
			}
		}
		else if (Target == ETextureTarget::FrameWindow)
		{
			if (CUIFrameWindow* FrameWindow = dynamic_cast<CUIFrameWindow*>(Window))
			{
				if (FrameWindow->GetTextureName().size() != 0)
					CurrentName = FrameWindow->GetTextureName();
			}
		}

		int Current = -1;
		for (int i = 0; i < static_cast<int>(Candidates.size()); ++i)
		{
			if (Candidates[i] == CurrentName)
			{
				Current = i;
				break;
			}
		}

		int Next = 0;
		if (Current < 0)
			Next = Delta > 0 ? 0 : static_cast<int>(Candidates.size()) - 1;
		else
			Next = (Current + Delta + static_cast<int>(Candidates.size())) % static_cast<int>(Candidates.size());

		if (!ApplyPickedTexture(Target, Window, Candidates[Next]))
		{
			SetStatus("Window is no longer valid");
			return;
		}

		char Buf[256];
		xr_sprintf(Buf, "Texture: %s (%d/%d)", Candidates[Next].c_str(), Next + 1, static_cast<int>(Candidates.size()));
		SetStatus(Buf);
	}

	bool GetTexturePreviewSurface(const char* TextureName, IUIShader::TextureSurface& OutSurface, Frect& OutRect)
	{
		ui_shader Shader;

		if (!CUITextureMaster::InitTexture(shared_str(TextureName), shared_str("hud\\default"), Shader, OutRect, false) || !Shader || !Shader->inited())
		{
			return false;
		}

		OutSurface = Shader->GetTextureSurface();
		return OutSurface.Handle != nullptr && OutSurface.Width > 0.0f && OutSurface.Height > 0.0f &&
			OutRect.width() > 0.0f && OutRect.height() > 0.0f;
	}

	void DrawTextureTooltip(const char* TextureName)
	{
		IUIShader::TextureSurface Surface;
		Frect Rect;

		if (!GetTexturePreviewSurface(TextureName, Surface, Rect))
		{
			return;
		}

		const float Width = Rect.width();
		const float Height = Rect.height();
		const float MaxPreview = 180.0f;
		const ImVec2 Size = (Width >= Height) ? ImVec2(MaxPreview, MaxPreview * Height / Width) : ImVec2(MaxPreview * Width / Height, MaxPreview);

		ImGui::BeginTooltip();
		ImGui::TextUnformatted(TextureName);
		ImGui::ImageWithBg(
			Surface.Handle,
			Size,
			ImVec2(Rect.x1 / Surface.Width, Rect.y1 / Surface.Height),
			ImVec2(Rect.x2 / Surface.Width, Rect.y2 / Surface.Height),
			ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
		ImGui::EndTooltip();
	}

	void DrawTexturePicker(ETextureTarget Target, CUIWindow* Window, const char* ButtonLabel)
	{
		SDebuggerState& S = State();

		ImGui::PushID(static_cast<int>(Target));

		if (ImGui::Button(ButtonLabel))
		{
			ImGui::OpenPopup("##ui_debug_texture_picker");
		}

		ImGui::SameLine();

		if (ImGui::SmallButton(DevText("Prev tex")))
		{
			ApplyNextTexture(Target, Window, -1);
		}

		ImGui::SameLine();

		if (ImGui::SmallButton(DevText("Next tex")))
		{
			ApplyNextTexture(Target, Window, 1);
		}

		if (ImGui::BeginPopup("##ui_debug_texture_picker"))
		{
			const xr_vector<shared_str>& Source = GetTexturePickerNames(Target);

			const char* KindLabel = "UI textures";
			if (Target == ETextureTarget::FrameLine)
				KindLabel = "frame-line base textures";
			else if (Target == ETextureTarget::FrameWindow)
				KindLabel = "frame-window base textures";

			ImGui::TextDisabled("%d %s in %d groups", int(Source.size()), KindLabel, int(S.TextureGroups.size()));
			ImGui::SameLine();

			if (ImGui::SmallButton(DevText("Reload lists")))
			{
				S.TextureListsLoaded = false;
				S.TextureNames.clear();
				S.TextureGroups.clear();
				S.FrameLineBaseNamesLoaded = false;
				S.FrameLineBaseNames.clear();
				S.FrameWindowBaseNamesLoaded = false;
				S.FrameWindowBaseNames.clear();
				S.TextureGroup = -1;
				GetTexturePickerNames(Target);
			}

			const bool HasGroup = S.TextureGroup >= 0 && S.TextureGroup < int(S.TextureGroups.size());
			const char* GroupPreview = HasGroup ? S.TextureGroups[S.TextureGroup].c_str() : "All groups";

			if (ImGui::BeginCombo(DevText("Group##ui_debug_tex_group"), GroupPreview))
			{
				if (ImGui::Selectable("All groups", !HasGroup))
				{
					S.TextureGroup = -1;
				}

				for (int i = 0; i < int(S.TextureGroups.size()); ++i)
				{
					if (ImGui::Selectable(S.TextureGroups[i].c_str(), S.TextureGroup == i))
					{
						S.TextureGroup = i;
					}
				}

				ImGui::EndCombo();
			}

			ImGui::SetNextItemWidth(300.0f);
			ImGui::InputTextWithHint("##ui_debug_tex_filter", DevText("Search texture name..."), S.TextureFilter, sizeof(S.TextureFilter));

			ImGui::BeginChild("##ui_debug_tex_list", ImVec2(360.0f, 320.0f), ImGuiChildFlags_Borders);

			int Shown = 0;
			int Matched = 0;
			constexpr int MaxShown = 300;

			for (const shared_str& Name : Source)
			{
				if (!TextureCandidatePassesFilter(Target, Name))
				{
					continue;
				}

				++Matched;

				if (Shown >= MaxShown)
				{
					continue;
				}

				ImGui::PushID(Name.c_str());

				// Composite parts live in the same atlas as <base>_back; use it for the row thumbnail.
				const xr_string PreviewName = Target == ETextureTarget::Static ? xr_string(Name.c_str()) : xr_string(Name.c_str()) + "_back";

				IUIShader::TextureSurface Surface;
				Frect Rect;
				const bool HasPreview = GetTexturePreviewSurface(PreviewName.c_str(), Surface, Rect);

				const float RowHeight = ImGui::GetTextLineHeight() + ImGui::GetStyle().FramePadding.y * 2.0f;
				ImVec2 PreviewSize(0.0f, 0.0f);

				if (HasPreview)
				{
					const float RectW = Rect.width();
					const float RectH = Rect.height();
					const float MaxThumbHeight = RowHeight - 4.0f;
					const float Scale = MaxThumbHeight / RectH;
					PreviewSize = ImVec2(RectW * Scale, MaxThumbHeight);

					if (PreviewSize.x > 72.0f)
					{
						PreviewSize.x = 72.0f;
						PreviewSize.y = 72.0f * RectH / RectW;
					}
				}

				if (ImGui::Selectable("##tex_row", false, 0, ImVec2(0.0f, RowHeight)))
				{
					ApplyPickedTexture(Target, Window, Name);
					ImGui::CloseCurrentPopup();
				}

				{
					ImDrawList* Draw = ImGui::GetWindowDrawList();
					const ImVec2 Min = ImGui::GetItemRectMin();
					const ImVec2 Max = ImGui::GetItemRectMax();
					float TextX = Min.x + 4.0f;

					if (HasPreview)
					{
						const float PreviewY = Min.y + (RowHeight - PreviewSize.y) * 0.5f;
						Draw->AddImage(
							Surface.Handle,
							ImVec2(TextX, PreviewY),
							ImVec2(TextX + PreviewSize.x, PreviewY + PreviewSize.y),
							ImVec2(Rect.x1 / Surface.Width, Rect.y1 / Surface.Height),
							ImVec2(Rect.x2 / Surface.Width, Rect.y2 / Surface.Height),
							IM_COL32_WHITE);
						TextX += PreviewSize.x + 6.0f;
					}

					const ImVec2 TextSize = ImGui::CalcTextSize(Name.c_str());
					Draw->AddText(
						ImVec2(TextX, Min.y + (RowHeight - TextSize.y) * 0.5f),
						ImGui::GetColorU32(ImGuiCol_Text),
						Name.c_str());
				}

				if (ImGui::IsItemHovered())
				{
					DrawTextureTooltip(PreviewName.c_str());
				}

				ImGui::PopID();
				++Shown;
			}

			if (Matched == 0)
			{
				ImGui::TextDisabled("No textures match.");
			}
			else if (Matched > Shown)
			{
				ImGui::TextDisabled("Shown %d of %d. Refine the filter.", Shown, Matched);
			}

			ImGui::EndChild();
			ImGui::EndPopup();
		}

		ImGui::PopID();
	}

	void DrawTextureRemoval(CUIWindow*);
	void DrawNewWidget(CUIWindow*);
    void DrawChildActions(CUIWindow*);
	void DrawInspector()
	{
		SDebuggerState& S = State();
		CUIWindow* Window = S.Selected;

		if (Window == nullptr || !IsAlive(Window))
		{
			S.Selected = nullptr;
			ImGui::TextDisabled("Select a widget in the tree or click it on screen.");
			return;
		}

		ImGui::PushID(Window);
		ImGui::SeparatorText(DevText("Widget"));
        DrawChildActions(Window);
        if (!IsAlive(Window) || S.Selected!=Window){ImGui::PopID();return;}
        DrawNewWidget(Window);
		ImGui::TextWrapped("%s", WindowLabel(Window).c_str());
		ImGui::TextDisabled("%s  |  %p", TypeName(Window), static_cast<void*>(Window));

		{
			char NameBuffer[256];
			CopyTextSafe(NameBuffer, sizeof(NameBuffer), Window->WindowName().c_str());
			ImGui::SetNextItemWidth(280.0f);

			if (ImGui::InputText(DevText("Window name##ui_debug_rename"), NameBuffer, sizeof(NameBuffer)))
			{
				Window->SetWindowName(NameBuffer);
			}

			if (ImGui::IsItemHovered())
			{
				ImGui::SetTooltip("WindowName() — used by scripts; applied as you type.");
			}

			if (ImGui::SmallButton(DevText("Copy type + address")))
			{
				char TypeBuf[256];
				xr_sprintf(TypeBuf, "%s %p", TypeName(Window), static_cast<void*>(Window));
				CopyToClipboard(TypeBuf, "type + address");
			}

			ImGui::SameLine();

			if (ImGui::SmallButton(DevText("Copy name")))
			{
				CopyToClipboard(WindowLabel(Window).c_str(), "name");
			}

			ImGui::SameLine();

			if (ImGui::SmallButton(DevText("Copy pointer")))
			{
				char PtrBuf[32];
				xr_sprintf(PtrBuf, "%p", static_cast<void*>(Window));
				CopyToClipboard(PtrBuf, "pointer");
			}

			ImGui::SameLine();

			if (ImGui::SmallButton(DevText("Copy node name")))
			{
				CopyToClipboard(Window->WindowNodeName().c_str(), "node name");
			}
		}

		// Breadcrumbs of parent windows (root -> parent -> selected), click to jump.
		{
			xr_vector<CUIWindow*> Chain;

			for (CUIWindow* Parent = Window->GetParent(); Parent != nullptr && IsAlive(Parent); Parent = Parent->GetParent())
			{
				Chain.push_back(Parent);
			}

			CUIWindow* JumpTo = nullptr;
			xr_string WidgetPath;

			ImGui::TextDisabled("Path:");
			ImGui::SameLine();

			for (auto It = Chain.rbegin(); It != Chain.rend(); ++It)
			{
				ImGui::PushID(*It);

				if (ImGui::SmallButton(WindowLabel(*It).c_str()))
				{
					JumpTo = *It;
				}

				ImGui::PopID();
				ImGui::SameLine();
				ImGui::TextDisabled(">");
				ImGui::SameLine();

				WidgetPath += WindowLabel(*It) + " / ";
			}

			ImGui::TextUnformatted(WindowLabel(Window).c_str());
			WidgetPath += WindowLabel(Window);

			if (ImGui::SmallButton(DevText("Copy widget path")))
			{
				CopyToClipboard(WidgetPath.c_str(), "widget path");
			}

			if (JumpTo != nullptr)
			{
				S.Selected = JumpTo;
				S.RevealSelected = true;
				ImGui::PopID();
				return;
			}
		}

		const auto SourceIt = S.Sources.find(Window);

		if (SourceIt != S.Sources.end() && SourceIt->second.XmlFile.size() != 0)
		{
			ImGui::TextWrapped("XML: %s", SourceIt->second.XmlFile.c_str());
			ImGui::TextWrapped("Node: %s", SourceIt->second.XmlPath.c_str());

			if (ImGui::SmallButton(DevText("Copy XML file")))
			{
				CopyToClipboard(SourceIt->second.XmlFile.c_str(), "XML file");
			}

			ImGui::SameLine();

			if (ImGui::SmallButton(DevText("Copy node path")))
			{
				CopyToClipboard(SourceIt->second.XmlPath.c_str(), "node path");
			}
		}
		else
		{
			ImGui::TextDisabled("XML source: unknown (not initialized through CUIXmlInit)");
		}

		if (ImGui::SmallButton(DevText("Select parent")))
		{
			CUIWindow* Parent = Window->GetParent();
			if (Parent != nullptr && IsAlive(Parent))
			{
				S.Selected = Parent;
			}
		}

		ImGui::SameLine();

		if (ImGui::SmallButton(DevText("First child")))
		{
			for (CUIWindow* Child : Window->GetChildWndList())
			{
				if (IsAlive(Child))
				{
					S.Selected = Child;
					break;
				}
			}
		}

		ImGui::SameLine();

		{
			int SameNodeCount = 0;
			const shared_str& NodeName = Window->WindowNodeName();

			if (NodeName.size() != 0)
			{
				for (CUIWindow* Other : S.Alive)
				{
					if (IsAlive(Other) && Other->WindowNodeName() == NodeName)
					{
						++SameNodeCount;
					}
				}
			}

			ImGui::TextDisabled("children: %d, subtree: %d, node instances: %d", Window->GetChildNum(), CountSubtree(Window), SameNodeCount);
		}

		if (ImGui::SmallButton(DevText("Go to root")))
		{
			CUIWindow* Root = Window;

			while (Root->GetParent() != nullptr)
			{
				Root = Root->GetParent();
			}

			if (IsAlive(Root))
			{
				S.Selected = Root;
				S.RevealSelected = true;
			}
		}

		ImGui::SameLine();

		if (ImGui::SmallButton(DevText("Prev sibling")))
		{
			if (CUIWindow* Sibling = GetSibling(Window, -1))
			{
				S.Selected = Sibling;
				S.RevealSelected = true;
			}
		}

		ImGui::SameLine();

		if (ImGui::SmallButton(DevText("Next sibling")))
		{
			if (CUIWindow* Sibling = GetSibling(Window, 1))
			{
				S.Selected = Sibling;
				S.RevealSelected = true;
			}
		}

		ImGui::SameLine();

		if (ImGui::SmallButton(DevText("Reveal in tree")))
		{
			S.RevealSelected = true;
		}

		ImGui::SeparatorText(DevText("Transform"));

		Fvector2 Pos = Window->GetWndPos();
		Fvector2 Size = Window->GetWndSize();
		const SWidgetState BeforeEdit = CaptureState(Window);

		float PosArray[2] = { Pos.x, Pos.y };
		if (ImGui::DragFloat2(DevText("Position"), PosArray, 0.5f, 0.0f, 0.0f, "%.2f"))
		{
			Window->SetWndPos(Fvector2().set(PosArray[0], PosArray[1]));
		}
		if (ImGui::IsItemActivated())
		{
			S.EditWindow = Window;
			S.EditBefore = BeforeEdit;
			S.EditAction = "Edit position (inspector)";
		}
		if (ImGui::IsItemDeactivatedAfterEdit() && S.EditWindow == Window)
		{
			FinishEdit();
		}

		float SizeArray[2] = { Size.x, Size.y };
		if (ImGui::DragFloat2(DevText("Size"), SizeArray, 0.5f, 0.0f, 0.0f, "%.2f"))
		{
			if (SizeArray[0] < 0.0f)
			{
				SizeArray[0] = 0.0f;
			}
			if (SizeArray[1] < 0.0f)
			{
				SizeArray[1] = 0.0f;
			}
			Window->SetWndSize(Fvector2().set(SizeArray[0], SizeArray[1]));
		}
		if (ImGui::IsItemActivated())
		{
			S.EditWindow = Window;
			S.EditBefore = BeforeEdit;
			S.EditAction = "Edit size (inspector)";
		}
		if (ImGui::IsItemDeactivatedAfterEdit() && S.EditWindow == Window)
		{
			FinishEdit();
		}

		Fvector2 AbsPos;
		Window->GetAbsolutePos(AbsPos);
		ImGui::TextDisabled("Absolute: %.1f, %.1f   Screen px: %.0f, %.0f", AbsPos.x, AbsPos.y, AbsPos.x * ui_core::get_current_zx(), AbsPos.y * ui_core::get_current_zy());
		ImGui::TextDisabled("Modified: %s   Alignment: %d   PPMode: %s", IsModified(Window) ? "yes" : "no", int(Window->GetAlignment()), Window->GetPPMode() ? "yes" : "no");

		{
			CUIWindow* OwnerWnd = Window->GetParent();
			const Fvector2 OwnerSize = OwnerWnd != nullptr ? OwnerWnd->GetWndSize() : Fvector2().set(UI_BASE_WIDTH, UI_BASE_HEIGHT);
			const float OwnerW = OwnerSize.x > 0.0f ? OwnerSize.x : 1.0f;
			const float OwnerH = OwnerSize.y > 0.0f ? OwnerSize.y : 1.0f;
			const Fvector2 WPos = Window->GetWndPos();
			const Fvector2 WSize = Window->GetWndSize();

			ImGui::TextDisabled("Relative: x %.1f%%  y %.1f%%  w %.1f%%  h %.1f%%",
				WPos.x / OwnerW * 100.0f, WPos.y / OwnerH * 100.0f, WSize.x / OwnerW * 100.0f, WSize.y / OwnerH * 100.0f);

			int DrawIndex = -1;
			for (int i = 0; i < int(S.Drawn.size()); ++i)
			{
				if (S.Drawn[i] == Window)
				{
					DrawIndex = i;
					break;
				}
			}

			if (DrawIndex >= 0)
			{
				ImGui::TextDisabled("Draw order: %d of %d", DrawIndex + 1, int(S.Drawn.size()));
			}
			else
			{
				ImGui::TextDisabled("Draw order: not drawn this frame");
			}
		}

		bool Visible = Window->IsShown();
		if (ImGui::Checkbox(DevText("Visible"), &Visible))
		{
			const SWidgetState Before = CaptureState(Window);
			Window->SetVisible(Visible);
			PushUndo(Window, Before, "Toggle visible (inspector)");
		}

		ImGui::SameLine();

        DrawTextureRemoval(Window);
        bool hidden = S.HiddenTextures.count(Window)!=0;
        if (ImGui::Checkbox(DevText("Hide texture (debug preview)"), &hidden))
        {
            if (hidden) S.HiddenTextures[Window]=false;
            else S.HiddenTextures.erase(Window);
        }
        if (hidden)
        {
            ImGui::SameLine();
            ImGui::Checkbox(DevText("Include children"), &S.HiddenTextures[Window]);
        }
        if (UIDebugger::HideTexture(Window) && !hidden)
            ImGui::TextDisabled("Textures hidden by View or parent");
		bool Enabled = Window->IsEnabled();
		if (ImGui::Checkbox(DevText("Enabled"), &Enabled))
		{
			const SWidgetState Before = CaptureState(Window);
			Window->Enable(Enabled);
			PushUndo(Window, Before, "Toggle enabled (inspector)");
		}

		ImGui::SameLine();

		bool CustomDraw = Window->GetCustomDraw();
		if (ImGui::Checkbox(DevText("CustomDraw"), &CustomDraw))
		{
			Window->SetCustomDraw(CustomDraw);
		}

		if (CGameFont* Font = Window->GetFont())
		{
			ImGui::TextDisabled("Font: %s (%u)", Font->GetName() != nullptr ? Font->GetName() : "?", Font->GetSize());
		}

		if (CUIStatic* Static = dynamic_cast<CUIStatic*>(Window))
		{
			ImGui::SeparatorText("CUIStatic");

			const char* Text = Static->PeekText();
			const xr_string Utf8Text = Platform::ANSI_TO_UTF8(xr_string(Text != nullptr ? Text : ""));
			char TextBuffer[1024];
			CopyTextSafe(TextBuffer, sizeof(TextBuffer), Utf8Text.c_str());

			if (ImGui::InputTextMultiline(DevText("Text"), TextBuffer, sizeof(TextBuffer), ImVec2(-1.0f, ImGui::GetTextLineHeight() * 3.0f)))
			{
				Static->SetText(Platform::UTF8_to_CP1251(xr_string(TextBuffer)).c_str());
			}

			ImVec4 TextColor = ColorToVec(Static->GetTextColor());
			if (ImGui::ColorEdit4(DevText("Text color"), &TextColor.x, ImGuiColorEditFlags_AlphaBar))
			{
				Static->SetTextColor(ColorFromVec(TextColor));
			}

			ImVec4 TextureColor = ColorToVec(Static->GetTextureColor());
			if (ImGui::ColorEdit4(DevText("Texture color"), &TextureColor.x, ImGuiColorEditFlags_AlphaBar))
			{
				const u32 NewColor = ColorFromVec(TextureColor);
				Static->SetTextureColor(NewColor);

				if (S.PinnedColorWindow == Window)
				{
					S.PinnedTextureColor = NewColor;
				}
			}

			{
				// Map spot pointers call SetTextureColor(subst_alpha(clr, a)) from
				// CUIWindow::Update() every frame, so their alpha is overwritten after our edit.
				// Pinning keeps the chosen RGBA by re-applying it after each update.
				bool Pinned = (S.PinnedColorWindow == Window);

				if (ImGui::Checkbox(DevText("Pin texture color (re-apply every frame)"), &Pinned))
				{
					if (Pinned)
					{
						S.PinnedColorWindow = Window;
						S.PinnedTextureColor = Static->GetTextureColor();
					}
					else if (S.PinnedColorWindow == Window)
					{
						S.PinnedColorWindow = nullptr;
					}
				}

				if (ImGui::IsItemHovered())
				{
					ImGui::SetTooltip("Widgets may recompute their texture color in Update() (map spot pointers do).\nPinning re-applies the chosen RGBA after each update while this widget is selected.");
				}
			}

			bool Stretch = Static->GetStretchTexture();
			if (ImGui::Checkbox(DevText("Stretch texture"), &Stretch))
			{
				Static->SetStretchTexture(Stretch);
			}

			const char* AlignNames[] = { "Left", "Right", "Center", "Justify" };
			int TextAlign = int(Static->TextItemControl()->GetTextAlignment());
			if (ImGui::Combo(DevText("Text align"), &TextAlign, AlignNames, IM_ARRAYSIZE(AlignNames)))
			{
				// SetTextAlign_script() calls GetFont()->SetAligment() without a null check:
				// widgets without a text font (map spots, HUD icons) crash there.
				CUILines* Lines = Static->TextItemControl();
				Lines->SetTextAlignment(static_cast<ETextAlignment>(TextAlign));
				if (CGameFont* TextFont = Lines->GetFont())
				{
					TextFont->SetAligment(static_cast<CGameFont::EAligment>(TextAlign));
				}
			}

			const char* VAlignNames[] = { "Top", "Center", "Bottom" };
			int VAlign = int(Static->TextItemControl()->GetVTextAlignment());
			if (ImGui::Combo(DevText("V align"), &VAlign, VAlignNames, IM_ARRAYSIZE(VAlignNames)))
			{
				Static->SetVTextAlignment(static_cast<EVTextAlignment>(VAlign));
			}

			if (g_FontManager != nullptr)
			{
				CGameFont* CurrentFont = Static->GetFont();
				const char* FontPreview = (CurrentFont != nullptr && CurrentFont->GetName() != nullptr) ? CurrentFont->GetName() : "(no font)";

				if (ImGui::BeginCombo(DevText("Font list##ui_debug_font"), FontPreview))
				{
					for (const auto& FontIt : g_FontManager->Fonts)
					{
						CGameFont* Font = FontIt.second;

						if (Font == nullptr)
						{
							continue;
						}

						ImGui::PushID(FontIt.first.c_str());

						if (ImGui::Selectable(FontIt.first.c_str(), Font == CurrentFont))
						{
							Static->SetFont(Font);
						}

						ImGui::PopID();
					}

					ImGui::EndCombo();
				}
			}

			if (ImGui::SmallButton(DevText("Copy style")))
			{
				S.StyleClipboardValid = true;
				S.StyleTextColor = Static->GetTextColor();
				S.StyleTextureColor = Static->GetTextureColor();
				S.StyleStretch = Static->GetStretchTexture();
				S.StyleTextAlign = int(Static->TextItemControl()->GetTextAlignment());
				S.StyleVAlign = int(Static->TextItemControl()->GetVTextAlignment());
				SetStatus("Style copied");
			}

			ImGui::SameLine();

			ImGui::BeginDisabled(!S.StyleClipboardValid);
			if (ImGui::SmallButton(DevText("Paste style")))
			{
				Static->SetTextColor(S.StyleTextColor);
				Static->SetTextureColor(S.StyleTextureColor);
				Static->SetStretchTexture(S.StyleStretch);

				CUILines* StyleLines = Static->TextItemControl();
				StyleLines->SetTextAlignment(static_cast<ETextAlignment>(S.StyleTextAlign));

				if (CGameFont* StyleFont = StyleLines->GetFont())
				{
					StyleFont->SetAligment(static_cast<CGameFont::EAligment>(S.StyleTextAlign));
				}

				StyleLines->SetVTextAlignment(static_cast<EVTextAlignment>(S.StyleVAlign));

				if (S.PinnedColorWindow == Window)
				{
					S.PinnedTextureColor = S.StyleTextureColor;
				}

				SetStatus("Style pasted");
			}
			ImGui::EndDisabled();

			float TextOffset[2] = { Static->GetTextX(), Static->GetTextY() };
			if (ImGui::DragFloat2(DevText("Text offset"), TextOffset, 0.5f, 0.0f, 0.0f, "%.2f"))
			{
				Static->SetTextOffset(TextOffset[0], TextOffset[1]);
			}

			const Frect& TexRect = Static->GetTextureRect();
			ImGui::TextDisabled("Texture rect: %.1f, %.1f - %.1f, %.1f", TexRect.x1, TexRect.y1, TexRect.x2, TexRect.y2);

			// Preview of the texture the widget actually draws (same atlas sub-rect and tint).
			if (Static->GetShader() && Static->GetShader()->inited())
			{
				const IUIShader::TextureSurface Surface = Static->GetShader()->GetTextureSurface();
				const float TexW = TexRect.width();
				const float TexH = TexRect.height();

				if (Surface.Handle != nullptr && Surface.Width > 0.0f && Surface.Height > 0.0f && TexW > 0.0f && TexH > 0.0f)
				{
					const float MaxPreview = 180.0f;
					ImVec2 PreviewSize;
					if (TexW >= TexH)
					{
						PreviewSize = ImVec2(MaxPreview, MaxPreview * TexH / TexW);
					}
					else
					{
						PreviewSize = ImVec2(MaxPreview * TexW / TexH, MaxPreview);
					}

					ImGui::TextDisabled("Texture: %.0f x %.0f", Surface.Width, Surface.Height);
					ImGui::ImageWithBg(
						Surface.Handle,
						PreviewSize,
						ImVec2(TexRect.x1 / Surface.Width, TexRect.y1 / Surface.Height),
						ImVec2(TexRect.x2 / Surface.Width, TexRect.y2 / Surface.Height),
						ImVec4(0.0f, 0.0f, 0.0f, 0.0f),
						ColorToVec(Static->GetTextureColor()));

					ImGui::TextDisabled("UV: %.4f, %.4f - %.4f, %.4f",
						TexRect.x1 / Surface.Width, TexRect.y1 / Surface.Height,
						TexRect.x2 / Surface.Width, TexRect.y2 / Surface.Height);

					if (ImGui::SmallButton(DevText("Copy UV rect")))
					{
						char UvBuf[256];
						xr_sprintf(UvBuf, "u0=\"%.4f\" v0=\"%.4f\" u1=\"%.4f\" v1=\"%.4f\"",
							TexRect.x1 / Surface.Width, TexRect.y1 / Surface.Height,
							TexRect.x2 / Surface.Width, TexRect.y2 / Surface.Height);
						CopyToClipboard(UvBuf, "UV rect");
					}

					ImGui::SameLine();

					if (ImGui::SmallButton(DevText("Fit size to texture")))
					{
						const SWidgetState Before = CaptureState(Window);
						Static->SetWndSize(Fvector2().set(TexRect.width(), TexRect.height()));
						PushUndo(Window, Before, "Fit size to texture");
					}
				}
			}

			DrawTexturePicker(ETextureTarget::Static, Window, "Choose texture...");
		}

		if (CUIFrameLineWnd* FrameLine = dynamic_cast<CUIFrameLineWnd*>(Window))
		{
			ImGui::SeparatorText("CUIFrameLineWnd");

			ImGui::TextDisabled("%s  |  base texture: %s", FrameLine->IsHorizontal() ? "horizontal" : "vertical",
				FrameLine->GetTextureName().size() != 0 ? FrameLine->GetTextureName().c_str() : "(unknown)");

			bool TextureVisible = FrameLine->IsTextureVisible();
			if (FrameLine->GetShader()->inited() && ImGui::Checkbox(DevText("Texture visible"), &TextureVisible))
			{
				FrameLine->SetTextureVisible(TextureVisible);
			}

			ImVec4 TextureColor = ColorToVec(FrameLine->GetTextureColor());
			if (ImGui::ColorEdit4(DevText("Texture color"), &TextureColor.x, ImGuiColorEditFlags_AlphaBar))
			{
				FrameLine->SetTextureColor(ColorFromVec(TextureColor));
			}

			if (FrameLine->GetShader() && FrameLine->GetShader()->inited())
			{
				const IUIShader::TextureSurface Surface = FrameLine->GetShader()->GetTextureSurface();

				if (Surface.Handle != nullptr && Surface.Width > 0.0f && Surface.Height > 0.0f)
				{
					ImGui::TextDisabled("Composite texture: 3 parts from one atlas (%.0f x %.0f)", Surface.Width, Surface.Height);

					for (int Part = 0; Part < 3; ++Part)
					{
						const CUIFrameLineWnd::RectSegment Segment = static_cast<CUIFrameLineWnd::RectSegment>(Part);
						const Frect& PartRect = FrameLine->GetTextureRect(Segment);
						const float PartWidth = PartRect.width();
						const float PartHeight = PartRect.height();

						if (PartWidth <= 0.0f || PartHeight <= 0.0f)
						{
							continue;
						}

						const float MaxPreview = 96.0f;
						const ImVec2 PreviewSize = PartWidth >= PartHeight
							? ImVec2(MaxPreview, MaxPreview * PartHeight / PartWidth)
							: ImVec2(MaxPreview * PartWidth / PartHeight, MaxPreview);

						const char* PartLabel = Part == CUIFrameLineWnd::flFirst ? "first (_b)" : (Part == CUIFrameLineWnd::flBack ? "back (_back)" : "second (_e)");

						ImGui::PushID(Part);
						ImGui::BeginGroup();
						ImGui::TextDisabled("%s", PartLabel);
						ImGui::ImageWithBg(
							Surface.Handle,
							PreviewSize,
							ImVec2(PartRect.x1 / Surface.Width, PartRect.y1 / Surface.Height),
							ImVec2(PartRect.x2 / Surface.Width, PartRect.y2 / Surface.Height),
							ImVec4(0.0f, 0.0f, 0.0f, 0.0f),
							ColorToVec(FrameLine->GetTextureColor()));
						ImGui::TextDisabled("%.0f x %.0f", PartWidth, PartHeight);
						ImGui::EndGroup();
						ImGui::PopID();

						if (Part != 2)
						{
							ImGui::SameLine();
						}
					}
				}
			}

			ImGui::TextDisabled("Parts: <base>_b, <base>_back, <base>_e (one ui_shader / atlas).");
			DrawTexturePicker(ETextureTarget::FrameLine, Window, "Choose base texture...");
		}

		if (CUIFrameWindow* FrameWindow = dynamic_cast<CUIFrameWindow*>(Window))
		{
			ImGui::SeparatorText("CUIFrameWindow");

			ImGui::TextDisabled("base texture: %s", FrameWindow->GetTextureName().size() != 0 ? FrameWindow->GetTextureName().c_str() : "(unknown)");

			ImVec4 TextureColor = ColorToVec(FrameWindow->GetTextureColor());
			if (ImGui::ColorEdit4(DevText("Texture color"), &TextureColor.x, ImGuiColorEditFlags_AlphaBar))
			{
				FrameWindow->SetTextureColor(ColorFromVec(TextureColor));
			}

			static constexpr const char* PartNames[] = { "BK", "L", "R", "T", "B", "LT", "RB", "RT", "LB" };

			if (FrameWindow->GetShader() && FrameWindow->GetShader()->inited())
			{
				const IUIShader::TextureSurface Surface = FrameWindow->GetShader()->GetTextureSurface();

				if (Surface.Handle != nullptr && Surface.Width > 0.0f && Surface.Height > 0.0f)
				{
					if (ImGui::BeginTable("##ui_debug_frame_window_parts", 3, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_NoSavedSettings))
					{
						ImGui::TableSetupColumn(DevText("Part"));
						ImGui::TableSetupColumn(DevText("Size"));
						ImGui::TableSetupColumn(DevText("Preview"));
						ImGui::TableHeadersRow();

						const int FramePartCount = FrameWindow->GetFramePartCount();
						for (int Part = 0; Part < FramePartCount && Part < IM_ARRAYSIZE(PartNames); ++Part)
						{
							const Frect& PartRect = FrameWindow->GetFrameRect(Part);
							const float PartWidth = PartRect.width();
							const float PartHeight = PartRect.height();

							ImGui::PushID(Part);
							ImGui::TableNextRow();
							ImGui::TableNextColumn();
							ImGui::TextUnformatted(PartNames[Part]);
							ImGui::TableNextColumn();
							ImGui::TextDisabled("%.0f x %.0f", PartWidth, PartHeight);
							ImGui::TableNextColumn();

							if (PartWidth > 0.0f && PartHeight > 0.0f)
							{
								const float Scale = std::min(48.0f / PartWidth, 48.0f / PartHeight);
								ImGui::ImageWithBg(
									Surface.Handle,
									ImVec2(PartWidth * Scale, PartHeight * Scale),
									ImVec2(PartRect.x1 / Surface.Width, PartRect.y1 / Surface.Height),
									ImVec2(PartRect.x2 / Surface.Width, PartRect.y2 / Surface.Height),
									ImVec4(0.0f, 0.0f, 0.0f, 0.0f),
									ColorToVec(FrameWindow->GetTextureColor()));
							}

							ImGui::PopID();
						}

						ImGui::EndTable();
					}
				}
			}

			ImGui::TextDisabled("Parts: <base>_back/_l/_r/_t/_b/_lt/_rb/_rt/_lb (one ui_shader / atlas).");
			DrawTexturePicker(ETextureTarget::FrameWindow, Window, "Choose base texture...");
		}

		if (CUIProgressBar* Bar = dynamic_cast<CUIProgressBar*>(Window))
		{
			ImGui::SeparatorText("CUIProgressBar");

			const float Min = Bar->GetRange_min();
			const float Max = Bar->GetRange_max();
			float Value = Bar->GetProgressPos();
			if (ImGui::DragFloat(DevText("Progress"), &Value, 0.01f, Min, Max, "%.2f"))
			{
				Bar->SetProgressPos(Value);
			}

			bool ShowBackground = Bar->IsShownBackground();
			if (ImGui::Checkbox(DevText("Show background"), &ShowBackground))
			{
				Bar->ShowBackground(ShowBackground);
			}
		}

		if (CUICheckButton* Check = dynamic_cast<CUICheckButton*>(Window))
		{
			ImGui::SeparatorText("CUICheckButton");

			bool Checked = Check->GetCheck();
			if (ImGui::Checkbox(DevText("Checked"), &Checked))
			{
				Check->SetCheck(Checked);
			}
		}

		if (CUIComboBox* Combo = dynamic_cast<CUIComboBox*>(Window))
		{
			ImGui::SeparatorText("CUIComboBox");

			const char* Text = Combo->GetText();
			ImGui::TextDisabled("Text: %s", Text != nullptr ? Text : "");
			ImGui::TextDisabled("Selected index: %u, current id: %d", Combo->GetSelectedIDX(), Combo->CurrentID());
		}

		if (CUICustomEdit* Edit = dynamic_cast<CUICustomEdit*>(Window))
		{
			ImGui::SeparatorText("CUICustomEdit");

			const char* Text = Edit->GetText();
			char EditBuffer[512];
			CopyTextSafe(EditBuffer, sizeof(EditBuffer), Text);

			if (ImGui::InputText(DevText("Edit text"), EditBuffer, sizeof(EditBuffer)))
			{
				Edit->SetText(EditBuffer);
			}
		}

		if (CUITabControl* Tab = dynamic_cast<CUITabControl*>(Window))
		{
			ImGui::SeparatorText("CUITabControl");
			ImGui::TextDisabled("Active: %s (index %d)", Tab->GetActiveId().c_str(), Tab->GetActiveIndex());
		}

		if (CUIScrollView* Scroll = dynamic_cast<CUIScrollView*>(Window))
		{
			ImGui::SeparatorText("CUIScrollView");
			ImGui::TextDisabled("Items: %u, scroll: %d", Scroll->GetSize(), Scroll->GetCurrentScrollPos());
		}

		if (CUIListWnd* List = dynamic_cast<CUIListWnd*>(Window))
		{
			ImGui::SeparatorText("CUIListWnd");
			ImGui::TextDisabled("First shown index: %d, items: %d", List->GetListPosition(), List->GetChildNum());
		}

		if (CUITrackBar* Track = dynamic_cast<CUITrackBar*>(Window))
		{
			ImGui::SeparatorText("CUITrackBar");
			ImGui::TextDisabled("Mode: %d", int(Track->GetTrackBarMode()));

			if (Track->IsIntMode())
			{
				int Value = Track->GetIValue();
				if (ImGui::DragInt(DevText("Value"), &Value, 1.0f))
				{
					Track->SetIValue(Value);
				}
			}
			else if (Track->IsFltMode())
			{
				float Value = Track->GetFValue();
				if (ImGui::DragFloat(DevText("Value"), &Value, 0.01f))
				{
					Track->SetFValue(Value);
				}
			}
			else
			{
				ImGui::TextDisabled("Value: %d / %.2f", Track->GetIValue(), Track->GetFValue());
			}
		}

		ImGui::SeparatorText(DevText("Tools"));

		if (ImGui::Button(DevText("Copy XML rect")))
		{
			char Buf[256];
			const Fvector2 P = Window->GetWndPos();
			const Fvector2 Sz = Window->GetWndSize();
			xr_sprintf(Buf, "x=\"%.2f\" y=\"%.2f\" width=\"%.2f\" height=\"%.2f\"", P.x, P.y, Sz.x, Sz.y);
			CopyToClipboard(Buf, "XML rect");
		}

		ImGui::SameLine();

		if (ImGui::Button(DevText("Copy rect")))
		{
			S.RectClipboardValid = true;
			S.RectClipboardPos = Window->GetWndPos();
			S.RectClipboardSize = Window->GetWndSize();
			SetStatus("Rect copied");
		}

		ImGui::SameLine();

		ImGui::BeginDisabled(!S.RectClipboardValid);
		if (ImGui::Button(DevText("Paste rect")))
		{
			const SWidgetState Before = CaptureState(Window);
			Window->SetWndPos(S.RectClipboardPos);
			Window->SetWndSize(S.RectClipboardSize);
			PushUndo(Window, Before, "Paste rect");
		}
		ImGui::EndDisabled();

		ImGui::SameLine();

		if (ImGui::SmallButton(DevText("Copy pos")))
		{
			S.PosClipboardValid = true;
			S.PosClipboard = Window->GetWndPos();
			SetStatus("Position copied");
		}

		ImGui::SameLine();

		ImGui::BeginDisabled(!S.PosClipboardValid);
		if (ImGui::SmallButton(DevText("Paste pos")))
		{
			const SWidgetState Before = CaptureState(Window);
			Window->SetWndPos(S.PosClipboard);
			PushUndo(Window, Before, "Paste position");
		}
		ImGui::EndDisabled();

		ImGui::SameLine();

		if (ImGui::SmallButton(DevText("Copy size")))
		{
			S.SizeClipboardValid = true;
			S.SizeClipboard = Window->GetWndSize();
			SetStatus("Size copied");
		}

		ImGui::SameLine();

		ImGui::BeginDisabled(!S.SizeClipboardValid);
		if (ImGui::SmallButton(DevText("Paste size")))
		{
			const SWidgetState Before = CaptureState(Window);
			Window->SetWndSize(S.SizeClipboard);
			PushUndo(Window, Before, "Paste size");
		}
		ImGui::EndDisabled();

		ImGui::SameLine();

		if (ImGui::Button(DevText("Reset to first-seen")))
		{
			const auto It = S.Initial.find(Window);
			if (It != S.Initial.end())
			{
				const SWidgetState Before = CaptureState(Window);
				ApplyState(Window, It->second);
				PushUndo(Window, Before, "Reset to first-seen");
			}
		}

		ImGui::SameLine();

		if (ImGui::SmallButton(DevText("Reset position")))
		{
			const auto It = S.Initial.find(Window);

			if (It != S.Initial.end())
			{
				const SWidgetState Before = CaptureState(Window);
				Window->SetWndPos(It->second.Pos);
				PushUndo(Window, Before, "Reset position");
			}
		}

		ImGui::SameLine();

		if (ImGui::SmallButton(DevText("Reset size")))
		{
			const auto It = S.Initial.find(Window);

			if (It != S.Initial.end())
			{
				const SWidgetState Before = CaptureState(Window);
				Window->SetWndSize(It->second.Size);
				PushUndo(Window, Before, "Reset size");
			}
		}

		ImGui::SameLine();

		if (ImGui::SmallButton(DevText("Hide children")))
		{
			SetChildrenVisible(Window, false);
		}

		ImGui::SameLine();

		if (ImGui::SmallButton(DevText("Show children")))
		{
			SetChildrenVisible(Window, true);
		}

		ImGui::SameLine();

		if (ImGui::SmallButton(DevText("Copy full info")))
		{
			char Buf[512];
			const Fvector2 P = Window->GetWndPos();
			const Fvector2 Sz = Window->GetWndSize();
			xr_sprintf(Buf, "%s | %s | %p | pos %.2f,%.2f | size %.2f,%.2f | visible %d | enabled %d | alignment %d",
				TypeName(Window), WindowLabel(Window).c_str(), static_cast<void*>(Window), P.x, P.y, Sz.x, Sz.y,
				int(Window->IsShown()), int(Window->IsEnabled()), int(Window->GetAlignment()));
			CopyToClipboard(Buf, "full info");
		}

		// Alignment relative to the parent window.
		CUIWindow* Parent = Window->GetParent();
		Fvector2 ParentSize = Parent != nullptr ? Parent->GetWndSize() : Fvector2().set(UI_BASE_WIDTH, UI_BASE_HEIGHT);

		ImGui::BeginDisabled(Window->GetAlignment() != waNone);

		if (ImGui::SmallButton(DevText("H left")))
		{
			const SWidgetState Before = CaptureState(Window);
			Fvector2 NewPos = Window->GetWndPos();
			NewPos.x = 0.0f;
			Window->SetWndPos(NewPos);
			PushUndo(Window, Before, "Align left in parent");
		}

		ImGui::SameLine();

		if (ImGui::SmallButton(DevText("H center")))
		{
			const SWidgetState Before = CaptureState(Window);
			Fvector2 NewPos = Window->GetWndPos();
			NewPos.x = (ParentSize.x - Window->GetWndSize().x) * 0.5f;
			Window->SetWndPos(NewPos);
			PushUndo(Window, Before, "Align center horizontally");
		}

		ImGui::SameLine();

		if (ImGui::SmallButton(DevText("H right")))
		{
			const SWidgetState Before = CaptureState(Window);
			Fvector2 NewPos = Window->GetWndPos();
			NewPos.x = ParentSize.x - Window->GetWndSize().x;
			Window->SetWndPos(NewPos);
			PushUndo(Window, Before, "Align right in parent");
		}

		if (ImGui::SmallButton(DevText("V top")))
		{
			const SWidgetState Before = CaptureState(Window);
			Fvector2 NewPos = Window->GetWndPos();
			NewPos.y = 0.0f;
			Window->SetWndPos(NewPos);
			PushUndo(Window, Before, "Align top in parent");
		}

		ImGui::SameLine();

		if (ImGui::SmallButton(DevText("V middle")))
		{
			const SWidgetState Before = CaptureState(Window);
			Fvector2 NewPos = Window->GetWndPos();
			NewPos.y = (ParentSize.y - Window->GetWndSize().y) * 0.5f;
			Window->SetWndPos(NewPos);
			PushUndo(Window, Before, "Align middle in parent");
		}

		ImGui::SameLine();

		if (ImGui::SmallButton(DevText("V bottom")))
		{
			const SWidgetState Before = CaptureState(Window);
			Fvector2 NewPos = Window->GetWndPos();
			NewPos.y = ParentSize.y - Window->GetWndSize().y;
			Window->SetWndPos(NewPos);
			PushUndo(Window, Before, "Align bottom in parent");
		}

		ImGui::EndDisabled();

		if (ImGui::SmallButton(DevText("Center in parent")))
		{
			const SWidgetState Before = CaptureState(Window);
			const Fvector2 Sz = Window->GetWndSize();
			Window->SetWndPos(Fvector2().set((ParentSize.x - Sz.x) * 0.5f, (ParentSize.y - Sz.y) * 0.5f));
			PushUndo(Window, Before, "Center in parent");
		}

		ImGui::SameLine();

		if (ImGui::SmallButton(DevText("Fill parent")))
		{
			const SWidgetState Before = CaptureState(Window);
			Window->SetWndPos(Fvector2().set(0.0f, 0.0f));
			Window->SetWndSize(ParentSize);
			PushUndo(Window, Before, "Fill parent");
		}

		ImGui::SameLine();

		if (ImGui::SmallButton(DevText("Fit parent size")))
		{
			const SWidgetState Before = CaptureState(Window);
			Window->SetWndSize(ParentSize);
			PushUndo(Window, Before, "Fit parent size");
		}

		if (ImGui::SmallButton(DevText("Scale x2")))
		{
			const SWidgetState Before = CaptureState(Window);
			Fvector2 P = Window->GetWndPos();
			Fvector2 Sz = Window->GetWndSize();
			const float Cx = P.x + Sz.x * 0.5f;
			const float Cy = P.y + Sz.y * 0.5f;
			Sz.x *= 2.0f;
			Sz.y *= 2.0f;
			P.x = Cx - Sz.x * 0.5f;
			P.y = Cy - Sz.y * 0.5f;
			Window->SetWndPos(P);
			Window->SetWndSize(Sz);
			PushUndo(Window, Before, "Scale x2");
		}

		ImGui::SameLine();

		if (ImGui::SmallButton(DevText("Scale /2")))
		{
			const SWidgetState Before = CaptureState(Window);
			Fvector2 P = Window->GetWndPos();
			Fvector2 Sz = Window->GetWndSize();
			const float Cx = P.x + Sz.x * 0.5f;
			const float Cy = P.y + Sz.y * 0.5f;
			Sz.x *= 0.5f;
			Sz.y *= 0.5f;
			P.x = Cx - Sz.x * 0.5f;
			P.y = Cy - Sz.y * 0.5f;
			Window->SetWndPos(P);
			Window->SetWndSize(Sz);
			PushUndo(Window, Before, "Scale /2");
		}

		if (ImGui::SmallButton(DevText("Prev same type")))
		{
			if (CUIWindow* SameType = GetAdjacentSameType(Window, -1))
			{
				S.Selected = SameType;
				S.RevealSelected = true;
			}
		}

		ImGui::SameLine();

		if (ImGui::SmallButton(DevText("Next same type")))
		{
			if (CUIWindow* SameType = GetAdjacentSameType(Window, 1))
			{
				S.Selected = SameType;
				S.RevealSelected = true;
			}
		}

		ImGui::SameLine();

		if (ImGui::SmallButton(DevText("Copy subtree")))
		{
			xr_string Tree;
			AppendSubtreeText(Window, 0, Tree);
			CopyToClipboard(Tree.c_str(), "subtree");
		}

		ImGui::SeparatorText(DevText("Z-order"));

		ImGui::BeginDisabled(Window->GetParent() == nullptr);

		if (ImGui::SmallButton(DevText("Send to back")))
		{
			if (MoveWindowInParentList(Window, false))
			{
				SetStatus("Z-order: sent to back (Reload UI restores the original order)");
			}
		}

		ImGui::SameLine();

		if (ImGui::SmallButton(DevText("Bring to front")))
		{
			if (MoveWindowInParentList(Window, true))
			{
				SetStatus("Z-order: brought to front (Reload UI restores the original order)");
			}
		}

		ImGui::EndDisabled();

		ImGui::SeparatorText(DevText("Visibility"));

		if (ImGui::Button(S.SoloActive ? DevText("Solo: restore all") : DevText("Solo: show only this subtree")))
		{
			if (S.SoloActive)
			{
				RestoreSolo();
			}
			else
			{
				EnterSolo(Window);
			}
		}

		if (S.SoloActive)
		{
			ImGui::SameLine();
			ImGui::TextDisabled("(other roots are hidden)");
		}

		if (!S.HideHints)
		{
			ImGui::TextDisabled("Drag the widget on screen to move it, handles resize it.\nArrows nudge (Shift x10, Ctrl /10). Ctrl+Z / Ctrl+Y undo / redo.\nTab / Shift+Tab cycle widgets. Shift while resizing keeps aspect ratio.\nH hides/shows the selected widget. Alt+Left / Alt+Right - selection history.\nAlt toggles input capture for the editor.");
		}

		ImGui::PopID();
	}

	void DrawOverlay(const ImVec2& MousePos)
	{
		SDebuggerState& S = State();
		ImDrawList* Draw = ImGui::GetForegroundDrawList();

		if (Draw == nullptr)
		{
			return;
		}

		if (S.ShowAllBounds)
		{
			for (CUIWindow* Window : S.Drawn)
			{
				if (!IsAlive(Window) || Window == S.Selected || IsServicePartHidden(Window))
				{
					continue;
				}

				const Fvector2 Size = Window->GetWndSize();
				if (Size.x <= 0.0f || Size.y <= 0.0f)
				{
					continue;
				}

				ImVec2 Min;
				ImVec2 Max;
				GetScaledRect(Window, Min, Max);
				Draw->AddRect(Min, Max, IM_COL32(90, 170, 255, int(S.BoundsAlpha)), 0.0f, 0, 1.0f);
			}
		}

		if (S.ShowLabels)
		{
			for (CUIWindow* Window : S.Drawn)
			{
				if (!IsAlive(Window) || IsServicePartHidden(Window))
				{
					continue;
				}

				const Fvector2 Size = Window->GetWndSize();
				if (Size.x <= 0.0f || Size.y <= 0.0f)
				{
					continue;
				}

				ImVec2 Min;
				ImVec2 Max;
				GetScaledRect(Window, Min, Max);

				const xr_string Label = WindowLabel(Window);
				Draw->AddText(ImVec2(Min.x + 2.0f, Min.y + 1.0f), IM_COL32(255, 255, 255, 170), Label.c_str());
			}
		}

		if (S.Hovered != nullptr && S.Hovered != S.Selected && IsAlive(S.Hovered))
		{
			ImVec2 Min;
			ImVec2 Max;
			GetScaledRect(S.Hovered, Min, Max);
			Draw->AddRect(Min, Max, IM_COL32(255, 180, 50, 235), 0.0f, 0, 2.0f);

			char SizeText[64];
			const Fvector2 HoveredSize = S.Hovered->GetWndSize();
			xr_sprintf(SizeText, "  %.0fx%.0f", HoveredSize.x, HoveredSize.y);
			const xr_string Label = WindowLabel(S.Hovered) + "  (" + TypeName(S.Hovered) + ")" + SizeText;
			const ImVec2 TextSize = ImGui::CalcTextSize(Label.c_str());
			ImVec2 TextPos = ImVec2(Min.x, Min.y - TextSize.y - 6.0f);
			if (TextPos.y < 0.0f)
			{
				TextPos.y = Min.y + 4.0f;
			}

			Draw->AddRectFilled(TextPos, ImVec2(TextPos.x + TextSize.x + 8.0f, TextPos.y + TextSize.y + 4.0f), IM_COL32(0, 0, 0, 180));
			Draw->AddText(ImVec2(TextPos.x + 4.0f, TextPos.y + 2.0f), IM_COL32(255, 220, 120, 255), Label.c_str());
		}

		if (S.Selected != nullptr && IsAlive(S.Selected))
		{
			ImVec2 Min;
			ImVec2 Max;
			GetScaledRect(S.Selected, Min, Max);

			Draw->AddRect(Min, Max, IM_COL32(255, 220, 60, 255), 0.0f, 0, 2.0f);

			SHandle Handles[8];
			GetHandlePositions(Min, Max, Handles);

			for (const SHandle& Handle : Handles)
			{
				const float Dx = MousePos.x - Handle.Pos.x;
				const float Dy = MousePos.y - Handle.Pos.y;
				const bool bIsHovered = (Dx * Dx + Dy * Dy) <= HandleHitRadius * HandleHitRadius;

				Draw->AddRectFilled(
					ImVec2(Handle.Pos.x - 4.0f, Handle.Pos.y - 4.0f),
					ImVec2(Handle.Pos.x + 4.0f, Handle.Pos.y + 4.0f),
					bIsHovered ? IM_COL32(255, 255, 255, 255) : IM_COL32(255, 220, 60, 255));
			}

			const xr_string Label = WindowLabel(S.Selected) + "  (" + TypeName(S.Selected) + ")";
			const ImVec2 TextSize = ImGui::CalcTextSize(Label.c_str());
			ImVec2 TextPos = ImVec2(Min.x, Min.y - TextSize.y - 6.0f);
			if (TextPos.y < 0.0f)
			{
				TextPos.y = Min.y + 4.0f;
			}

			Draw->AddRectFilled(TextPos, ImVec2(TextPos.x + TextSize.x + 8.0f, TextPos.y + TextSize.y + 4.0f), IM_COL32(0, 0, 0, 200));
			Draw->AddText(ImVec2(TextPos.x + 4.0f, TextPos.y + 2.0f), IM_COL32(255, 220, 60, 255), Label.c_str());
		}

		if (S.ShowAncestorBounds && S.Selected != nullptr && IsAlive(S.Selected))
		{
			for (CUIWindow* Parent = S.Selected->GetParent(); Parent != nullptr && IsAlive(Parent); Parent = Parent->GetParent())
			{
				ImVec2 Min;
				ImVec2 Max;
				GetScaledRect(Parent, Min, Max);
				Draw->AddRect(Min, Max, IM_COL32(190, 90, 255, 190), 0.0f, 0, 1.5f);
			}
		}
	}

	void ResetAllModified()
	{
		SDebuggerState& S = State();
		int Restored = 0;

		for (auto& Pair : S.Initial)
		{
			CUIWindow* Window = Pair.first;
			if (!IsAlive(Window))
			{
				continue;
			}

			const SWidgetState Current = CaptureState(Window);
			if (SameState(Current, Pair.second))
			{
				continue;
			}

			ApplyState(Window, Pair.second);
			S.Undo.push_back({ Window, Current, Pair.second, xr_string("Reset all edited widgets") });
			RecordHistory(Window, Current, Pair.second, "Reset all edited widgets");
			++Restored;
		}

		if (Restored > 0)
		{
			S.Redo.clear();
		}

		char Buf[128];
		xr_sprintf(Buf, "Restored %d widget(s)", Restored);
		SetStatus(Buf);
	}

	enum class EChangedField : u8
	{
		PosX,
		PosY,
		Width,
		Height,
		Visible,
		Enabled
	};

	void RevertChange(CUIWindow* Window, EChangedField Field)
	{
		SDebuggerState& S = State();
		const auto It = S.Initial.find(Window);
		if (It == S.Initial.end() || !IsAlive(Window))
			return;

		const SWidgetState Before = CaptureState(Window);
		const SWidgetState Init = It->second;
		Fvector2 Pos = Window->GetWndPos();
		Fvector2 Size = Window->GetWndSize();
		const char* Action = "Revert property to first-seen";

		switch (Field)
		{
		case EChangedField::PosX:
			Pos.x = Init.Pos.x;
			Window->SetWndPos(Pos);
			Action = "Revert x to first-seen";
			break;
		case EChangedField::PosY:
			Pos.y = Init.Pos.y;
			Window->SetWndPos(Pos);
			Action = "Revert y to first-seen";
			break;
		case EChangedField::Width:
			Size.x = Init.Size.x;
			Window->SetWndSize(Size);
			Action = "Revert width to first-seen";
			break;
		case EChangedField::Height:
			Size.y = Init.Size.y;
			Window->SetWndSize(Size);
			Action = "Revert height to first-seen";
			break;
		case EChangedField::Visible:
			Window->SetVisible(Init.Visible);
			Action = "Revert visible to first-seen";
			break;
		case EChangedField::Enabled:
			Window->Enable(Init.Enabled);
			Action = "Revert enabled to first-seen";
			break;
		}

		PushUndo(Window, Before, Action);
		SetStatus("Reverted one property to its first-seen value");
	}

	xr_string FormatXmlCoord(const float Value)
	{
		char Buf[64];
		xr_sprintf(Buf, sizeof(Buf), "%.4f", Value);

		xr_string Out = Buf;
		const size_t Dot = Out.find('.');
		if (Dot != xr_string::npos)
		{
			while (!Out.empty() && Out.back() == '0')
				Out.pop_back();
			if (!Out.empty() && Out.back() == '.')
				Out.pop_back();
		}

		if (Out == "-0")
			Out = "0";
		return Out;
	}

	tinyxml2::XMLElement* FindXmlNodeByPath(tinyxml2::XMLDocument& Document, const xr_string& NodePath)
	{
		if (NodePath.empty())
			return nullptr;

		XML_NODE* Current = nullptr;
		size_t Start = 0;

		while (Start <= NodePath.size())
		{
			const size_t Slash = NodePath.find('/', Start);
			const xr_string Segment = NodePath.substr(Start, Slash == xr_string::npos ? xr_string::npos : Slash - Start);
			const size_t Open = Segment.rfind('[');

			if (Open == xr_string::npos || Segment.empty() || Segment.back() != ']')
				return nullptr;

			const xr_string Tag = Segment.substr(0, Open);
			const int Index = atoi(Segment.c_str() + Open + 1);

			if (Current == nullptr)
			{
				if (Index != 0)
					return nullptr;
				Current = Document.RootElement();
				if (Current == nullptr || xr_strcmp(Current->Value(), Tag.c_str()) != 0)
					return nullptr;
			}
			else
			{
				XML_NODE* Child = Current->FirstChildElement(Tag.c_str());
				for (int i = 0; i < Index && Child != nullptr; ++i)
					Child = Child->NextSiblingElement(Tag.c_str());
				if (Child == nullptr)
					return nullptr;
				Current = Child;
			}

			if (Slash == xr_string::npos)
				break;
			Start = Slash + 1;
		}

		return Current != nullptr ? Current->ToElement() : nullptr;
	}

	bool XmlGeometryMatches(tinyxml2::XMLElement* Node, const SWidgetSource& Source)
	{
		if (Node == nullptr)
			return false;

		float X = 0.0f, Y = 0.0f, W = 0.0f, H = 0.0f;
		Node->QueryFloatAttribute("x", &X);
		Node->QueryFloatAttribute("y", &Y);
		Node->QueryFloatAttribute("width", &W);
		Node->QueryFloatAttribute("height", &H);

		return fabsf(X - Source.XmlX) < 0.01f && fabsf(Y - Source.XmlY) < 0.01f &&
			fabsf(W - Source.XmlWidth) < 0.01f && fabsf(H - Source.XmlHeight) < 0.01f;
	}

#include "TextureRemoval.inl"
#include "WidgetCreation.inl"
#include "WidgetStructure.inl"

	xr_string QuickSaveRoot()
	{
		string_path Path{};
		FS.update_path(Path, "$app_data_root$", "ui_debugger_quicksave");
		return xr_string(Path);
	}

	// Play stashes the patched XML copies in appdata instead of overwriting the game's source
	// files: another session (or the author) can review the manifest and apply them later.
	void QuickSaveChangedXml()
	{
		SDebuggerState& S = State();

		struct SBatch
		{
			xr_string XmlFile;
			xr_vector<CUIWindow*> Windows;
		};

		xr_vector<SBatch> Batches;
		int MissingSource = 0;

		for (auto& Pair : S.Initial)
		{
			CUIWindow* Window = Pair.first;
			if (!IsAlive(Window))
				continue;

			const SWidgetState Current = CaptureState(Window);
			const bool bGeometryChanged =
				fabsf(Current.Pos.x - Pair.second.Pos.x) > 0.01f ||
				fabsf(Current.Pos.y - Pair.second.Pos.y) > 0.01f ||
				fabsf(Current.Size.x - Pair.second.Size.x) > 0.01f ||
				fabsf(Current.Size.y - Pair.second.Size.y) > 0.01f;

			if (!bGeometryChanged)
				continue;

			const auto SourceIt = S.Sources.find(Window);
			if (SourceIt == S.Sources.end() || SourceIt->second.XmlFile.size() == 0 || SourceIt->second.XmlNodePath.empty())
			{
				++MissingSource;
				continue;
			}

			SBatch* Batch = nullptr;
			for (SBatch& Candidate : Batches)
			{
				if (xr_strcmp(Candidate.XmlFile.c_str(), SourceIt->second.XmlFile.c_str()) == 0)
				{
					Batch = &Candidate;
					break;
				}
			}

			if (Batch == nullptr)
			{
				Batches.emplace_back();
				Batches.back().XmlFile = SourceIt->second.XmlFile.c_str();
				Batch = &Batches.back();
			}

			Batch->Windows.push_back(Window);
		}

		if (Batches.empty())
		{
			if (MissingSource > 0)
			{
				char Buf[220];
				xr_sprintf(Buf, "Quick save: %d changed widget(s) have no XML source/path - nothing written", MissingSource);
				SetStatus(Buf);
			}
			else
			{
				SetStatus("Quick save: no changed geometry to save");
			}
			return;
		}

		const xr_string Root = QuickSaveRoot();
		const xr_string FilesRoot = Root + "\\files";
		std::error_code Ec;
		std::filesystem::remove_all(std::filesystem::path(FilesRoot.c_str()), Ec);
		std::filesystem::create_directories(std::filesystem::path(FilesRoot.c_str()), Ec);

		xr_string Manifest;
		Manifest += "UI Debugger quick save\r\n";

		char TimeBuf[64] = {};
		const std::time_t Now = std::time(nullptr);
		std::tm LocalTime{};
		localtime_s(&LocalTime, &Now);
		std::strftime(TimeBuf, sizeof(TimeBuf), "%Y-%m-%d %H:%M:%S", &LocalTime);

		Manifest += xr_string("time: ") + TimeBuf + "\r\n";
		Manifest += xr_string("root: ") + Root + "\r\n\r\n";

		int SavedWidgets = 0;
		int SavedFiles = 0;
		int Skipped = MissingSource;
		xr_string SkippedLog;
		xr_string CommentBody;

		for (SBatch& Batch : Batches)
		{
			string_path VirtualPath{};
			FS.update_path(VirtualPath, _game_config_, Batch.XmlFile.c_str());

			const CLocatorAPI::file* FileDesc = FS.exist(VirtualPath);
			xr_string SourcePath;

			if (FileDesc != nullptr && FileDesc->vfs == u32(-1))
				SourcePath = FileDesc->wrap != nullptr ? FileDesc->wrap : FileDesc->name;
			else
				SourcePath = VirtualPath;

			tinyxml2::XMLDocument Document;

			if (Document.LoadFile(SourcePath.c_str()) != tinyxml2::XML_SUCCESS)
			{
				Skipped += int(Batch.Windows.size());
				SkippedLog += xr_string("  read failed: ") + Batch.XmlFile + " (" + SourcePath + ")\r\n";
				continue;
			}

			xr_vector<CUIWindow*> SavedInFile;
			xr_string BatchChanges;
			xr_string CommentLines;

			for (CUIWindow* Window : Batch.Windows)
			{
				const SWidgetSource& Source = S.Sources[Window];
				tinyxml2::XMLElement* Node = FindXmlNodeByPath(Document, Source.XmlNodePath);

				if (!XmlGeometryMatches(Node, Source))
				{
					++Skipped;
					SkippedLog += xr_string("  node mismatch: ") + WindowLabel(Window) + " " + Source.XmlNodePath + " in " + Batch.XmlFile + "\r\n";
					Msg("[UIDBG] quick save: node mismatch/skipped for %s: %s (%s)", WindowLabel(Window).c_str(), Source.XmlNodePath.c_str(), Batch.XmlFile.c_str());
					continue;
				}

				const SWidgetState& Initial = S.Initial[Window];
				const Fvector2 CurPos = Window->GetWndPos();
				const Fvector2 CurSize = Window->GetWndSize();
				xr_string Rows;
				xr_string Inline;
				char Line[512];
				char ChangeText[64];

				if (fabsf(CurPos.x - Initial.Pos.x) > 0.01f)
				{
					Node->SetAttribute("x", FormatXmlCoord(CurPos.x).c_str());
					xr_sprintf(Line, sizeof(Line), "      x      %.2f -> %.2f\r\n", Initial.Pos.x, CurPos.x);
					Rows += Line;
					xr_sprintf(ChangeText, sizeof(ChangeText), "x %.2f->%.2f; ", Initial.Pos.x, CurPos.x);
					Inline += ChangeText;
				}
				if (fabsf(CurPos.y - Initial.Pos.y) > 0.01f)
				{
					Node->SetAttribute("y", FormatXmlCoord(CurPos.y).c_str());
					xr_sprintf(Line, sizeof(Line), "      y      %.2f -> %.2f\r\n", Initial.Pos.y, CurPos.y);
					Rows += Line;
					xr_sprintf(ChangeText, sizeof(ChangeText), "y %.2f->%.2f; ", Initial.Pos.y, CurPos.y);
					Inline += ChangeText;
				}
				if (fabsf(CurSize.x - Initial.Size.x) > 0.01f)
				{
					Node->SetAttribute("width", FormatXmlCoord(CurSize.x).c_str());
					xr_sprintf(Line, sizeof(Line), "      width  %.2f -> %.2f\r\n", Initial.Size.x, CurSize.x);
					Rows += Line;
					xr_sprintf(ChangeText, sizeof(ChangeText), "width %.2f->%.2f; ", Initial.Size.x, CurSize.x);
					Inline += ChangeText;
				}
				if (fabsf(CurSize.y - Initial.Size.y) > 0.01f)
				{
					Node->SetAttribute("height", FormatXmlCoord(CurSize.y).c_str());
					xr_sprintf(Line, sizeof(Line), "      height %.2f -> %.2f\r\n", Initial.Size.y, CurSize.y);
					Rows += Line;
					xr_sprintf(ChangeText, sizeof(ChangeText), "height %.2f->%.2f; ", Initial.Size.y, CurSize.y);
					Inline += ChangeText;
				}

				if (Rows.empty())
					continue;

				SavedInFile.push_back(Window);
				xr_sprintf(Line, sizeof(Line), "    %s (%s)  Node=%s  XmlPath=%s\r\n", WindowLabel(Window).c_str(), TypeName(Window), Source.XmlNodePath.c_str(), Source.XmlPath.c_str());
				BatchChanges += Line;
				BatchChanges += Rows;

				CommentLines += xr_string("  - ") + WindowLabel(Window) + " (" + TypeName(Window) + "): " + Inline + "\r\n";
			}

			if (SavedInFile.empty())
				continue;

			const xr_string OutPath = FilesRoot + "\\" + Batch.XmlFile;
			std::filesystem::create_directories(std::filesystem::path(OutPath.c_str()).parent_path(), Ec);

			if (Document.SaveFile(OutPath.c_str()) != tinyxml2::XML_SUCCESS)
			{
				Skipped += int(SavedInFile.size());
				SkippedLog += xr_string("  write failed: ") + OutPath + "\r\n";
				continue;
			}

			++SavedFiles;
			SavedWidgets += int(SavedInFile.size());

			Manifest += xr_string("FILE ") + Batch.XmlFile + "\r\n";
			Manifest += xr_string("  source: ") + SourcePath + "\r\n";
			Manifest += xr_string("  copy:   ") + OutPath + "\r\n";
			Manifest += BatchChanges;
			Manifest += "\r\n";
			CommentBody += xr_string("- ") + Batch.XmlFile + "\r\n" + CommentLines;

			for (CUIWindow* Window : SavedInFile)
			{
				SWidgetState& Initial = S.Initial[Window];
				const Fvector2 CurPos = Window->GetWndPos();
				const Fvector2 CurSize = Window->GetWndSize();

				Initial.Pos = CurPos;
				Initial.Size = CurSize;

				SWidgetSource& Source = S.Sources[Window];
				Source.XmlX = CurPos.x;
				Source.XmlY = CurPos.y;
				Source.XmlWidth = CurSize.x;
				Source.XmlHeight = CurSize.y;
			}

			Msg("[UIDBG] quick save: %s -> %s (%d widget(s))", Batch.XmlFile.c_str(), OutPath.c_str(), int(SavedInFile.size()));
		}

		char Summary[256];
		xr_sprintf(Summary, sizeof(Summary), "summary: saved %d widget(s) in %d file(s); skipped %d", SavedWidgets, SavedFiles, Skipped);
		Manifest += Summary;
		Manifest += "\r\n";

		if (!SkippedLog.empty())
			Manifest += xr_string("skipped:\r\n") + SkippedLog;

		// Write the manifest and a short instruction for the session that will apply the changes.
		const xr_string ManifestPath = Root + "\\manifest.txt";
		{
			std::ofstream Out(ManifestPath.c_str(), std::ios::binary | std::ios::trunc);
			if (Out)
				Out << Manifest.c_str();
		}

		const xr_string ReadmePath = Root + "\\README.txt";
		{
			std::ofstream Out(ReadmePath.c_str(), std::ios::binary | std::ios::trunc);
			if (Out)
			{
				Out << "UI Debugger quick save\r\n";
				Out << "======================\r\n";
				Out << "Patched XML copies are in files\\<relative path> (for example files\\ui\\pda_16.xml).\r\n";
				Out << "The game source XML files were NOT modified.\r\n\r\n";
				Out << "manifest.txt lists: FILE, source (original on-disk path), copy, every widget and old -> new values.\r\n\r\n";
				Out << "To apply: copy files\\<...> over the path listed as 'source' (make a backup first), then reload UI (ui_reload) or restart the game.\r\n";
				Out << "Only x/y/width/height are saved; visible/enabled are runtime-only and are not written.\r\n";
				Out << "Full change journal (all sessions): appdata\\ui_debugger_history.txt (also shown by History... in UI Debugger).\r\n";
			}
		}

		// Auto comment for the session that applies these changes (can be pasted into a changelog).
		const xr_string CommentPath = Root + "\\auto_comment.txt";
		{
			char CommentHead[512];
			xr_sprintf(CommentHead, sizeof(CommentHead), "UI Debugger quick save: изменено %d виджет(ов) в %d XML-файле(ах), %s.\r\n", SavedWidgets, SavedFiles, TimeBuf);

			xr_string AutoComment = CommentHead;
			AutoComment += "Применение: скопировать files\\... поверх source из manifest.txt и выполнить ui_reload (см. README.txt). Исходные XML игры не изменялись.\r\n\r\n";
			AutoComment += CommentBody;
			AutoComment += "\r\nПолная история правок UI за все сессии: appdata\\ui_debugger_history.txt\r\n";

			if (!SkippedLog.empty())
				AutoComment += "\r\nПропущено:\r\n" + SkippedLog;

			std::ofstream Out(CommentPath.c_str(), std::ios::binary | std::ios::trunc);
			if (Out)
				Out << AutoComment.c_str();
		}

		{
			char Note[384];
			xr_sprintf(Note, sizeof(Note), "saved %d widget(s) in %d file(s), skipped %d -> appdata\\ui_debugger_quicksave", SavedWidgets, SavedFiles, Skipped);
			RecordHistoryNote("Quick save XML", Note);
		}

		char Buf[240];
		if (Skipped > 0)
			xr_sprintf(Buf, sizeof(Buf), "Quick save: %d widget(s) in %d file(s) -> appdata\\ui_debugger_quicksave; skipped %d (see manifest)", SavedWidgets, SavedFiles, Skipped);
		else
			xr_sprintf(Buf, sizeof(Buf), "Quick save: %d widget(s) in %d file(s) -> appdata\\ui_debugger_quicksave", SavedWidgets, SavedFiles);
		SetStatus(Buf);
	}

	void DrawHistoryWindow()
	{
		SDebuggerState& S = State();

		if (!S.ShowHistory)
			return;

		ImGui::SetNextWindowSize(ImVec2(1040.0f, 580.0f), ImGuiCond_FirstUseEver);

		if (ImGui::Begin(DevText("UI Debugger - History"), &S.ShowHistory))
		{
			const xr_string LogPath = HistoryLogPath();
			ImGui::TextWrapped("Journal of committed UI edits: position/size, visibility and enabled toggles, Undo/Redo and Quick save events. Every entry is also appended to ui_debugger_history.txt in appdata (all sessions).");

			if (ImGui::Button(DevText("Copy session journal")))
			{
				xr_string Copy = "UI Debugger change history (current session)\r\n";
				for (const SHistoryEntry& Entry : S.ChangeHistory)
				{
					char Buf[32];
					xr_sprintf(Buf, sizeof(Buf), "#%u | ", Entry.Seq);
					Copy += Buf;
					Copy += Entry.Timestamp;
					Copy += " | ";
					Copy += Entry.Action;
					Copy += " | ";
					Copy += Entry.WidgetLabel;
					Copy += " (";
					Copy += Entry.WidgetType;
					Copy += ") | ";
					Copy += Entry.Summary;
					if (!Entry.NodePath.empty())
					{
						Copy += " | node=";
						Copy += Entry.NodePath;
					}
					if (!Entry.XmlFile.empty())
					{
						Copy += " | xml=";
						Copy += Entry.XmlFile;
					}
					Copy += "\r\n";
				}
				CopyToClipboard(Copy.c_str(), "session history");
			}

			ImGui::SameLine();

			if (ImGui::Button(DevText("Reload saved log")))
			{
				S.SavedHistoryLoaded = false;
				S.SavedHistoryLines.clear();
				SetStatus("Saved history log reloaded");
			}

			ImGui::SameLine();

			if (ImGui::Button(DevText("Clear history...")))
			{
				ImGui::OpenPopup("Clear UI change history?");
			}

			ImGui::SameLine();
			ImGui::TextDisabled("journal: %s | entries: %d", LogPath.c_str(), int(S.ChangeHistory.size()));

			if (ImGui::BeginPopupModal("Clear UI change history?", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
			{
				ImGui::TextWrapped("Clear the in-game journal and erase appdata\\ui_debugger_history.txt?");
				ImGui::TextDisabled("Undo/Redo stack and current widget states are not touched.");

				if (ImGui::Button(DevText("Clear"), ImVec2(120.0f, 0.0f)))
				{
					std::ofstream Out(LogPath.c_str(), std::ios::binary | std::ios::trunc);
					Out.close();
					S.ChangeHistory.clear();
					S.NextHistorySeq = 1;
					S.SelectedHistorySeq = 0;
					S.SavedHistoryLoaded = false;
					S.SavedHistoryLines.clear();
					SetStatus("UI change history cleared");
					ImGui::CloseCurrentPopup();
				}

				ImGui::SameLine();

				if (ImGui::Button(DevText("Cancel"), ImVec2(120.0f, 0.0f)))
				{
					ImGui::CloseCurrentPopup();
				}

				ImGui::EndPopup();
			}

			if (ImGui::BeginTabBar("##ui_debug_history_tabs"))
			{
				if (ImGui::BeginTabItem(DevText("This session")))
				{
					if (S.ChangeHistory.empty())
					{
						ImGui::TextDisabled("No changes recorded yet. Move or resize a widget, toggle visibility, Undo/Redo or Quick save XML - every committed action lands here.");
					}
					else
					{
						ImGui::TextDisabled("%d entr%s, newest first. Click a row for details; double-click selects the widget in the tree.", int(S.ChangeHistory.size()), S.ChangeHistory.size() == 1 ? "y" : "ies");

						float TableHeight = ImGui::GetContentRegionAvail().y - 170.0f;
						if (TableHeight < 140.0f)
							TableHeight = 140.0f;

						if (ImGui::BeginTable("##ui_debug_history_table", 5, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp, ImVec2(0.0f, TableHeight)))
						{
							ImGui::TableSetupScrollFreeze(0, 1);
							ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 42.0f);
							ImGui::TableSetupColumn(DevText("Time"), ImGuiTableColumnFlags_WidthFixed, 64.0f);
							ImGui::TableSetupColumn(DevText("Action"), ImGuiTableColumnFlags_WidthFixed, 190.0f);
							ImGui::TableSetupColumn(DevText("Widget"), ImGuiTableColumnFlags_WidthStretch, 0.9f);
							ImGui::TableSetupColumn(DevText("Changes"), ImGuiTableColumnFlags_WidthStretch, 1.4f);
							ImGui::TableHeadersRow();

							for (int Index = int(S.ChangeHistory.size()) - 1; Index >= 0; --Index)
							{
								SHistoryEntry& Entry = S.ChangeHistory[Index];
								const bool bLive = Entry.Window != nullptr && IsAlive(Entry.Window);
								ImGui::PushID(int(Entry.Seq));
								ImGui::TableNextRow();

								ImGui::TableSetColumnIndex(0);
								char SeqText[24];
								xr_sprintf(SeqText, sizeof(SeqText), "#%u", Entry.Seq);
								if (ImGui::Selectable(SeqText, S.SelectedHistorySeq == int(Entry.Seq), ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap))
								{
									S.SelectedHistorySeq = int(Entry.Seq);
								}

								if (ImGui::IsItemHovered())
								{
									if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && bLive)
									{
										S.Selected = Entry.Window;
										S.RevealSelected = true;
									}

									ImGui::BeginTooltip();
									ImGui::TextUnformatted(Entry.Timestamp.c_str());
									ImGui::Text("%s: %s (%s)", Entry.Action.c_str(), Entry.WidgetLabel.c_str(), Entry.WidgetType.c_str());
									ImGui::PushTextWrapPos(ImGui::GetFontSize() * 34.0f);
									ImGui::TextUnformatted(Entry.Summary.c_str());
									ImGui::PopTextWrapPos();
									if (Entry.HasState)
										ImGui::TextDisabled(bLive ? "live widget - double-click to select" : "widget is no longer live - text only");
									ImGui::EndTooltip();
								}

								const char* TimePart = Entry.Timestamp.size() > 11 ? Entry.Timestamp.c_str() + 11 : Entry.Timestamp.c_str();
								ImGui::TableSetColumnIndex(1);
								ImGui::TextUnformatted(TimePart);
								ImGui::TableSetColumnIndex(2);
								ImGui::TextUnformatted(Entry.Action.c_str());
								ImGui::TableSetColumnIndex(3);
								ImGui::TextUnformatted(Entry.WidgetLabel.c_str());
								ImGui::TableSetColumnIndex(4);
								ImGui::TextUnformatted(Entry.Summary.c_str());
								ImGui::PopID();
							}

							ImGui::EndTable();
						}

						const SHistoryEntry* SelectedEntry = nullptr;
						for (const SHistoryEntry& Entry : S.ChangeHistory)
						{
							if (int(Entry.Seq) == S.SelectedHistorySeq)
							{
								SelectedEntry = &Entry;
								break;
							}
						}

						if (SelectedEntry != nullptr)
						{
							ImGui::SeparatorText(DevText("Selected entry"));
							ImGui::Text("#%u  %s  %s", SelectedEntry->Seq, SelectedEntry->Timestamp.c_str(), SelectedEntry->Action.c_str());
							ImGui::TextDisabled("Widget: %s (%s)  |  Node: %s  |  XML: %s",
								SelectedEntry->WidgetLabel.c_str(), SelectedEntry->WidgetType.c_str(),
								SelectedEntry->NodePath.empty() ? "-" : SelectedEntry->NodePath.c_str(),
								SelectedEntry->XmlFile.empty() ? "-" : SelectedEntry->XmlFile.c_str());
							ImGui::PushTextWrapPos(0.0f);
							ImGui::TextUnformatted(SelectedEntry->Summary.c_str());
							ImGui::PopTextWrapPos();

							if (SelectedEntry->HasState)
							{
								const bool bLive = SelectedEntry->Window != nullptr && IsAlive(SelectedEntry->Window);
								const u32 EntrySeq = SelectedEntry->Seq;
								const SWidgetState Target = SelectedEntry->Before;
								CUIWindow* EntryWindow = SelectedEntry->Window;

								ImGui::BeginDisabled(!bLive);

								if (ImGui::Button(DevText("Select widget")))
								{
									S.Selected = EntryWindow;
									S.RevealSelected = true;
								}

								ImGui::SameLine();

								if (ImGui::Button(DevText("Restore state before this change")))
								{
									if (EntryWindow != nullptr && IsAlive(EntryWindow))
									{
										const SWidgetState Current = CaptureState(EntryWindow);
										if (!SameState(Current, Target))
										{
											ApplyState(EntryWindow, Target);
											char Action[96];
											xr_sprintf(Action, sizeof(Action), "Restore before history #%u", EntrySeq);
											PushUndo(EntryWindow, Current, Action);
											SetStatus("Widget restored to the state before the selected history entry");
										}
									}
								}

								ImGui::SetItemTooltip("Restore this widget's position, size, visibility and enabled flag to the state before that entry. Later changes to the same widget are overwritten; Ctrl+Z still works.");
								ImGui::EndDisabled();

								if (!bLive)
									ImGui::TextDisabled("Widget is no longer live (UI reloaded or widget destroyed): entry is kept as text only.");
							}
							else
							{
								ImGui::TextDisabled("Global event: no widget state to restore.");
							}
						}
						else
						{
							ImGui::TextDisabled("Select a row above to see details and restore options.");
						}
					}

					ImGui::EndTabItem();
				}

				if (ImGui::BeginTabItem(DevText("Saved log file")))
				{
					if (!S.SavedHistoryLoaded)
						LoadSavedHistoryFile();

					ImGui::TextDisabled("%s | %d line(s)", LogPath.c_str(), int(S.SavedHistoryLines.size()));

					ImGui::BeginChild("##ui_debug_history_file", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
					if (S.SavedHistoryLines.empty())
						ImGui::TextDisabled("Log file is empty. Changes will appear here after the first edit.");
					else
					{
						for (const xr_string& Line : S.SavedHistoryLines)
							ImGui::TextUnformatted(Line.c_str());
					}
					ImGui::EndChild();
					ImGui::EndTabItem();
				}

				ImGui::EndTabBar();
			}
		}

		ImGui::End();
	}

	void DrawChangesWindow()
	{
		SDebuggerState& S = State();

		if (!S.ShowChanges)
			return;

		ImGui::SetNextWindowSize(ImVec2(920.0f, 540.0f), ImGuiCond_FirstUseEver);

		if (ImGui::Begin(DevText("UI Debugger - Changes"), &S.ShowChanges))
		{
			ImGui::TextWrapped("One row = one changed property of a widget vs the first-seen state. Revert restores only that property. Quick save puts patched copies of all changed XMLs in the staging folder (game XMLs are not modified; visible/enabled are runtime-only and are not written).");

			if (ImGui::Button(DevText("Revert all changes")))
				ResetAllModified();

			ImGui::SameLine();

			if (ImGui::Button(DevText("Quick save XML")))
				QuickSaveChangedXml();

			ImGui::SameLine();
			ImGui::TextDisabled("staging: appdata\\ui_debugger_quicksave");

			int Rows = 0;

			if (ImGui::BeginTable("##ui_debug_changes_table", 5, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp, ImVec2(0.0f, -1.0f)))
			{
				ImGui::TableSetupScrollFreeze(0, 1);
				ImGui::TableSetupColumn(DevText("Widget"), ImGuiTableColumnFlags_WidthStretch, 1.6f);
				ImGui::TableSetupColumn(DevText("Property"), ImGuiTableColumnFlags_WidthFixed, 74.0f);
				ImGui::TableSetupColumn(DevText("First seen"), ImGuiTableColumnFlags_WidthFixed, 92.0f);
				ImGui::TableSetupColumn(DevText("Now"), ImGuiTableColumnFlags_WidthFixed, 92.0f);
				ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 76.0f);
				ImGui::TableHeadersRow();

				for (auto& Pair : S.Initial)
				{
					CUIWindow* Window = Pair.first;
					if (!IsAlive(Window))
						continue;

					const SWidgetState Current = CaptureState(Window);

					for (int FieldIndex = 0; FieldIndex < 6; ++FieldIndex)
					{
						const EChangedField Field = static_cast<EChangedField>(FieldIndex);
						const char* FieldName = "";
						float OldValue = 0.0f;
						float NewValue = 0.0f;
						bool OldBool = false;
						bool NewBool = false;

						switch (Field)
						{
						case EChangedField::PosX: FieldName = "x"; OldValue = Pair.second.Pos.x; NewValue = Current.Pos.x; break;
						case EChangedField::PosY: FieldName = "y"; OldValue = Pair.second.Pos.y; NewValue = Current.Pos.y; break;
						case EChangedField::Width: FieldName = "width"; OldValue = Pair.second.Size.x; NewValue = Current.Size.x; break;
						case EChangedField::Height: FieldName = "height"; OldValue = Pair.second.Size.y; NewValue = Current.Size.y; break;
						case EChangedField::Visible: FieldName = "visible"; OldBool = Pair.second.Visible; NewBool = Current.Visible; break;
						case EChangedField::Enabled: FieldName = "enabled"; OldBool = Pair.second.Enabled; NewBool = Current.Enabled; break;
						}

						const bool bChanged = FieldIndex < 4 ? fabsf(OldValue - NewValue) > 0.01f : (OldBool != NewBool);
						if (!bChanged)
							continue;

						++Rows;

						ImGui::PushID(Window);
						ImGui::PushID(FieldIndex);
						ImGui::TableNextRow();

						ImGui::TableSetColumnIndex(0);
						const xr_string Label = WindowLabel(Window) + "  (" + TypeName(Window) + ")";
						if (ImGui::Selectable(Label.c_str(), S.Selected == Window, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap))
						{
							S.Selected = Window;
							S.RevealSelected = true;
						}

						ImGui::TableSetColumnIndex(1);
						ImGui::TextUnformatted(FieldName);

						ImGui::TableSetColumnIndex(2);
						if (FieldIndex < 4)
							ImGui::Text("%.2f", OldValue);
						else
							ImGui::TextUnformatted(OldBool ? "yes" : "no");

						ImGui::TableSetColumnIndex(3);
						if (FieldIndex < 4)
							ImGui::Text("%.2f", NewValue);
						else
							ImGui::TextUnformatted(NewBool ? "yes" : "no");

						ImGui::TableSetColumnIndex(4);
						if (ImGui::SmallButton(DevText("Revert")))
							RevertChange(Window, Field);

						ImGui::PopID();
						ImGui::PopID();
					}
				}

				ImGui::EndTable();
			}

			if (Rows == 0)
				ImGui::TextDisabled("No changes: every live widget is at its first-seen state.");
		}

		ImGui::End();
	}

	void DrawWidgetContextMenu(CUIWindow* Window)
	{
		SDebuggerState& S = State();

		if (Window == nullptr || !IsAlive(Window))
		{
			ImGui::TextDisabled("Widget is gone");
			return;
		}

		ImGui::TextDisabled("%s (%s)", WindowLabel(Window).c_str(), TypeName(Window));
		ImGui::Separator();

		if (ImGui::MenuItem(DevText("Select + reveal in tree")))
		{
			S.Selected = Window;
			S.RevealSelected = true;
		}

		if (ImGui::MenuItem(DevText("Copy name")))
			CopyToClipboard(WindowLabel(Window).c_str(), "name");

		if (ImGui::MenuItem(DevText("Copy type + address")))
		{
			char Buf[256];
			xr_sprintf(Buf, sizeof(Buf), "%s %p", TypeName(Window), static_cast<void*>(Window));
			CopyToClipboard(Buf, "type + address");
		}

		if (ImGui::MenuItem(DevText("Copy node path")))
			CopyToClipboard(Window->WindowNodeName().c_str(), "node path");

		ImGui::Separator();

		const bool bModified = IsModified(Window);

		if (ImGui::MenuItem(DevText("Revert position"), nullptr, false, bModified))
		{
			RevertChange(Window, EChangedField::PosX);
			RevertChange(Window, EChangedField::PosY);
		}

		if (ImGui::MenuItem(DevText("Revert size"), nullptr, false, bModified))
		{
			RevertChange(Window, EChangedField::Width);
			RevertChange(Window, EChangedField::Height);
		}

		if (ImGui::MenuItem(DevText("Revert all changes of this widget"), nullptr, false, bModified))
		{
			const auto It = S.Initial.find(Window);
			if (It != S.Initial.end())
			{
				const SWidgetState Before = CaptureState(Window);
				ApplyState(Window, It->second);
				PushUndo(Window, Before, "Revert all changes of this widget");
			}
		}

		ImGui::Separator();

		if (ImGui::MenuItem(Window->IsShown() ? DevText("Hide widget") : DevText("Show widget")))
		{
			const SWidgetState Before = CaptureState(Window);
			const bool bShow = !Window->IsShown();
			Window->SetVisible(bShow);
			PushUndo(Window, Before, bShow ? "Show widget (context menu)" : "Hide widget (context menu)");
		}

		if (ImGui::MenuItem(DevText("Solo: show only this subtree")))
			EnterSolo(Window);

		if (S.SoloActive && ImGui::MenuItem(DevText("Restore solo")))
			RestoreSolo();

		ImGui::Separator();

		if (ImGui::MenuItem(DevText("Select parent")))
		{
			CUIWindow* Parent = Window->GetParent();
			if (Parent != nullptr && IsAlive(Parent))
			{
				S.Selected = Parent;
				S.RevealSelected = true;
			}
		}

		if (ImGui::MenuItem(DevText("Go to root")))
		{
			CUIWindow* Root = Window;
			while (Root->GetParent() != nullptr)
				Root = Root->GetParent();

			if (IsAlive(Root))
			{
				S.Selected = Root;
				S.RevealSelected = true;
			}
		}
	}

	void DumpVisibleLayout()
	{
		SDebuggerState& S = State();
		Msg("[UIDBG] === visible layout: %d widget(s) ===", int(S.Drawn.size()));

		for (CUIWindow* Window : S.Drawn)
		{
			if (!IsAlive(Window))
			{
				continue;
			}

			const Fvector2 Pos = Window->GetWndPos();
			const Fvector2 Size = Window->GetWndSize();
			Msg("[UIDBG] %s | %s | x=%.1f y=%.1f w=%.1f h=%.1f | node=%s",
				TypeName(Window), WindowLabel(Window).c_str(), Pos.x, Pos.y, Size.x, Size.y, Window->WindowNodeName().c_str());
		}

		SetStatus("Visible layout dumped to log");
	}

	void DumpTypeStats()
	{
		SDebuggerState& S = State();
		xr_map<xr_string, int> Counts;

		for (CUIWindow* Window : S.Alive)
		{
			Counts[xr_string(TypeName(Window))]++;
		}

		Msg("[UIDBG] === widget types: %d alive ===", int(S.Alive.size()));

		for (const auto& Pair : Counts)
		{
			Msg("[UIDBG] %s : %d", Pair.first.c_str(), Pair.second);
		}

		SetStatus("Type stats dumped to log");
	}

	void ShowAllAlive()
	{
		SDebuggerState& S = State();
		int Count = 0;

		for (CUIWindow* Window : S.Alive)
		{
			if (IsAlive(Window) && !Window->IsShown())
			{
				Window->SetVisible(true);
				++Count;
			}
		}

		char Buf[128];
		xr_sprintf(Buf, "Visibility reset: %d window(s) shown", Count);
		SetStatus(Buf);
	}

	void RefreshAliveNow()
	{
		SDebuggerState& S = State();
		CUIWindow::GetLiveWindowSnapshot(S.Alive);
		S.AliveSet.clear();

		for (CUIWindow* Window : S.Alive)
		{
			S.AliveSet.insert(Window);
		}

		S.AliveStamp = S.FrameCounter;
		SetStatus("Alive snapshot refreshed");
	}

	xr_string BuildModifiedReport(int& OutTotal)
	{
		SDebuggerState& S = State();
		xr_string Report = "# UI Debugger report\n";
		OutTotal = 0;

		for (auto& Pair : S.Initial)
		{
			CUIWindow* Window = Pair.first;

			if (!IsAlive(Window))
			{
				continue;
			}

			const SWidgetState Current = CaptureState(Window);

			if (SameState(Current, Pair.second))
			{
				continue;
			}

			++OutTotal;

			char Line[1024];
			xr_sprintf(Line, "[%s] %s\n", TypeName(Window), WindowLabel(Window).c_str());
			Report += Line;

			const auto SourceIt = S.Sources.find(Window);

			if (SourceIt != S.Sources.end())
			{
				xr_sprintf(Line, "  xml: %s\n  node: %s\n", SourceIt->second.XmlFile.c_str(), SourceIt->second.XmlPath.c_str());
				Report += Line;
			}

			xr_sprintf(Line, "  pos: (%.2f, %.2f) -> (%.2f, %.2f)\n", Pair.second.Pos.x, Pair.second.Pos.y, Current.Pos.x, Current.Pos.y);
			Report += Line;
			xr_sprintf(Line, "  size: (%.2f, %.2f) -> (%.2f, %.2f)\n", Pair.second.Size.x, Pair.second.Size.y, Current.Size.x, Current.Size.y);
			Report += Line;

			if (Pair.second.Visible != Current.Visible)
			{
				xr_sprintf(Line, "  visible: %d -> %d\n", int(Pair.second.Visible), int(Current.Visible));
				Report += Line;
			}

			if (Pair.second.Enabled != Current.Enabled)
			{
				xr_sprintf(Line, "  enabled: %d -> %d\n", int(Pair.second.Enabled), int(Current.Enabled));
				Report += Line;
			}

			Report += "\n";
		}

		return Report;
	}

	void WriteReport()
	{
		int Total = 0;
		const xr_string Report = BuildModifiedReport(Total);

		string_path ReportPath;
		FS.update_path(ReportPath, "$app_data_root$", "ui_debugger_report.txt");

		IWriter* Writer = FS.w_open(ReportPath);
		if (Writer == nullptr)
		{
			SetStatus("Cannot open ui_debugger_report.txt");
			return;
		}

		Writer->w_string(Report.c_str());
		FS.w_close(Writer);

		char Buf[256];
		xr_sprintf(Buf, "Report saved (%d changed widget(s)): ui_debugger_report.txt", Total);
		SetStatus(Buf);
	}

	void CopyReport()
	{
		int Total = 0;
		const xr_string Report = BuildModifiedReport(Total);
		ImGui::SetClipboardText(Report.c_str());

		char Buf[128];
		xr_sprintf(Buf, "Report copied (%d changed widget(s))", Total);
		SetStatus(Buf);
	}
} // namespace

bool UIDebugger::HideTexture(CUIWindow* window)
{
    if (!IsEnabled()) return false;
    auto& s = State();
    if (s.HideAllTextures) return true;
    if (s.HiddenTextures.empty()) return false;
    for (auto p=window;p;p=p->GetParent())
    {
        auto it=s.HiddenTextures.find(p);
        if (it!=s.HiddenTextures.end() && (p==window || it->second)) return true;
    }
    return false;
}

bool UIDebugger::IsEnabled()
{
	return Engine.External.EditorStates[static_cast<u8>(EditorUI::UI_General)];
}

void UIDebugger::OnWindowDrawn(CUIWindow* Window)
{
	if (Window == nullptr || !IsEnabled())
	{
		return;
	}

	if (!Window->IsShown())
	{
		return;
	}

	State().NextDrawn.push_back(Window);
}

void UIDebugger::OnWindowCreated(CUIWindow* Window)
{
#ifdef _WIN32
    if(Lab().trace && IsEnabled())
    {
        void* frames[16]{};
        auto count=CaptureStackBackTrace(2,16,frames,nullptr);
        Lab().stacks[Window].assign(frames,frames+count);
    }
#endif
}

void UIDebugger::OnWindowDestroyed(CUIWindow* Window)
{
    if(Lab().open && IsEnabled())
    {
        auto source=State().Sources.find(Window);
        if(source!=State().Sources.end() && source->second.XmlFile.size() && !source->second.XmlNodePath.empty())
            ++Lab().destroyed[xr_string(source->second.XmlFile.c_str())+" / "+source->second.XmlNodePath.c_str()];
    }
    Lab().remove(Window);
    State().TemporaryChildren.erase(Window);
    if(State().PendingDetach==Window)State().PendingDetach=nullptr;
    State().HiddenTextures.erase(Window);
	SDebuggerState& S = State();

	if (S.Selected == Window)
	{
		S.Selected = nullptr;
	}

	if (S.Hovered == Window)
	{
		S.Hovered = nullptr;
	}

	if (S.DragWindow == Window)
	{
		S.DragWindow = nullptr;
		S.DragHandle = HandleNone;
	}

	if (S.EditWindow == Window)
	{
		S.EditWindow = nullptr;
		S.EditAction.clear();
	}

	if (S.PinnedColorWindow == Window)
	{
		S.PinnedColorWindow = nullptr;
	}

	S.Initial.erase(Window);
	S.Sources.erase(Window);

	for (SHistoryEntry& Entry : S.ChangeHistory)
	{
		if (Entry.Window == Window)
			Entry.Window = nullptr;
	}
}

void UIDebugger::SetWindowSource(CUIWindow* Window, const char* XmlFile, const char* XmlPath, const char* XmlNodePath,
	float XmlX, float XmlY, float XmlWidth, float XmlHeight)
{
	if (Window == nullptr)
	{
		return;
	}

	SDebuggerState& S = State();
	SWidgetSource& Source = S.Sources[Window];
	Source.XmlFile = XmlFile != nullptr ? XmlFile : "";
	Source.XmlPath = XmlPath != nullptr ? XmlPath : "";
	Source.XmlNodePath = XmlNodePath != nullptr ? XmlNodePath : "";
	Source.XmlX = XmlX;
	Source.XmlY = XmlY;
	Source.XmlWidth = XmlWidth;
	Source.XmlHeight = XmlHeight;
}

void UIDebugger::Render()
{
	SDebuggerState& S = State();

	if (!IsEnabled())
	{
        Guides().cancel();
		S.NextDrawn.clear();
		S.Drawn.clear();
		S.DrawnSet.clear();
		S.Hovered = nullptr;
		S.DragWindow = nullptr;
		S.DragHandle = HandleNone;
		S.EditWindow = nullptr;
		S.EditAction.clear();
		return;
	}

	++S.FrameCounter;

	// Widgets drawn since the previous ImGui frame (draw order preserved, duplicates removed).
	S.Drawn.swap(S.NextDrawn);
	S.NextDrawn.clear();

	{
		xr_vector<CUIWindow*> Filtered;
		Filtered.reserve(S.Drawn.size());
		S.DrawnSet.clear();

		for (CUIWindow* Window : S.Drawn)
		{
			if (Window != nullptr && CUIWindow::IsAliveWindow(Window) && S.DrawnSet.insert(Window).second)
			{
				Filtered.push_back(Window);
			}
		}

		S.Drawn.swap(Filtered);
	}

	// Full live-window snapshot for the hidden / undrawn tree view.
	if (S.AliveStamp == 0 || (S.FrameCounter % 30) == 0 || S.Alive.empty())
	{
		CUIWindow::GetLiveWindowSnapshot(S.Alive);
		S.AliveSet.clear();
		S.AliveSet.reserve(S.Alive.size());

		for (CUIWindow* Window : S.Alive)
		{
			S.AliveSet.insert(Window);
		}

		S.TypeNames.clear();

		for (CUIWindow* Window : S.Alive)
		{
			const char* Type = TypeName(Window);
			bool Found = false;

			for (const xr_string& Existing : S.TypeNames)
			{
				if (xr_strcmp(Existing.c_str(), Type) == 0)
				{
					Found = true;
					break;
				}
			}

			if (!Found)
			{
				S.TypeNames.push_back(xr_string(Type));
			}
		}

		std::sort(S.TypeNames.begin(), S.TypeNames.end(), [](const xr_string& A, const xr_string& B)
		{
			return xr_strcmp(A.c_str(), B.c_str()) < 0;
		});

		if (S.TypeFilter >= int(S.TypeNames.size()))
		{
			S.TypeFilter = -1;
		}

		S.AliveStamp = S.FrameCounter;

		for (auto It = S.Initial.begin(); It != S.Initial.end();)
		{
			if (!CUIWindow::IsAliveWindow(It->first))
			{
				It = S.Initial.erase(It);
			}
			else
			{
				++It;
			}
		}
	}

	if (S.Selected != nullptr && !CUIWindow::IsAliveWindow(S.Selected))
	{
		S.Selected = nullptr;
	}

	if (S.Selected != nullptr && IsServicePartHidden(S.Selected))
	{
		CUIWindow* Owner = S.Selected->GetParent();

		while (Owner != nullptr && IsServicePartHidden(Owner))
		{
			Owner = Owner->GetParent();
		}

		if (Owner != nullptr && IsAlive(Owner))
		{
			S.Selected = Owner;
			S.RevealSelected = true;
		}
	}

	if (S.Hovered != nullptr && !CUIWindow::IsAliveWindow(S.Hovered))
	{
		S.Hovered = nullptr;
	}

	if (S.DragWindow != nullptr && !CUIWindow::IsAliveWindow(S.DragWindow))
	{
		S.DragWindow = nullptr;
		S.DragHandle = HandleNone;
	}

	if (S.EditWindow != nullptr && !CUIWindow::IsAliveWindow(S.EditWindow))
	{
		S.EditWindow = nullptr;
		S.EditAction.clear();
	}

	if (S.ReselectNode.size() != 0)
	{
		for (CUIWindow* Window : S.Alive)
		{
			if (IsAlive(Window) && Window->WindowNodeName() == S.ReselectNode)
			{
				S.Selected = Window;
				S.LastSelected = Window;
				S.RevealSelected = true;
				S.ReselectNode = nullptr;
				break;
			}
		}

		if (S.ReselectNode.size() != 0 && ++S.ReselectTries > 120)
		{
			S.ReselectNode = nullptr;
		}
	}

	for (CUIWindow* Window : S.Drawn)
	{
		if (!S.Initial.contains(Window))
		{
			S.Initial.emplace(Window, CaptureState(Window));
		}
	}

	if (S.Selected != nullptr && !S.Initial.contains(S.Selected))
	{
		S.Initial.emplace(S.Selected, CaptureState(S.Selected));
	}

	if (S.PinnedColorWindow != nullptr && (S.PinnedColorWindow != S.Selected || !CUIWindow::IsAliveWindow(S.PinnedColorWindow)))
	{
		S.PinnedColorWindow = nullptr;
	}

	if (S.PinnedColorWindow != nullptr)
	{
		if (CUIStatic* PinnedStatic = dynamic_cast<CUIStatic*>(S.PinnedColorWindow))
		{
			PinnedStatic->SetTextureColor(S.PinnedTextureColor);
		}
	}

	// Selection history: remember the previously selected widget.
	if (S.LastSelected != S.Selected)
	{
		if (S.LastSelected != nullptr && CUIWindow::IsAliveWindow(S.LastSelected))
		{
			S.HistoryBack.push_back(S.LastSelected);

			if (S.HistoryBack.size() > 64)
			{
				S.HistoryBack.erase(S.HistoryBack.begin());
			}
		}

		S.HistoryForward.clear();
		S.LastSelected = S.Selected;
	}

	const ImVec2 MousePos = ImGui::GetIO().MousePos;
    if(Core.ParamsData.test(ECoreParams::autotest) && strstr(FullCommandLine(), "-debugger_smoke"))
    {
        Lab().open=true;
        if(S.FrameCounter==12 || S.FrameCounter==20)
        {
            S.HideAllTextures=S.FrameCounter==12;
            Msg("~ [layout-test] hide textures %d",int(S.HideAllTextures));
        }
        if(S.FrameCounter==10)
        {
            InspectLayout();
            {
                auto& g=Guides();
                CUIWindow parent,child;
                parent.SetWndPos(Fvector2().set(45,55));
                child.SetWndPos(Fvector2().set(12,9));
                parent.AttachChild(&child);
                const auto before=S.DragWindow;
                int handle=S.DragHandle;
                S.DragWindow=&child;
                Lab().rulers=Lab().guides=true;
                float zx=ui_core::get_current_zx(),zy=ui_core::get_current_zy();
                g.lines={{0,107*zx},{1,104*zy}};
                Fvector2 pos=Fvector2().set(12+3/zx,9-2/zy),size=Fvector2().set(100,40);
                S.DragHandle=HandleNone;
                SnapGuides(pos,size,pos,size);
                bool move=fabsf(pos.x-12)<0.01f && fabsf(pos.y-9)<0.01f;
                S.DragHandle=HandleLeft;
                g.lines[0].px=57*zx+2;
                SnapGuides(pos,size,pos,size);
                bool resize=fabsf(pos.x-12-2/zx)<0.01f && fabsf(pos.x+size.x-112)<0.01f;
                S.DragWindow=before;S.DragHandle=handle;
                parent.DetachChild(&child);
                Msg("~ [guide-test] nested move %d resize %d",int(move),int(resize));
            }
            if(strstr(FullCommandLine(),"-widget_fixture"))
            {
                CUIWindow parent;
                UIDebugger::SetWindowSource(&parent,"ui\\uidbg_widget_fixture.xml","root","root[0]",0,0,0,0);
                NewWidget spec;
                spec.kind=1;
                CopyTextSafe(spec.label,sizeof(spec.label),"st_exit");
                bool live=CreateWidget(&parent,spec,false);
                CopyTextSafe(spec.name,sizeof(spec.name),"image");
                spec.kind=0;
                const auto& names=GetTexturePickerNames(ETextureTarget::Static);
                if(!names.empty())spec.texture=names.front().c_str();
                bool added=!spec.texture.empty() && CreateWidget(&parent,spec,true);
                TextureEdit edit;
                bool removed=false;
                bool prepared=added && PrepareTextureEdit(S.Selected,edit);
                if(added)
                {
                    auto& src=S.Sources.at(S.Selected);
                    Msg("~ [widget-test] prepared %d source %s path %s width %.1f",int(prepared),src.XmlFile.c_str(),src.XmlNodePath.c_str(),src.XmlWidth);
                }
                if(prepared)
                {
                    removed=SaveTextureEdit(edit);
                    auto image=dynamic_cast<CUIStatic*>(S.Selected);
                    if(image){image->RemoveTextureBinding();removed=removed && !image->GetShader()->inited();}
                }
                if(removed)
                {
                    auto original=S.Selected;
                    tinyxml2::XMLDocument before,after,check;
                    TextureEdit snapshot;
                    bool cloned=LoadWidgetSource(original,snapshot,before) && EditChild(original,snapshot,true,"image_copy",12,4);
                    auto clone=S.Selected;
                    bool deleted=cloned && LoadWidgetSource(original,snapshot,after) && EditChild(original,snapshot,false,"",0,0);
                    auto shifted=deleted?LoadWidgetSource(clone,snapshot,check):nullptr;
                    Msg("~ [widget-test] cloned %d deleted %d shifted %d",int(cloned),int(deleted),int(shifted!=nullptr));
                }
                Msg("~ [widget-test] live %d added %d removed %d status %s",int(live),int(added),int(removed),S.Status);
                S.Selected=nullptr;
            }
            Msg("~ [layout-test] scanned %u widgets, %u diagnostic rows",unsigned(S.Drawn.size()),unsigned(Lab().issues.size()));
        }
    }
    Guides().hit[0]=Guides().hit[1]=Guides().hover=-1;
	ProcessInput(MousePos);
    GuideOverlay();
	DrawLayoutLab();

	bool& Open = Engine.External.EditorStates[static_cast<u8>(EditorUI::UI_General)];

	if (S.UndockResetPending)
	{
		ImGui::SetNextWindowSize(ImVec2(780.0f, 640.0f), ImGuiCond_Always);
		ImGui::SetNextWindowPos(ImVec2(60.0f, 80.0f), ImGuiCond_Always);
	}

	ImGui::SetNextWindowSize(ImVec2(780.0f, 640.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowPos(ImVec2(60.0f, 80.0f), ImGuiCond_FirstUseEver);

	if (!ImGui::Begin(DevText("UI Debugger"), &Open, ImGuiWindowFlags_MenuBar))
	{
		ImGui::End();
		DrawChangesWindow();
		DrawHistoryWindow();
		DrawOverlay(MousePos);
		return;
	}

	if (S.UndockResetPending)
	{
		if (!ImGui::IsWindowDocked())
		{
			S.UndockResetPending = false;
			SetStatus("Window undocked (floating 780x640)");
		}
		else
		{
			// The queued undock request is processed in NewFrame; retry if it was not applied yet.
			ImGuiWindow* DebuggerWindow = ImGui::GetCurrentWindow();
			if (DebuggerWindow->DockNode != nullptr)
				ImGui::DockContextQueueUndockWindow(ImGui::GetCurrentContext(), DebuggerWindow);
		}
	}

	ClampFloatingDebuggerWindow();

	if (ImGui::BeginMenuBar())
	{
		ImGui::MenuItem(DevText("Layout tools"),nullptr,&Lab().open);
		if (ImGui::BeginMenu(DevText("Edit")))
		{
			if (ImGui::MenuItem(DevText("Undo"), "Ctrl+Z", false, !S.Undo.empty()))
			{
				DoUndo();
			}

			if (ImGui::MenuItem(DevText("Redo"), "Ctrl+Y", false, !S.Redo.empty()))
			{
				DoRedo();
			}

			if (ImGui::MenuItem(DevText("Change history...")))
			{
				S.ShowHistory = true;
			}

			ImGui::Separator();

			if (ImGui::MenuItem(DevText("Reload UI (ui_reload)")))
			{
				ReloadUI();
			}

			if (ImGui::MenuItem(DevText("Reset all edited widgets")))
			{
				ResetAllModified();
			}

			if (ImGui::MenuItem(DevText("Save report to file")))
			{
				WriteReport();
			}

			if (ImGui::MenuItem(DevText("Copy report to clipboard")))
			{
				CopyReport();
			}

			if (ImGui::MenuItem(DevText("Clear undo history"), nullptr, false, !S.Undo.empty() || !S.Redo.empty()))
			{
				S.Undo.clear();
				S.Redo.clear();
			}

			ImGui::Separator();

			if (ImGui::MenuItem(DevText("Dump visible layout to log")))
			{
				DumpVisibleLayout();
			}

			if (ImGui::MenuItem(DevText("Dump widget type stats to log")))
			{
				DumpTypeStats();
			}

			if (ImGui::MenuItem(DevText("Show all alive windows (reset visibility)")))
			{
				ShowAllAlive();
			}

			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu(DevText("View")))
		{
            ImGui::MenuItem(DevText("Rulers"),"Ctrl+R",&Lab().rulers);
            ImGui::MenuItem(DevText("Guides"),"Ctrl+;",&Lab().guides);
            ImGui::MenuItem(DevText("Snap to guides"),nullptr,&Guides().snap);
            ImGui::MenuItem(DevText("Lock guides"),nullptr,&Guides().locked);
            ImGui::MenuItem(DevText("Hide all UI textures"), nullptr, &S.HideAllTextures);
            if (ImGui::MenuItem(DevText("Restore hidden UI textures")))
            {
                S.HideAllTextures=false;
                S.HiddenTextures.clear();
            }
			ImGui::Checkbox(DevText("Show bounds of all drawn widgets"), &S.ShowAllBounds);
			ImGui::Checkbox(DevText("Show widget labels"), &S.ShowLabels);
			ImGui::Checkbox(DevText("Show ancestor bounds"), &S.ShowAncestorBounds);
			ImGui::Checkbox(DevText("Show undrawn / hidden windows in tree"), &S.ShowUndrawn);
			ImGui::Checkbox(DevText("Show internal / service parts (backgrounds etc.)"), &S.ShowInternalParts);
			ImGui::SetItemTooltip("Show unnamed service internals such as button backgrounds. Hidden by default so composite controls read as one item.");
			ImGui::Checkbox(DevText("Only edited widgets (flat list)"), &S.OnlyEdited);
			ImGui::Checkbox(DevText("Snap to grid"), &S.SnapToGrid);
			ImGui::Checkbox(DevText("Snap to sibling edges"), &S.SnapToSiblings);
			ImGui::Checkbox(DevText("Hide hint text"), &S.HideHints);
			ImGui::SetNextItemWidth(90.0f);
			ImGui::DragFloat(DevText("Grid size"), &S.GridSize, 0.5f, 1.0f, 128.0f, "%.1f");
			ImGui::SetNextItemWidth(140.0f);
			ImGui::SliderFloat(DevText("Bounds alpha"), &S.BoundsAlpha, 10.0f, 255.0f, "%.0f");
			ImGui::SetNextItemWidth(140.0f);
			ImGui::DragFloat(DevText("Nudge step"), &S.NudgeStep, 0.05f, 0.05f, 20.0f, "%.2f");
			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu(DevText("Window")))
		{
			if (ImGui::MenuItem(DevText("Undock / reset position and size")))
			{
				ImGui::DockContextQueueUndockWindow(ImGui::GetCurrentContext(), ImGui::GetCurrentWindow());
				S.UndockResetPending = true;
			}

			ImGui::SetItemTooltip("Detach the debugger window from its dock node and return it to a floating 780x640 window at 60,80.");
			ImGui::EndMenu();
		}

		ImGui::TextDisabled("Alt - capture input, Alt+Ctrl - hide/show developer UI");
		ImGui::EndMenuBar();
	}

	if (ImGui::Button(DevText("Reload UI")))
	{
		ReloadUI();
	}

	ImGui::SameLine();

	ImGui::BeginDisabled(S.Undo.empty());
	if (ImGui::Button(DevText("Undo")))
	{
		DoUndo();
	}
	ImGui::EndDisabled();

	ImGui::SameLine();

	ImGui::BeginDisabled(S.Redo.empty());
	if (ImGui::Button(DevText("Redo")))
	{
		DoRedo();
	}
	ImGui::EndDisabled();

	ImGui::SameLine();

	ImGui::BeginDisabled(S.HistoryBack.empty());
	if (ImGui::Button(DevText("Back")))
	{
		GoSelectionBack();
	}
	ImGui::EndDisabled();

	ImGui::SameLine();

	ImGui::BeginDisabled(S.HistoryForward.empty());
	if (ImGui::Button(DevText("Fwd")))
	{
		GoSelectionForward();
	}
	ImGui::EndDisabled();

	ImGui::SameLine();

	if (ImGui::Button(DevText("Changes...")))
	{
		S.ShowChanges = true;
	}

	ImGui::SameLine();

	if (ImGui::Button(DevText("History...")))
	{
		S.ShowHistory = true;
	}

	ImGui::SetItemTooltip("Journal of committed UI edits (this session + appdata\\ui_debugger_history.txt).");

	ImGui::SameLine();

	if (ImGui::Button(DevText("Quick save XML")))
	{
		QuickSaveChangedXml();
	}

	ImGui::SetItemTooltip("Write patched copies of all changed XMLs to appdata\\ui_debugger_quicksave (Ctrl+S). Source files are not modified.");

	ImGui::SameLine();
	ImGui::Checkbox(DevText("Bounds##all"), &S.ShowAllBounds);

	ImGui::SameLine();
	ImGui::Checkbox(DevText("Labels##all"), &S.ShowLabels);

	ImGui::SameLine();
	ImGui::Checkbox(DevText("Parents##all"), &S.ShowAncestorBounds);

	ImGui::SameLine();
	ImGui::Checkbox(DevText("Snap##all"), &S.SnapToGrid);

	ImGui::SameLine();
	ImGui::Checkbox(DevText("Snap sib##all"), &S.SnapToSiblings);

	ImGui::SameLine();
	ImGui::SetNextItemWidth(80.0f);
	ImGui::DragFloat("##grid_size", &S.GridSize, 0.5f, 1.0f, 128.0f, "%.0f");

	ImGui::SameLine();
	ImGui::TextDisabled("drawn %d | alive %d", int(S.Drawn.size()), int(S.Alive.size()));

	ImGui::SameLine();

	if (ImGui::SmallButton(DevText("Refresh")))
	{
		RefreshAliveNow();
	}

	ImGui::SameLine();
	ImGui::SetNextItemWidth(170.0f);

	const char* TypePreview = (S.TypeFilter >= 0 && S.TypeFilter < int(S.TypeNames.size())) ? S.TypeNames[S.TypeFilter].c_str() : "All types";

	if (ImGui::BeginCombo("##ui_debug_type_filter", TypePreview))
	{
		if (ImGui::Selectable("All types", S.TypeFilter < 0))
		{
			S.TypeFilter = -1;
		}

		for (int i = 0; i < int(S.TypeNames.size()); ++i)
		{
			if (ImGui::Selectable(S.TypeNames[i].c_str(), S.TypeFilter == i))
			{
				S.TypeFilter = i;
			}
		}

		ImGui::EndCombo();
	}

	float FilterWidth = ImGui::GetContentRegionAvail().x - 150.0f;
	if (FilterWidth < 120.0f)
	{
		FilterWidth = 120.0f;
	}

	ImGui::SetNextItemWidth(FilterWidth);
	ImGui::InputTextWithHint("##filter", "Filter: name / node / type / XML / text", S.Filter, sizeof(S.Filter));
	ImGui::SameLine();
	ImGui::Checkbox(DevText("Show undrawn"), &S.ShowUndrawn);
	ImGui::SameLine();
	ImGui::Checkbox(DevText("Edited only##toolbar"), &S.OnlyEdited);

	const float FooterHeight = ImGui::GetTextLineHeightWithSpacing() + 2.0f;
	float PanelsHeight = ImGui::GetContentRegionAvail().y - FooterHeight;
	if (PanelsHeight < 120.0f)
	{
		PanelsHeight = 120.0f;
	}

	float TreeWidth = ImGui::GetContentRegionAvail().x * 0.42f;
	if (TreeWidth < 230.0f)
	{
		TreeWidth = 230.0f;
	}

	ImGui::BeginChild("##ui_debug_tree", ImVec2(TreeWidth, PanelsHeight), ImGuiChildFlags_Borders);
	DrawTreePanel();
	ImGui::EndChild();

	ImGui::SameLine();

	ImGui::BeginChild("##ui_debug_inspector", ImVec2(0.0f, PanelsHeight), ImGuiChildFlags_Borders);
	ImGui::BeginDisabled(Locked(S.Selected));
    DrawInspector();
    ImGui::EndDisabled();
	ImGui::EndChild();

	if (S.Status[0] != 0 && ImGui::GetTime() < S.StatusUntil)
	{
		ImGui::TextUnformatted(S.Status);
	}
	else if (S.Selected != nullptr && IsAlive(S.Selected))
	{
		ImGui::TextDisabled("Selected: %s (%s)", WindowLabel(S.Selected).c_str(), TypeName(S.Selected));
	}
	else
	{
		ImGui::TextDisabled("No widget selected");
	}

	if (S.ContextMenuRequest && S.ContextMenuWindow != nullptr)
	{
		ImGui::OpenPopup("##ui_debug_canvas_ctx");
		S.ContextMenuRequest = false;
	}

	if (ImGui::BeginPopup("##ui_debug_canvas_ctx"))
	{
		if (S.ContextMenuWindow != nullptr && IsAlive(S.ContextMenuWindow))
		{
            ImGui::BeginDisabled(Locked(S.ContextMenuWindow));
            DrawWidgetContextMenu(S.ContextMenuWindow);
            ImGui::EndDisabled();
        }
		ImGui::EndPopup();
	}

	ImGui::End();

	DrawChangesWindow();
	DrawHistoryWindow();

	DrawOverlay(MousePos);
    auto temp=S.PendingDetach;
    S.PendingDetach=nullptr;
    if(temp && S.TemporaryChildren.count(temp) && EditableChild(temp))
    {
        S.Selected=temp->GetParent();S.Selected->DetachChild(temp);
    }
}

#endif
