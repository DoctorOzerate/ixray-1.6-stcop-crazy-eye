#include "StdAfx.h"
#include "../../xrEngine/ImGuiLanguage.h"
#include "../../xrCore/DebuggerSearch.h"

#include "../Level.h"
#include "../GamePersistent.h"
#include "../game_cl_single.h"
#include "../alife_simulator.h"
#include "../alife_time_manager.h"
#include "../ui/UIInventoryUtilities.h"

#include "ai_space.h"
#include "ImUtils.h"
#include "../../xrEngine/xr_input.h"
#include "Actor.h"
#include "game_news.h"
#include "script_sound.h"
#include "../../xrCore/xr_ini.h"

#include "../GameTask.h"
#include "../GametaskManager.h"
#include "../InfoPortion.h"
#include "alife_registry_wrappers.h"
#include "../xrScripts/script_engine.h"
#include "pch_script.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <ctime>
#include <atomic>
#include "../map_manager.h"
#include "../map_location.h"
#include "game_graph.h"
#include "level_graph.h"
void jump_level(const Fvector&,u32,GameGraph::_GRAPH_ID,const Fvector&);
#include "../../xrCore/FullCommandLine.h"
#include "../Inventory.h"
#include "../alife_object_registry.h"
#include "xrServer_Objects_ALife_Monsters.h"

namespace
{
	constexpr ImVec4 kStateInProgressColor = ImVec4(0.98f, 0.78f, 0.30f, 1.0f);
	constexpr ImVec4 kStateCompletedColor = ImVec4(0.48f, 0.84f, 0.45f, 1.0f);
	constexpr ImVec4 kStateFailedColor = ImVec4(0.96f, 0.42f, 0.42f, 1.0f);
	constexpr ImVec4 kTextMutedColor = ImVec4(0.62f, 0.64f, 0.68f, 1.0f);
	constexpr ImVec4 kTextAccentColor = ImVec4(0.52f, 0.78f, 0.98f, 1.0f);
	constexpr ImVec4 kTextSuccessColor = ImVec4(0.55f, 0.88f, 0.55f, 1.0f);
	constexpr ImVec4 kTextWarningColor = ImVec4(0.98f, 0.78f, 0.30f, 1.0f);

	constexpr const char* kTaskManagerConfigPath = "misc\\task_manager.ltx";

	const char* TaskStateName(const ETaskState State)
	{
		switch (State)
		{
		case eTaskStateInProgress:
			return "In progress";
		case eTaskStateCompleted:
			return "Completed";
		case eTaskStateFail:
			return "Failed";
		default:
			return "Unknown";
		}
	}

	const char* TaskTypeName(const ETaskType Type)
	{
		switch (Type)
		{
		case eTaskTypeStoryline:
			return "Storyline";
		case eTaskTypeAdditional:
			return "Additional";
		case eTaskTypeInsignificant:
			return "Insignificant";
		default:
			return "Unknown";
		}
	}

	ImVec4 TaskStateColor(const ETaskState State)
	{
		switch (State)
		{
		case eTaskStateInProgress:
			return kStateInProgressColor;
		case eTaskStateCompleted:
			return kStateCompletedColor;
		case eTaskStateFail:
			return kStateFailedColor;
		default:
			return kTextMutedColor;
		}
	}

	xr_string Trim(const char* Text)
	{
		if (Text == nullptr)
			return {};

		const char* Start = Text;
		while (*Start == ' ' || *Start == '\t' || *Start == '\r' || *Start == '\n')
			++Start;

		const char* End = Start + xr_strlen(Start);
		while (End > Start && (End[-1] == ' ' || End[-1] == '\t' || End[-1] == '\r' || End[-1] == '\n'))
			--End;

		return xr_string(Start, static_cast<u32>(End - Start));
	}

	bool ContainsIgnoreCase(const xr_string& Text, const xr_string& Needle)
	{
		if (Needle.empty())
			return true;
		return DebuggerSearch::Contains(Text.c_str(), Needle.c_str());
	}

	// Dear ImGui only speaks UTF-8, while the game keeps most strings in CP1251.
	xr_string ToUtf8(const xr_string& Text)
	{
		if (Text.empty() || IsUTF8(Text.c_str()))
			return Text;
		return Platform::ANSI_TO_UTF8(Text);
	}

	// Resolves "#id" and plain text through the game string table (CP1251) like the PDA task UI
	// does, then converts the result to UTF-8 for ImGui.
	xr_string Localize(const shared_str& Text)
	{
		if (!Text.size())
			return {};

		if (g_pStringTable != nullptr)
		{
			const shared_str Translated = g_pStringTable->ParseStringFromScript(Text);
			if (Translated.size())
				return ToUtf8(xr_string(Translated.c_str()));
		}

		return ToUtf8(xr_string(Text.c_str()));
	}

	xr_string GameTimeText(const ALife::_TIME_ID Time)
	{
		return xr_string(InventoryUtilities::GetTimeAndDateAsString(Time).c_str());
	}

	xr_string GameTimePeriodText(const ALife::_TIME_ID From, const ALife::_TIME_ID To)
	{
		string512 Buffer{};
		InventoryUtilities::GetTimePeriodAsString(Buffer, sizeof(Buffer), From, To);
		return xr_string(Buffer);
	}

	CGameTask* FindTask(CGameTaskManager* TaskManager, const shared_str& TaskId)
	{
		if (TaskManager == nullptr || !TaskId.size())
			return nullptr;

		for (SGameTaskKey& Key : TaskManager->GetGameTasks())
		{
			if (Key.task_id == TaskId)
				return Key.getGameTask();
		}

		return nullptr;
	}

	bool IsTaskActive(CGameTaskManager* TaskManager, const CGameTask* Task)
	{
		if (TaskManager == nullptr || Task == nullptr)
			return false;

		const int TypeIndex = static_cast<int>(Task->GetTaskType());
		const int Slot = TaskManager->IsMultipleTask() ? TypeIndex : static_cast<int>(eTaskTypeStoryline);

		if (Slot < 0 || Slot >= static_cast<int>(eTaskTypeCount))
			return false;

		return g_active_task_id[Slot] == Task->m_ID;
	}

	bool IsInfoDefined(const shared_str& InfoId)
	{
		return InfoId.size() && CInfoPortion::GetById(InfoId, true) != nullptr;
	}

	struct SQuestTemplate
	{
		xr_string Id;
		xr_string Title;
		xr_string Description;
		xr_string Target;
		xr_string Priority;
		bool Storyline = false;
	};

	bool LoadQuestTemplates(xr_vector<SQuestTemplate>& OutTemplates, xr_string& OutError)
	{
		OutTemplates.clear();
		OutError.clear();

		try
		{
			string_path configPath{};
            FS.update_path(configPath, "$game_config$", kTaskManagerConfigPath);
            CInifile Ini(configPath, true, true, false);

			for (const CInifile::Sect& Section : Ini.sections())
			{
				if (!Section.Name.size())
					continue;

				const char* SectionName = Section.Name.c_str();
				auto ReadValue = [&Ini, SectionName](const char* Key) -> xr_string
				{
					if (!Ini.line_exist(SectionName, Key))
						return {};
					const char* Value = Ini.r_string(SectionName, Key);
					return Value != nullptr ? xr_string(Value) : xr_string{};
				};

				SQuestTemplate Template;
				Template.Id = SectionName;
				Template.Title = ReadValue("title");
				Template.Description = ReadValue("descr");
				Template.Target = ReadValue("target");
				Template.Priority = ReadValue("prior");
				Template.Storyline = Ini.line_exist(SectionName, "storyline") && Ini.r_bool(SectionName, "storyline");
				OutTemplates.emplace_back(std::move(Template));
			}
		}
		catch (...)
		{
			OutTemplates.clear();
			OutError = "Failed to read misc\\task_manager.ltx (see the game log).";
			return false;
		}

		if (OutTemplates.empty())
		{
			OutError = "No task templates found in misc\\task_manager.ltx (including #include files).";
			return false;
		}

		std::sort(OutTemplates.begin(), OutTemplates.end(), [](const SQuestTemplate& Left, const SQuestTemplate& Right)
		{
			return xr_strcmp(Left.Id.c_str(), Right.Id.c_str()) < 0;
		});

		return true;
	}

	// Calls task_manager.get_task_manager():give_task(id) through the raw Lua C API so we can report
	// a script error without letting it unwind through ImGui rendering.
	bool GiveTaskTemplateViaLua(const char* TaskId, xr_string& OutError)
	{
		lua_State* L = ai().script_engine().lua();
		if (L == nullptr)
		{
			OutError = "Lua state is not available.";
			return false;
		}

		const int StackTop = lua_gettop(L);

		auto FailWith = [&OutError, L, StackTop](const char* Message) -> bool
		{
			OutError = Message;
			if (const char* LuaError = lua_tostring(L, -1))
			{
				OutError += ": ";
				OutError += LuaError;
			}
			lua_settop(L, StackTop);
			return false;
		};

		try
		{
			const luabind::object Globals = luabind::get_globals(L);
			const luabind::object Module = Globals["task_manager"];
			if (luabind::get_type(Module) != LUA_TTABLE)
				return FailWith("task_manager script is not loaded");

			const luabind::object GetManager = Module["get_task_manager"];
			if (luabind::get_type(GetManager) != LUA_TFUNCTION)
				return FailWith("task_manager.get_task_manager is not a function");

			GetManager.pushvalue();
			if (lua_pcall(L, 0, 1, 0) != 0)
				return FailWith("task_manager.get_task_manager() failed");

			if (!lua_istable(L, -1))
				return FailWith("task_manager.get_task_manager() did not return an object");

			lua_getfield(L, -1, "give_task");
			if (!lua_isfunction(L, -1))
				return FailWith("task_manager object has no give_task() function");

			lua_pushvalue(L, -2); // self
			lua_pushstring(L, TaskId);

			if (lua_pcall(L, 2, 0, 0) != 0)
				return FailWith("task_manager:give_task() failed");

			lua_settop(L, StackTop);
			return true;
		}
		catch (const std::exception& Error)
		{
			lua_settop(L, StackTop);
			OutError = "Lua call failed: ";
			OutError += Error.what();
			return false;
		}
		catch (...)
		{
			lua_settop(L, StackTop);
			OutError = "Lua call failed with an unknown error.";
			return false;
		}
	}
}

enum class EQuestActionType : u8
{
	SetTaskState,
	SetActiveTask,
	CheckObjective,
	GiveInfo,
	RemoveInfo,
	GiveTemplate
};

struct SQuestAction
{
	EQuestActionType Type = EQuestActionType::SetActiveTask;
	shared_str TaskId;
	u16 ObjectiveId = ROOT_TASK_OBJECTIVE;
	ETaskState TargetState = eTaskStateInProgress;
	xr_string Arg;      // info portion id or template id
	xr_string Title;    // one-line action description, also used as success status
	xr_string Details;  // text of the confirmation bar
};

// Level loading can construct a new registry at the same address on a loader thread.
static std::atomic<unsigned> questRegistryGeneration{0};
#ifdef DEBUG_DRAW
void QuestDebuggerNewRegistry()
{
    ++questRegistryGeneration;
}
#endif

struct CImGuiQuestEditor
{
    unsigned observedRegistry = 0;
	enum class ETab : u8
	{
		Tasks,
		InfoPortions,
		Templates
	};

	ETab ActiveTab = ETab::Tasks;

	char TaskFilter[128] = {};
	char InfoFilter[128] = {};
	char NewInfoId[128] = {};
	char TemplateFilter[128] = {};

	bool ShowInProgress = true;
	bool ShowCompleted = true;
	bool ShowFailed = true;
	bool OnlyActive = false;
	int TypeFilter = -1; // -1 = all types

	shared_str SelectedTaskId;
	u16 SelectedObjective = ROOT_TASK_OBJECTIVE;

	bool ConfirmActions = true;
	bool HasPending = false;
	SQuestAction Pending;
	xr_vector<SQuestAction> Queued;

	xr_string StatusText;
	ImVec4 StatusColor = kTextMutedColor;
	float StatusExpiresAt = 0.0f;

	xr_vector<SQuestTemplate> Templates;
	xr_string TemplatesError;
	bool TemplatesLoaded = false;

	// ---------------------------------------------------------------------
	// Helpers

	CGameTaskManager* Manager() const
	{
		if (!g_pGameLevel)
			return nullptr;
		return Level().GameTaskManager();
	}

	CGameTask* SelectedTask() const
	{
		return FindTask(Manager(), SelectedTaskId);
	}

	void SetStatus(const xr_string& Text, const ImVec4& Color)
	{
		StatusText = Text;
		StatusColor = Color;
		StatusExpiresAt = static_cast<float>(ImGui::GetTime()) + 15.0f;
	}

#include "QuestLab.inl"
#include "QuestTravel.inl"

	void ResetSelection()
	{
        lab = QuestLab{};
        travel=Travel{};
		SelectedTaskId = nullptr;
		SelectedObjective = ROOT_TASK_OBJECTIVE;
		HasPending = false;
		Pending = SQuestAction{};
		Queued.clear();
	}

	void RequestAction(const SQuestAction& Action)
	{
		if (ConfirmActions)
		{
			Pending = Action;
			HasPending = true;
		}
		else
		{
			Queued.push_back(Action);
		}
	}

	void ReloadTemplates()
	{
		TemplatesLoaded = true;
		TemplatesError.clear();
		LoadQuestTemplates(Templates, TemplatesError);
	}

	SQuestAction MakeStateAction(const CGameTask* Task, const u16 ObjectiveId, const ETaskState State)
	{
		SQuestAction Action;
		Action.Type = EQuestActionType::SetTaskState;
		Action.TaskId = Task->m_ID;
		Action.ObjectiveId = ObjectiveId;
		Action.TargetState = State;

		const char* Verb = "Set In progress";
		const char* Target = "In progress";
		if (State == eTaskStateCompleted)
		{
			Verb = "Complete";
			Target = "Completed";
		}
		else if (State == eTaskStateFail)
		{
			Verb = "Fail";
			Target = "Failed";
		}

		xr_string Subject;
		if (ObjectiveId == ROOT_TASK_OBJECTIVE)
			Subject = xr_string("task \"") + Task->m_ID.c_str() + "\"";
		else
			Subject = xr_string("objective #") + std::to_string(static_cast<unsigned>(ObjectiveId)).c_str() + " of task \"" + Task->m_ID.c_str() + "\"";

		Action.Title = xr_string(Verb) + " " + Subject;
		Action.Details = xr_string("Set ") + Subject + " to " + Target + ". Normal game callbacks, infos and Lua actions run.";
		if (State == eTaskStateInProgress)
			Action.Details += " Reopening does not restore removed map markers or consumed rewards; dynamic tasks may have already released their task_manager completion handler.";

		return Action;
	}

	SQuestAction MakeActiveAction(const CGameTask* Task, const u16 ObjectiveId)
	{
		SQuestAction Action;
		Action.Type = EQuestActionType::SetActiveTask;
		Action.TaskId = Task->m_ID;
		Action.ObjectiveId = ObjectiveId;

		if (ObjectiveId == ROOT_TASK_OBJECTIVE)
			Action.Title = xr_string("Make task \"") + Task->m_ID.c_str() + "\" active (keep its current objective)";
		else
			Action.Title = xr_string("Make objective #") + std::to_string(static_cast<unsigned>(ObjectiveId)).c_str() + " of task \"" + Task->m_ID.c_str() + "\" active";

		Action.Details = "Switch the active task/objective for the HUD and map pointer. Only in-progress tasks and objectives should be made active.";
		return Action;
	}

	SQuestAction MakeCheckAction(const CGameTask* Task, const u16 ObjectiveId)
	{
		SQuestAction Action;
		Action.Type = EQuestActionType::CheckObjective;
		Action.TaskId = Task->m_ID;
		Action.ObjectiveId = ObjectiveId;
		Action.Title = xr_string("Run condition check for objective #") + std::to_string(static_cast<unsigned>(ObjectiveId)).c_str() + " of task \"" + Task->m_ID.c_str() + "\"";
		Action.Details = "Call SGameTaskObjective::UpdateState() now (the same check the game runs in CGameTaskManager::UpdateTasks). If a condition is met the manager switches the objective to Completed/Failed and runs its callbacks.";
		return Action;
	}

	SQuestAction MakeInfoAction(const bool bGive, const xr_string& InfoId)
	{
		SQuestAction Action;
		Action.Type = bGive ? EQuestActionType::GiveInfo : EQuestActionType::RemoveInfo;
		Action.Arg = InfoId;

		if (bGive)
		{
			Action.Title = xr_string("Give info portion \"") + InfoId + "\"";
			Action.Details = "Grant this info portion to the actor with TransferInfo(add=true). Its script actions run (may start dialogs, tasks and change items).";
		}
		else
		{
			Action.Title = xr_string("Revoke info portion \"") + InfoId + "\"";
			Action.Details = "Remove this info portion from the actor with TransferInfo(add=false). Script actions registered on removal are not called by the engine.";
		}

		return Action;
	}

	SQuestAction MakeTemplateAction(const SQuestTemplate& Template)
	{
		SQuestAction Action;
		Action.Type = EQuestActionType::GiveTemplate;
		Action.Arg = Template.Id;
		Action.Title = xr_string("Give task template \"") + Template.Id + "\"";
		Action.Details = "Call Lua task_manager.get_task_manager():give_task(id) - the normal dynamic quest path: the task, map target, Lua checks and rewards are set up by task_manager.";
		return Action;
	}

	// ---------------------------------------------------------------------
	// Action execution (queued so iteration over the task list is never invalidated while drawing)

	void ExecuteQueued()
	{
		if (Queued.empty())
			return;

		xr_vector<SQuestAction> Actions;
		Actions.swap(Queued);

		for (const SQuestAction& Action : Actions)
		{
			try
			{
				ExecuteAction(Action);
			}
			catch (const std::exception& Error)
			{
				SetStatus(xr_string("Action failed: ") + Error.what(), kStateFailedColor);
			}
			catch (...)
			{
				SetStatus("Action failed with an unknown exception (see the game log).", kStateFailedColor);
			}
		}
	}

	void ExecuteAction(const SQuestAction& Action)
	{
		CGameTaskManager* TaskManager = Manager();
		if (TaskManager == nullptr)
			return;

		switch (Action.Type)
		{
		case EQuestActionType::SetTaskState:
		{
			CGameTask* Task = FindTask(TaskManager, Action.TaskId);
			if (Task == nullptr)
			{
				SetStatus(xr_string("Task \"") + Action.TaskId.c_str() + "\" is no longer in the task list.", kStateFailedColor);
				break;
			}
			if (Action.ObjectiveId >= Task->GetObjectivesCount())
			{
				SetStatus("Objective index is out of range - task changed while waiting for confirmation.", kStateFailedColor);
				break;
			}

			TaskManager->SetTaskState(Task, Action.TargetState, Action.ObjectiveId);
			SetStatus(Action.Title + " - done.", kTextSuccessColor);
			break;
		}
		case EQuestActionType::SetActiveTask:
		{
			CGameTask* Task = FindTask(TaskManager, Action.TaskId);
			if (Task == nullptr)
			{
				SetStatus(xr_string("Task \"") + Action.TaskId.c_str() + "\" is no longer in the task list.", kStateFailedColor);
				break;
			}
			if (Action.ObjectiveId >= Task->GetObjectivesCount())
			{
				SetStatus("Objective index is out of range - task changed while waiting for confirmation.", kStateFailedColor);
				break;
			}

			if (Action.ObjectiveId == ROOT_TASK_OBJECTIVE)
				TaskManager->SetActiveTask(Task);
			else
				TaskManager->SetActiveTask(Task, Action.ObjectiveId);

			SetStatus(Action.Title + " - done.", kTextSuccessColor);
			break;
		}
		case EQuestActionType::CheckObjective:
		{
			CGameTask* Task = FindTask(TaskManager, Action.TaskId);
			if (Task == nullptr)
			{
				SetStatus(xr_string("Task \"") + Action.TaskId.c_str() + "\" is no longer in the task list.", kStateFailedColor);
				break;
			}
			if (Action.ObjectiveId >= Task->GetObjectivesCount())
			{
				SetStatus("Objective index is out of range - task changed while waiting for confirmation.", kStateFailedColor);
				break;
			}

			SGameTaskObjective& Objective = Task->Objective(Action.ObjectiveId);
			const ETaskState Before = Objective.GetTaskState();
			const ETaskState After = Objective.UpdateState();

			if (After != Before)
			{
				TaskManager->SetTaskState(Task, After, Action.ObjectiveId);
				SetStatus(xr_string("Condition check changed the objective state: ") + TaskStateName(Before) + " -> " + TaskStateName(After), kTextSuccessColor);
			}
			else
			{
				SetStatus(xr_string("Condition check: state unchanged (") + TaskStateName(Before) + ").", kTextMutedColor);
			}
			break;
		}
		case EQuestActionType::GiveInfo:
		{
			const shared_str InfoId(Action.Arg.c_str());
			if (!IsInfoDefined(InfoId))
			{
				SetStatus(xr_string("Info portion \"") + Action.Arg + "\" is not defined in configs - not granted (TransferInfo would fail).", kStateFailedColor);
				break;
			}
			if (Actor()->HasInfo(InfoId))
			{
				SetStatus(xr_string("Info portion \"") + Action.Arg + "\" is already known by the actor.", kStateInProgressColor);
				break;
			}

			Actor()->TransferInfo(InfoId, true);
			SetStatus(Action.Title + " - done.", kTextSuccessColor);
			break;
		}
		case EQuestActionType::RemoveInfo:
		{
			const shared_str InfoId(Action.Arg.c_str());
			if (!InfoId.size() || !Actor()->HasInfo(InfoId))
			{
				SetStatus(xr_string("Info portion \"") + Action.Arg + "\" is not known by the actor.", kStateInProgressColor);
				break;
			}

			Actor()->TransferInfo(InfoId, false);
			SetStatus(Action.Title + " - done.", kTextSuccessColor);
			break;
		}
		case EQuestActionType::GiveTemplate:
		{
			const shared_str TemplateId(Action.Arg.c_str());
			if (FindTask(TaskManager, TemplateId) != nullptr)
			{
				SetStatus(xr_string("A task with id \"") + Action.Arg + "\" is already in the actor's task list - giving it again could corrupt the list.", kStateFailedColor);
				break;
			}

			xr_string Error;
			if (!GiveTaskTemplateViaLua(Action.Arg.c_str(), Error))
			{
				SetStatus(xr_string("give_task failed for \"") + Action.Arg + "\": " + Error, kStateFailedColor);
				break;
			}

			SelectedTaskId = TemplateId;
			SelectedObjective = ROOT_TASK_OBJECTIVE;
			SetStatus(Action.Title + " - done. It is in the Tasks tab now.", kTextSuccessColor);
			break;
		}
		}
	}

	// ---------------------------------------------------------------------
	// Common UI pieces

	void DrawPendingActionBar()
	{
		ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.22f, 0.18f, 0.05f, 0.75f));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 6.0f));

		if (ImGui::BeginChild("##QuestPendingAction", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding))
		{
			ImGui::TextColored(kTextWarningColor, "Confirm action");
			ImGui::TextWrapped("%s", Pending.Details.c_str());

			if (ImGui::Button(DevText("Apply##QuestPendingAction")))
			{
				Queued.push_back(Pending);
				Pending = SQuestAction{};
				HasPending = false;
			}
			ImGui::SameLine();
			if (ImGui::Button(DevText("Cancel##QuestPendingAction")))
			{
				Pending = SQuestAction{};
				HasPending = false;
			}
		}
		ImGui::EndChild();

		ImGui::PopStyleVar();
		ImGui::PopStyleColor();
		ImGui::Spacing();
	}

	void DrawStatusLine(const float Now)
	{
		if (StatusText.empty() || Now > StatusExpiresAt)
			return;

		ImGui::PushStyleColor(ImGuiCol_Text, StatusColor);
		ImGui::TextWrapped("%s", StatusText.c_str());
		ImGui::PopStyleColor();
		ImGui::Spacing();
	}

	// ---------------------------------------------------------------------
	// Tasks tab

	bool TaskMatchesFilter(CGameTask* Task, const xr_string& Needle) const
	{
		if (Needle.empty())
			return true;

		if (ContainsIgnoreCase(Task->m_ID.c_str(), Needle))
			return true;
		if (ContainsIgnoreCase(Localize(Task->m_Title), Needle))
			return true;
		if (ContainsIgnoreCase(Localize(Task->m_Description), Needle))
			return true;

		const u16 ObjectiveCount = Task->GetObjectivesCount();
		for (u16 i = 1; i < ObjectiveCount; ++i)
		{
			if (ContainsIgnoreCase(Localize(Task->Objective(i).m_Description), Needle))
				return true;
		}

		return false;
	}

	void DrawTaskFilters(const u32 StateCounts[3], const u32 Showing, const u32 Total)
	{
		ImGui::SetNextItemWidth(-1.0f);
		ImGui::InputTextWithHint("##QuestTaskFilter", DevText("Search id, title, description or objective text"), TaskFilter, IM_ARRAYSIZE(TaskFilter));

		ImGui::Checkbox(DevText("In progress##QuestStateFilter"), &ShowInProgress);
		ImGui::SameLine();
		ImGui::Checkbox(DevText("Completed##QuestStateFilter"), &ShowCompleted);
		ImGui::SameLine();
		ImGui::Checkbox(DevText("Failed##QuestStateFilter"), &ShowFailed);

		const char* TypeLabels[] = { "All types", "Storyline", "Additional", "Insignificant" };
		const int TypeLabelIndex = TypeFilter >= 0 && TypeFilter < 3 ? TypeFilter + 1 : 0;

		ImGui::SetNextItemWidth(140.0f);
		if (ImGui::BeginCombo("##QuestTypeFilter", TypeLabels[TypeLabelIndex]))
		{
			for (int i = 0; i < IM_ARRAYSIZE(TypeLabels); ++i)
			{
				if (ImGui::Selectable(TypeLabels[i], TypeLabelIndex == i))
					TypeFilter = i - 1;
			}
			ImGui::EndCombo();
		}
		ImGui::SameLine();
		ImGui::Checkbox(DevText("Active only##QuestTaskFilter"), &OnlyActive);

		ImGui::Text("Showing %u of %u  (in progress %u, completed %u, failed %u)", Showing, Total,
			StateCounts[eTaskStateInProgress], StateCounts[eTaskStateCompleted], StateCounts[eTaskStateFail]);
		ImGui::SameLine();
		if (ImGui::SmallButton(DevText("Reset filters##QuestTaskFilter")))
		{
			TaskFilter[0] = '\0';
			ShowInProgress = true;
			ShowCompleted = true;
			ShowFailed = true;
			OnlyActive = false;
			TypeFilter = -1;
		}
	}

	void DrawTaskList(CGameTaskManager* TaskManager)
	{
		vGameTasks& Tasks = TaskManager->GetGameTasks();
		u32 StateCounts[3] = { 0, 0, 0 };
		for (const SGameTaskKey& Key : Tasks)
		{
			CGameTask* Task = Key.getGameTask();
			if (Task == nullptr)
				continue;
			const int StateIndex = static_cast<int>(Task->GetTaskState());
			if (StateIndex >= 0 && StateIndex < 3)
				++StateCounts[StateIndex];
		}

		const xr_string Needle = Trim(TaskFilter);
		xr_vector<CGameTask*> Matching;
		Matching.reserve(Tasks.size());

		for (const SGameTaskKey& Key : Tasks)
		{
			CGameTask* Task = Key.getGameTask();
			if (Task == nullptr)
				continue;

			const ETaskState State = Task->GetTaskState();
			if (State == eTaskStateInProgress && !ShowInProgress)
				continue;
			if (State == eTaskStateCompleted && !ShowCompleted)
				continue;
			if (State == eTaskStateFail && !ShowFailed)
				continue;
			if (TypeFilter >= 0 && static_cast<int>(Task->GetTaskType()) != TypeFilter)
				continue;
			if (OnlyActive && !IsTaskActive(TaskManager, Task))
				continue;
			if (!TaskMatchesFilter(Task, Needle))
				continue;

			Matching.push_back(Task);
		}

		DrawTaskFilters(StateCounts, static_cast<u32>(Matching.size()), static_cast<u32>(Tasks.size()));
		ImGui::Separator();

		if (Matching.empty())
		{
			ImGui::TextDisabled(DevText("No tasks match the current filters."));
			return;
		}

		const ImGuiTableFlags TableFlags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
			ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings;

		if (ImGui::BeginTable("##QuestTaskTable", 3, TableFlags, ImVec2(0.0f, -1.0f)))
		{
			ImGui::TableSetupScrollFreeze(0, 1);
			ImGui::TableSetupColumn(DevText("State"), ImGuiTableColumnFlags_WidthFixed, 112.0f);
			ImGui::TableSetupColumn(DevText("Task id"), ImGuiTableColumnFlags_WidthStretch, 1.15f);
			ImGui::TableSetupColumn(DevText("Title"), ImGuiTableColumnFlags_WidthStretch, 1.0f);
			ImGui::TableHeadersRow();

			for (CGameTask* Task : Matching)
			{
				ImGui::PushID(Task);
				ImGui::TableNextRow();

				const bool bSelected = SelectedTaskId == Task->m_ID;
				const bool bActive = IsTaskActive(TaskManager, Task);
				const ETaskState State = Task->GetTaskState();

				ImGui::TableSetColumnIndex(0);
				if (ImGui::Selectable("##QuestTaskRow", bSelected, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap))
				{
					if (SelectedTaskId != Task->m_ID)
					{
						SelectedTaskId = Task->m_ID;
						SelectedObjective = ROOT_TASK_OBJECTIVE;
					}
				}
				ImGui::SameLine();
				ImGui::TextColored(TaskStateColor(State), "%s%s", bActive ? "> " : "", TaskStateName(State));

				ImGui::TableSetColumnIndex(1);
				ImGui::TextUnformatted(Task->m_ID.c_str());
				if (ImGui::IsItemHovered())
					ImGui::SetTooltip("%s", Task->m_ID.c_str());

				ImGui::TableSetColumnIndex(2);
				const xr_string Title = Localize(Task->m_Title);
				ImGui::TextUnformatted(Title.empty() ? "-" : Title.c_str());
				if (ImGui::IsItemHovered() && !Title.empty())
					ImGui::SetTooltip("%s", Title.c_str());

				ImGui::PopID();
			}

			ImGui::EndTable();
		}
	}

	void DrawConditionInfos(const char* Label, const xr_vector<shared_str>& Infos)
	{
		if (Infos.empty())
			return;

		ImGui::PushID(Label);
		ImGui::TextDisabled("%s:", Label);
		for (size_t i = 0; i < Infos.size(); ++i)
		{
			const shared_str& Info = Infos[i];
			ImGui::PushID(static_cast<int>(i));

			const bool bKnown = Actor()->HasInfo(Info);
			const bool bDefined = IsInfoDefined(Info);

			ImGui::Bullet();
			ImGui::SameLine();
			ImGui::TextColored(bKnown ? kStateCompletedColor : (bDefined ? kTextMutedColor : kStateFailedColor), "%s",
				bKnown ? "[has]" : (bDefined ? "[missing]" : "[undefined]"));
			ImGui::SameLine();
			ImGui::TextUnformatted(Info.c_str());
			ImGui::SameLine();

			if (bKnown)
			{
				if (ImGui::SmallButton(DevText("Revoke##QuestConditionInfo")))
					RequestAction(MakeInfoAction(false, Info.c_str()));
			}
			else if (bDefined)
			{
				if (ImGui::SmallButton(DevText("Grant##QuestConditionInfo")))
					RequestAction(MakeInfoAction(true, Info.c_str()));
			}
			else
			{
				ImGui::TextDisabled("(not defined in info portion configs)");
			}

			ImGui::PopID();
		}
		ImGui::PopID();
	}

	void DrawNameList(const char* Label, const xr_vector<shared_str>& Names)
	{
		if (Names.empty())
			return;

		ImGui::TextDisabled("%s:", Label);
		for (const shared_str& Name : Names)
		{
			ImGui::Bullet();
			ImGui::SameLine();
			ImGui::TextUnformatted(Name.c_str());
		}
	}

	void CopyTaskReport(const CGameTask* Task)
	{
		xr_string Report;
		Report += "task: "; Report += Task->m_ID.c_str(); Report += "\n";
		Report += "title: "; Report += Localize(Task->m_Title); Report += "\n";
		Report += "state: "; Report += TaskStateName(Task->GetTaskState()); Report += "\n";
		Report += "type: "; Report += TaskTypeName(Task->GetTaskType()); Report += "\n";
		Report += "priority: "; Report += std::to_string(Task->m_priority).c_str(); Report += "\n";
		Report += "description:\n"; Report += Localize(Task->m_Description); Report += "\n";

		xr_string ObjectivesReport;
		const u16 ObjectiveCount = Task->GetObjectivesCount();
		for (u16 i = 0; i < ObjectiveCount; ++i)
		{
			const SGameTaskObjective& Objective = Task->Objective(i);
			ObjectivesReport += "  #"; ObjectivesReport += std::to_string(static_cast<unsigned>(i)).c_str();
			ObjectivesReport += " ["; ObjectivesReport += TaskStateName(Objective.GetTaskState()); ObjectivesReport += "] ";
			ObjectivesReport += Localize(Objective.m_Description); ObjectivesReport += "\n";
		}
		Report += "objectives:\n"; Report += ObjectivesReport;

		ImGui::SetClipboardText(Report.c_str());
		SetStatus("Task report copied to clipboard.", kTextSuccessColor);
	}

	void DrawTaskDetails(CGameTask* Task, CGameTaskManager* TaskManager)
	{
		if (Task == nullptr)
		{
			ImGui::TextDisabled("Select a task in the list to inspect it.");
			ImGui::Spacing();
			ImGui::TextWrapped("The list contains the actor's task registry: in-progress, completed and failed tasks. Choose a task to see its objectives, conditions and debug actions. Nothing is changed until an action is confirmed.");
			return;
		}

		const u16 ObjectivesCount = Task->GetObjectivesCount();
		if (SelectedObjective >= ObjectivesCount)
			SelectedObjective = ROOT_TASK_OBJECTIVE;

		const ETaskState State = Task->GetTaskState();
		const xr_string Title = Localize(Task->m_Title);
		ImGui::SeparatorText(Title.empty() ? Task->m_ID.c_str() : Title.c_str());

		ImGui::TextDisabled("ID");
		ImGui::SameLine();
		ImGui::TextUnformatted(Task->m_ID.c_str());
		ImGui::SameLine();
		if (ImGui::SmallButton(DevText("Copy id##QuestTask")))
			ImGui::SetClipboardText(Task->m_ID.c_str());
		ImGui::SameLine();
		if (ImGui::SmallButton(DevText("Copy report##QuestTask")))
			CopyTaskReport(Task);

		ImGui::TextColored(TaskStateColor(State), "%s", TaskStateName(State));
		ImGui::SameLine();
		ImGui::TextDisabled("|");
		ImGui::SameLine();
		ImGui::TextUnformatted(TaskTypeName(Task->GetTaskType()));
		ImGui::SameLine();
		ImGui::TextDisabled("| priority %u", Task->m_priority);
		if (IsTaskActive(TaskManager, Task))
		{
			ImGui::SameLine();
			ImGui::TextColored(kTextAccentColor, "| ACTIVE");
		}

		ImGui::Text("Objectives: %u   Active objective: #%u   %s   %s",
			static_cast<unsigned>(Task->GetObjectivesCount(true)), static_cast<unsigned>(Task->ActiveObjectiveIdx()),
			Task->HasActiveMapTarget() ? "has map target" : "no map target",
			Task->m_read ? "read" : "unread");

		const ALife::_TIME_ID Now = Level().GetGameTime();
		if (Task->m_ReceiveTime > 0)
			ImGui::Text("Received: %s", GameTimeText(Task->m_ReceiveTime).c_str());
		if (Task->m_FinishTime > 0)
		{
			ImGui::SameLine();
			ImGui::TextDisabled("| finished: %s", GameTimeText(Task->m_FinishTime).c_str());
		}
		if (Task->m_TimeToComplete > Task->m_ReceiveTime)
		{
			if (Now > Task->m_TimeToComplete)
				ImGui::TextColored(kStateFailedColor, "Time limit expired (%s).", GameTimeText(Task->m_TimeToComplete).c_str());
			else
				ImGui::Text("Time left: %s  (deadline: %s)", GameTimePeriodText(Now, Task->m_TimeToComplete).c_str(), GameTimeText(Task->m_TimeToComplete).c_str());
		}

		const xr_string Description = Localize(Task->m_Description);
		if (!Description.empty())
		{
			ImGui::Spacing();
			ImGui::TextWrapped("%s", Description.c_str());
		}

		ImGui::Spacing();
		ImGui::SeparatorText(DevText("Objectives"));
		ImGui::TextDisabled("Select a row to inspect and change that objective. #0 is the task itself.");

		if (ImGui::BeginTable("##QuestObjectives", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings))
		{
			ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 28.0f);
			ImGui::TableSetupColumn(DevText("State"), ImGuiTableColumnFlags_WidthFixed, 96.0f);
			ImGui::TableSetupColumn(DevText("Act"), ImGuiTableColumnFlags_WidthFixed, 34.0f);
			ImGui::TableSetupColumn(DevText("Text"), ImGuiTableColumnFlags_WidthStretch);
			ImGui::TableHeadersRow();

			for (u16 i = 0; i < ObjectivesCount; ++i)
			{
				const SGameTaskObjective& Objective = Task->Objective(i);
				ImGui::PushID(static_cast<int>(i));
				ImGui::TableNextRow();
				ImGui::TableSetColumnIndex(0);

				char IndexLabel[16];
				xr_sprintf(IndexLabel, sizeof(IndexLabel), "%u", static_cast<unsigned>(i));
				if (ImGui::Selectable(IndexLabel, SelectedObjective == i, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap))
					SelectedObjective = i;

				ImGui::TableSetColumnIndex(1);
				ImGui::TextColored(TaskStateColor(Objective.GetTaskState()), "%s", TaskStateName(Objective.GetTaskState()));

				ImGui::TableSetColumnIndex(2);
				if (Task->ActiveObjectiveIdx() == i)
					ImGui::TextColored(kTextAccentColor, "yes");
				else
					ImGui::TextDisabled("-");

				ImGui::TableSetColumnIndex(3);
				const xr_string ObjectiveText = Localize(Objective.m_Description);
				if (ObjectiveText.empty())
					ImGui::TextDisabled("(no text)");
				else
					ImGui::TextUnformatted(ObjectiveText.c_str());
				if (ImGui::IsItemHovered() && !ObjectiveText.empty())
					ImGui::SetTooltip("%s", ObjectiveText.c_str());

				ImGui::PopID();
			}

			ImGui::EndTable();
		}

		const SGameTaskObjective& Objective = Task->Objective(SelectedObjective);
		const ETaskState ObjectiveState = Objective.GetTaskState();

		ImGui::Spacing();
		ImGui::SeparatorText(SelectedObjective == ROOT_TASK_OBJECTIVE ? "Selected: objective #0 (the task itself)" : "Selected: sub-objective");
		if (SelectedObjective != ROOT_TASK_OBJECTIVE)
		{
			const xr_string ObjectiveText = Localize(Objective.m_Description);
			if (!ObjectiveText.empty())
				ImGui::TextWrapped("%s", ObjectiveText.c_str());
		}

		if (Objective.m_map_location.size())
		{
			if (Objective.m_map_object_id != u16(-1))
				ImGui::Text("Map location: %s   object id: %u", Objective.m_map_location.c_str(), static_cast<unsigned>(Objective.m_map_object_id));
			else
				ImGui::Text("Map location: %s   (object id is not set)", Objective.m_map_location.c_str());
			if (Objective.m_map_hint.size())
				ImGui::TextDisabled("Map hint: %s", Localize(Objective.m_map_hint).c_str());
		}
		else
		{
			ImGui::TextDisabled(DevText("No map location on this objective."));
		}

		if (Objective.m_article_id.size())
			ImGui::TextDisabled("Article: %s", Objective.m_article_id.c_str());

		ImGui::Spacing();
		ImGui::SeparatorText(DevText("Conditions and effects"));

		const xr_vector<shared_str>& CompleteInfos = Objective.GetCompleteInfos();
		const xr_vector<shared_str>& FailInfos = Objective.GetFailInfos();
		const SScriptTaskHelper& Helper = Objective.GetScriptHelper();

		if (CompleteInfos.empty() && FailInfos.empty() &&
			Helper.m_s_complete_lua_functions.empty() && Helper.m_s_fail_lua_functions.empty() &&
			Helper.m_s_lua_functions_on_complete.empty() && Helper.m_s_lua_functions_on_fail.empty() &&
			Objective.GetInfosOnComplete().empty() && Objective.GetInfosOnFail().empty())
		{
			ImGui::TextDisabled(DevText("No conditions or effects are defined for this objective."));
		}
		else
		{
			DrawConditionInfos("Completes when the actor has all infos", CompleteInfos);
			DrawConditionInfos("Fails when the actor has all infos", FailInfos);
			DrawNameList("Complete check (Lua)", Helper.m_s_complete_lua_functions);
			DrawNameList("Fail check (Lua)", Helper.m_s_fail_lua_functions);
			DrawNameList("Sets infos on complete", Objective.GetInfosOnComplete());
			DrawNameList("Calls Lua on complete", Helper.m_s_lua_functions_on_complete);
			DrawNameList("Sets infos on fail", Objective.GetInfosOnFail());
			DrawNameList("Calls Lua on fail", Helper.m_s_lua_functions_on_fail);
		}

		ImGui::Spacing();
		ImGui::Separator();
		ImGui::TextDisabled("Debug state for the selected objective (normal game callbacks run):");

		if (ImGui::Button(DevText("Complete##QuestObjective")))
			RequestAction(MakeStateAction(Task, SelectedObjective, eTaskStateCompleted));
		ImGui::SameLine();
		if (ImGui::Button(DevText("Fail##QuestObjective")))
			RequestAction(MakeStateAction(Task, SelectedObjective, eTaskStateFail));
		ImGui::SameLine();
		if (ImGui::Button(DevText("Set In progress##QuestObjective")))
			RequestAction(MakeStateAction(Task, SelectedObjective, eTaskStateInProgress));
		ImGui::SameLine();

		ImGui::BeginDisabled(ObjectiveState != eTaskStateInProgress);
		if (ImGui::Button(DevText("Force check##QuestObjective")))
			RequestAction(MakeCheckAction(Task, SelectedObjective));
		ImGui::SetItemTooltip("Call UpdateState() for this objective now.");
		ImGui::EndDisabled();

		const bool bCanActivate = Task->GetTaskState() == eTaskStateInProgress && ObjectiveState == eTaskStateInProgress;
		ImGui::BeginDisabled(!bCanActivate);
		if (ImGui::Button(DevText("Make active##QuestObjective")))
			RequestAction(MakeActiveAction(Task, SelectedObjective));
		ImGui::SetItemTooltip("Make this task/objective active for the HUD and map pointer (task and objective must be In progress).");
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::TextDisabled("Make active needs the task and this objective to be In progress.");
	}

	void DrawTasksTab(CGameTaskManager* TaskManager)
	{
		CGameTask* Task = SelectedTask();
		if (Task == nullptr && SelectedTaskId.size())
		{
			// The selected task disappeared (reload, level change or lua cleanup).
			SelectedTaskId = nullptr;
			SelectedObjective = ROOT_TASK_OBJECTIVE;
		}
		if (Task != nullptr && SelectedObjective >= Task->GetObjectivesCount())
			SelectedObjective = ROOT_TASK_OBJECTIVE;

		const float AvailableWidth = ImGui::GetContentRegionAvail().x;
		const float ListWidth = std::clamp(AvailableWidth * 0.43f, 340.0f, 620.0f);

		ImGui::BeginChild("##QuestTaskListPane", ImVec2(ListWidth, 0.0f), ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeX);
		DrawTaskList(TaskManager);
		ImGui::EndChild();

		ImGui::SameLine();

		ImGui::BeginChild("##QuestTaskDetailsPane", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders);
		DrawTaskDetails(Task, TaskManager);
		ImGui::EndChild();
	}

	// ---------------------------------------------------------------------
	// Info portions tab

	void DrawInfoTab()
	{
		CActor* ActorPtr = Actor();
		if (ActorPtr == nullptr || ActorPtr->m_known_info_registry == nullptr)
			return;

		const KNOWN_INFO_VECTOR& KnownInfos = ActorPtr->m_known_info_registry->registry().objects();

		ImGui::Text("Actor knows %u info portions.", static_cast<unsigned>(KnownInfos.size()));

		ImGui::SeparatorText(DevText("Give an info portion by id"));
		ImGui::SetNextItemWidth(360.0f);
		ImGui::InputTextWithHint("##QuestNewInfoId", "info portion id (for example: zat_b14_learn_about_strange_occurrence)", NewInfoId, IM_ARRAYSIZE(NewInfoId));
		ImGui::SameLine();

		const xr_string EnteredId = Trim(NewInfoId);
		const bool bEntered = !EnteredId.empty();
		const shared_str EnteredInfo(EnteredId.c_str());
		const bool bDefined = bEntered && IsInfoDefined(EnteredInfo);
		const bool bAlreadyKnown = bEntered && ActorPtr->HasInfo(EnteredInfo);
		const bool bCanAdd = bEntered && bDefined && !bAlreadyKnown;

		ImGui::BeginDisabled(!bCanAdd);
		if (ImGui::Button(DevText("Give info##QuestNewInfo")))
			RequestAction(MakeInfoAction(true, EnteredId.c_str()));
		ImGui::EndDisabled();

		if (!bEntered)
			ImGui::TextDisabled("Type an info portion id. Only ids defined in info portion configs can be granted safely.");
		else if (bAlreadyKnown)
			ImGui::TextColored(kStateCompletedColor, "The actor already knows \"%s\".", EnteredId.c_str());
		else if (!bDefined)
			ImGui::TextColored(kStateFailedColor, "\"%s\" is not defined in info portion configs - refusing to grant (TransferInfo would fail).", EnteredId.c_str());
		else
			ImGui::TextColored(kTextSuccessColor, "\"%s\" is defined in configs. Granting runs its script actions.", EnteredId.c_str());

		ImGui::Spacing();
		ImGui::SeparatorText(DevText("Known info portions"));
		ImGui::SetNextItemWidth(360.0f);
		ImGui::InputTextWithHint("##QuestKnownInfoFilter", DevText("Filter known info portions by id"), InfoFilter, IM_ARRAYSIZE(InfoFilter));

		const xr_string Needle = Trim(InfoFilter);
		xr_vector<const INFO_DATA*> Matching;
		Matching.reserve(KnownInfos.size());
		for (const INFO_DATA& Info : KnownInfos)
		{
			if (ContainsIgnoreCase(Info.info_id.c_str(), Needle))
				Matching.push_back(&Info);
		}
		std::sort(Matching.begin(), Matching.end(), [](const INFO_DATA* Left, const INFO_DATA* Right)
		{
			return xr_strcmp(Left->info_id.c_str(), Right->info_id.c_str()) < 0;
		});

		ImGui::Text("Showing %u of %u known info portions.", static_cast<unsigned>(Matching.size()), static_cast<unsigned>(KnownInfos.size()));

		if (Matching.empty())
		{
			ImGui::TextDisabled(KnownInfos.empty() ? "The actor knows no info portions." : "No known info portions match the filter.");
			return;
		}

		const ImGuiTableFlags TableFlags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
			ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings;

		if (ImGui::BeginTable("##QuestKnownInfoTable", 3, TableFlags, ImVec2(0.0f, -1.0f)))
		{
			ImGui::TableSetupScrollFreeze(0, 1);
			ImGui::TableSetupColumn(DevText("Info portion id"), ImGuiTableColumnFlags_WidthStretch);
			ImGui::TableSetupColumn(DevText("Received"), ImGuiTableColumnFlags_WidthFixed, 160.0f);
			ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 72.0f);
			ImGui::TableHeadersRow();

			for (size_t i = 0; i < Matching.size(); ++i)
			{
				const INFO_DATA* Info = Matching[i];
				ImGui::PushID(static_cast<int>(i));
				ImGui::TableNextRow();

				ImGui::TableSetColumnIndex(0);
				ImGui::TextUnformatted(Info->info_id.c_str());

				ImGui::TableSetColumnIndex(1);
				ImGui::TextUnformatted(GameTimeText(Info->receive_time).c_str());

				ImGui::TableSetColumnIndex(2);
				if (ImGui::SmallButton(DevText("Revoke##QuestKnownInfo")))
					RequestAction(MakeInfoAction(false, Info->info_id.c_str()));

				ImGui::PopID();
			}

			ImGui::EndTable();
		}
	}

	// ---------------------------------------------------------------------
	// Task templates tab

	void DrawTemplatesTab(CGameTaskManager* TaskManager)
	{
		if (!TemplatesLoaded)
			ReloadTemplates();

		ImGui::TextWrapped("Task templates come from %s (including its #include files). Giving a template calls Lua task_manager.get_task_manager():give_task(id) - the normal dynamic quest path: the task, its target, Lua checks and rewards are set up by task_manager.", kTaskManagerConfigPath);

		if (ImGui::Button(DevText("Reload templates##QuestTemplates")))
			ReloadTemplates();
		ImGui::SameLine();
		if (ImGui::Button(DevText("Clear filter##QuestTemplates")))
			TemplateFilter[0] = '\0';
		ImGui::SameLine();
		ImGui::SetNextItemWidth(360.0f);
		ImGui::InputTextWithHint("##QuestTemplateFilter", DevText("Search template id, title, description or target"), TemplateFilter, IM_ARRAYSIZE(TemplateFilter));

		if (!TemplatesError.empty())
			ImGui::TextColored(kStateFailedColor, "%s", TemplatesError.c_str());

		const xr_string Needle = Trim(TemplateFilter);
		xr_vector<const SQuestTemplate*> Matching;
		Matching.reserve(Templates.size());
		for (const SQuestTemplate& Template : Templates)
		{
			if (Needle.empty())
			{
				Matching.push_back(&Template);
				continue;
			}
			const xr_string TemplateTitle = Template.Title.empty() ? xr_string() : Localize(shared_str(Template.Title.c_str()));
			const xr_string TemplateDescription = Template.Description.empty() ? xr_string() : Localize(shared_str(Template.Description.c_str()));
			if (ContainsIgnoreCase(Template.Id, Needle) || ContainsIgnoreCase(TemplateTitle, Needle) ||
				ContainsIgnoreCase(TemplateDescription, Needle) || ContainsIgnoreCase(Template.Target, Needle))
				Matching.push_back(&Template);
		}

		ImGui::Text("%u templates in config, showing %u.", static_cast<unsigned>(Templates.size()), static_cast<unsigned>(Matching.size()));

		if (Matching.empty())
		{
			if (Templates.empty())
				ImGui::TextDisabled("Template list is empty. Check the error above or press \"Reload templates\".");
			else
				ImGui::TextDisabled(DevText("No templates match the filter."));
			return;
		}

		const ImGuiTableFlags TableFlags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
			ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings;

		if (ImGui::BeginTable("##QuestTemplatesTable", 6, TableFlags, ImVec2(0.0f, -1.0f)))
		{
			ImGui::TableSetupScrollFreeze(0, 1);
			ImGui::TableSetupColumn(DevText("Template id"), ImGuiTableColumnFlags_WidthStretch, 1.25f);
			ImGui::TableSetupColumn(DevText("Title"), ImGuiTableColumnFlags_WidthStretch, 1.0f);
			ImGui::TableSetupColumn(DevText("Type"), ImGuiTableColumnFlags_WidthFixed, 76.0f);
			ImGui::TableSetupColumn(DevText("Prio"), ImGuiTableColumnFlags_WidthFixed, 44.0f);
			ImGui::TableSetupColumn(DevText("In task list"), ImGuiTableColumnFlags_WidthFixed, 150.0f);
			ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 64.0f);
			ImGui::TableHeadersRow();

			for (const SQuestTemplate* Template : Matching)
			{
				ImGui::PushID(Template->Id.c_str());

				const shared_str TemplateId(Template->Id.c_str());
				CGameTask* Existing = FindTask(TaskManager, TemplateId);

				ImGui::TableNextRow();

				ImGui::TableSetColumnIndex(0);
				ImGui::TextUnformatted(Template->Id.c_str());

				ImGui::TableSetColumnIndex(1);
				const xr_string TemplateTitle = Template->Title.empty() ? xr_string("-") : Localize(shared_str(Template->Title.c_str()));
				ImGui::TextUnformatted(TemplateTitle.c_str());
				if (ImGui::IsItemHovered())
				{
					const xr_string RawTitle = Template->Title.empty() ? xr_string("-") : ToUtf8(Template->Title);
					const xr_string RawDescription = Template->Description.empty() ? xr_string("-") : ToUtf8(Template->Description);
					const xr_string RawTarget = Template->Target.empty() ? xr_string("-") : ToUtf8(Template->Target);
					ImGui::SetTooltip("title: %s\ndescr: %s\ntarget: %s", RawTitle.c_str(), RawDescription.c_str(), RawTarget.c_str());
				}

				ImGui::TableSetColumnIndex(2);
				ImGui::TextUnformatted(Template->Storyline ? "Storyline" : "Additional");

				ImGui::TableSetColumnIndex(3);
				ImGui::TextUnformatted(Template->Priority.empty() ? "-" : Template->Priority.c_str());

				ImGui::TableSetColumnIndex(4);
				if (Existing != nullptr)
					ImGui::TextColored(TaskStateColor(Existing->GetTaskState()), "in list: %s", TaskStateName(Existing->GetTaskState()));
				else
					ImGui::TextDisabled("not taken");

				ImGui::TableSetColumnIndex(5);
				ImGui::BeginDisabled(Existing != nullptr);
				if (ImGui::SmallButton(DevText("Give##QuestTemplate")))
					RequestAction(MakeTemplateAction(*Template));
				ImGui::SetItemTooltip(Existing != nullptr ? "Already in the actor's task list." : "Call task_manager:give_task(id).");
				ImGui::EndDisabled();

				ImGui::PopID();
			}

			ImGui::EndTable();
		}
	}

	// ---------------------------------------------------------------------
	// Window

	void Render()
	{
		// Actor() asserts in single player during level creation and teardown.
        if (!g_pGameLevel || !ai().get_alife() || !g_pClsidManager ||
            (IsGameTypeSingle() ? g_actor == nullptr : Actor() == nullptr))
			return;

		CGameTaskManager* TaskManager = Manager();
		if (TaskManager == nullptr)
			return;

        const auto generation = questRegistryGeneration.load();
        if (generation != observedRegistry || Level().GetGameTime() < lab.time)
        {
            ResetSelection();
            observedRegistry = generation;
            StatusText.clear();
        }
        ObserveTasks(TaskManager);
        const bool smoke = Core.ParamsData.test(ECoreParams::autotest) && strstr(FullCommandLine(), "-debugger_smoke");
        if (smoke && !lab.smokeStarted)
        {
            lab.smokeStarted = true;
            Engine.External.EditorStates[static_cast<u8>(EditorUI::UI_General)] = true;
            RefreshTravel();
            unsigned counts[6]{};
            for(auto& d:travel.rows) ++counts[d.kind];
            Msg("~ [quest-test] destinations %u markers %u NPC %u smart %u other %u graph %u",unsigned(travel.rows.size()),counts[1],counts[2],counts[3],counts[4],counts[5]);
            IndexStart(TaskManager);
            Msg("~ [quest-test] tasks %u, templates %u, files %u",unsigned(lab.last.size()),unsigned(Templates.size()),unsigned(lab.files.size()));
        }
        const bool running = lab.cursor < lab.files.size();
        IndexStep();
        if (smoke && running && lab.cursor == lab.files.size())
        {
            unsigned grants=0, edges=0, items=0;
            for (auto& row : lab.facts)
            {
                grants+=unsigned(row.second.grants.size());
                edges+=unsigned(row.second.edges.size());
                items+=unsigned(row.second.items.size());
            }
            Msg("~ [quest-test] indexed %u files, skipped %u, grants %u, edges %u, items %u",unsigned(lab.cursor),unsigned(lab.failed),grants,edges,items);
        }
		ImGui::SetNextWindowSize(ImVec2(1240.0f, 800.0f), ImGuiCond_FirstUseEver);
		if (!ImGui::Begin(DevText("Quest Debugger"), &Engine.External.EditorStates[static_cast<u8>(EditorUI::Tools_QuestEditor)]))
		{
			ImGui::End();
			ExecuteQueued();
			return;
		}

		u32 StateCounts[3] = { 0, 0, 0 };
		u32 TotalTasks = 0;
		for (const SGameTaskKey& Key : TaskManager->GetGameTasks())
		{
			const CGameTask* Task = Key.getGameTask();
			if (Task == nullptr)
				continue;
			++TotalTasks;
			const int StateIndex = static_cast<int>(Task->GetTaskState());
			if (StateIndex >= 0 && StateIndex < 3)
				++StateCounts[StateIndex];
		}

		ImGui::Text("Tasks: %u  (in progress %u, completed %u, failed %u)  |  multi-task: %s",
			TotalTasks, StateCounts[eTaskStateInProgress], StateCounts[eTaskStateCompleted], StateCounts[eTaskStateFail],
			TaskManager->IsMultipleTask() ? "on" : "off");

		ImGui::SameLine();
		const float ConfirmWidth = ImGui::CalcTextSize(DevText("Confirm actions")).x + ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.x;
		const float RemainingWidth = ImGui::GetContentRegionAvail().x;
		if (RemainingWidth > ConfirmWidth)
			ImGui::SetCursorPosX(ImGui::GetCursorPosX() + RemainingWidth - ConfirmWidth);
		ImGui::Checkbox(DevText("Confirm actions"), &ConfirmActions);
		ImGui::SetItemTooltip("Ask before applying state, info or template changes. When off, actions apply at the end of the current frame.");

		ImGui::Spacing();

		if (HasPending)
			DrawPendingActionBar();

		const float Now = static_cast<float>(ImGui::GetTime());
		DrawStatusLine(Now);

		if (ImGui::BeginTabBar("##QuestDebuggerTabs"))
		{
			if (ImGui::BeginTabItem(DevText("Tasks")))
			{
				ActiveTab = ETab::Tasks;
				DrawTasksTab(TaskManager);
				ImGui::EndTabItem();
			}

			if (ImGui::BeginTabItem(DevText("Info portions")))
			{
				ActiveTab = ETab::InfoPortions;
				DrawInfoTab();
				ImGui::EndTabItem();
			}

			if (ImGui::BeginTabItem(DevText("Task templates")))
			{
				ActiveTab = ETab::Templates;
				DrawTemplatesTab(TaskManager);
				ImGui::EndTabItem();
			}

            if(ImGui::BeginTabItem(DevText("Quest tools"), nullptr, smoke && running ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None))
            {
                DrawTaskTools(TaskManager);
                ImGui::EndTabItem();
            }
            if(ImGui::BeginTabItem(DevText("Teleports"),nullptr,smoke && !running ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None))
            {
                DrawTravel();
                ImGui::EndTabItem();
            }
			ImGui::EndTabBar();
		}

		ImGui::End();
		ExecuteQueued();
	}
};

CImGuiQuestEditor* g_pQuestEditor = nullptr;

void RequestHandler_QuestEditor(const SRequestData& req)
{
	if (!xr_FS)
		return;

	if (static_cast<eImGuiEditorType>(req.editor_type) != eImGuiEditorType::kQuestEditor)
		return;

	switch (static_cast<eRequestType_QuestEditor>(req.request_type))
	{
	case eRequestType_QuestEditor::kReadSettings:
	case eRequestType_QuestEditor::kWriteSettings:
	{
		break;
	}
	case eRequestType_QuestEditor::kLoadCurrentQuests:
	{
		if (g_pQuestEditor != nullptr)
			g_pQuestEditor->ResetSelection();
		break;
	}
	case eRequestType_QuestEditor::kDeselectCurrentSelectedOrHideWindow:
	{
		if (g_pQuestEditor != nullptr)
			Engine.External.EditorStates[static_cast<u8>(EditorUI::Tools_QuestEditor)] = false;
		break;
	}
	case eRequestType_QuestEditor::kShutdown:
	{
		xr_delete(g_pQuestEditor);
		break;
	}
	}
}

void QuestEditor_OnPressed(int key)
{
	if (key != SDL_SCANCODE_ESCAPE)
		return;

	if (Engine.External.EditorStates[static_cast<u8>(EditorUI::Tools_QuestEditor)] && g_pQuestEditor != nullptr)
	{
		SRequestData req;
		req.editor_type = static_cast<u32>(eImGuiEditorType::kQuestEditor);
		req.request_type = static_cast<u32>(eRequestType_QuestEditor::kDeselectCurrentSelectedOrHideWindow);
		AllEditors_SendRequest(req);
	}
}

void QuestEditor_OnReleased(int key)
{
}

void InitImGuiQuestEditor()
{
}

void DestroyQuestEditorWindow()
{
	if (g_pQuestEditor != nullptr)
		g_pQuestEditor->ResetSelection();
}

void RenderQuestEditor()
{
	if (!Engine.External.EditorStates[static_cast<u8>(EditorUI::Tools_QuestEditor)])
		return;

	if (g_pGameLevel == nullptr)
		return;

	if (ai().get_alife() == nullptr)
		return;

	if (g_pClsidManager == nullptr)
		return;

	if (g_pQuestEditor == nullptr)
		g_pQuestEditor = new CImGuiQuestEditor();

	g_pQuestEditor->Render();
}
