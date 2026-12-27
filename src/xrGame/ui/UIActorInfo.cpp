#include "StdAfx.h"
#include "UIActorInfo.h"
#include "UIActorPreviewWnd.h"
#include "../../xrUI/Widgets/UITabControl.h"
#include "../../xrUI/UIXmlInit.h"
#include "../Level.h"
#include "../Actor.h"
#include "../ActorCondition.h"
#include "../Inventory.h"
#include "../Inventory_Item.h"
#include "../../xrUI/Widgets/UITabButton.h"
#include "../../xrUI/UIHelper.h"
#include "UIInventoryUtilities.h"
#include "../../xrUI/Widgets/UIFrameWindow.h"
#include "../../xrUI/Widgets/UIFrameLineWnd.h"
#include "../../xrUI/Widgets/UIAnimatedStatic.h"
#include "../../xrUI/Widgets/UIScrollView.h"
#include "UICharacterInfo.h"
#include "../../xrUI/Widgets/UI3tButton.h"
#include "UIInventoryUtilities.h"
#include "../actor_statistic_mgr.h"
#include "../character_community.h"
#include "../character_reputation.h"
#include "../relation_registry.h"
#include "../../xrEngine/string_table.h"
#include "../../xrCore/xr_ini.h"

namespace
{
	struct SKosterAchievement
	{
		shared_str Id;
		shared_str Name;
		shared_str Desc;
		shared_str Icon;
		bool Global = false;
		bool Hidden = false;
		bool Received = false;
		int Target = 0;
		int Progress = 0;
	};

	// Registry: configs\misc\koster_achievements.ltx. Received state lives in the profile
	// (app_data_root\koster_achievements.ltx), never in the save - one hero, many saves.
	bool IsKosterAchievementReceived(const shared_str& Id);

	void LoadKosterAchievements(xr_vector<SKosterAchievement>& Out)
	{
		string_path fn;
		FS.update_path(fn, "$game_config$", "misc\\koster_achievements.ltx");
		if (!FS.exist(fn))
			return;

		CInifile ini(fn, TRUE, TRUE, TRUE);
		if (!ini.section_exist("koster_achievements"))
			return;

		LPCSTR List = ini.r_string("koster_achievements", "list");
		for (int i = 0, Count = _GetItemCount(List); i < Count; ++i)
		{
			string128 Id;
			_GetItem(List, i, Id);
			if (!ini.section_exist(Id))
				continue;

			SKosterAchievement Item;
			Item.Id = Id;
			Item.Name = ini.r_string(Id, "name");
			Item.Desc = ini.r_string(Id, "desc");
			Item.Icon = ini.r_string(Id, "icon");
			Item.Global = ini.r_bool(Id, "global");
			Item.Hidden = ini.r_bool(Id, "hidden");
			Item.Received = ini.r_bool(Id, "received") || IsKosterAchievementReceived(Item.Id);
			if (Item.Hidden && !Item.Received)
				continue;
			Item.Target = int(ini.r_u32(Id, "target"));
			Item.Progress = int(ini.r_u32(Id, "progress"));
			Out.push_back(Item);
		}
	}

	bool IsKosterAchievementReceived(const shared_str& Id)
	{
		string_path fn;
		FS.update_path(fn, "$app_data_root$", "koster_achievements.ltx");
		if (!FS.exist(fn))
			return false;

		CInifile ini(fn, TRUE, TRUE, TRUE);
		if (!ini.section_exist("state"))
			return false;
		return ini.line_exist("state", Id) && ini.r_bool("state", Id.c_str());
	}
}

#define				ACTOR_STATISTIC_XML		"actor_statistic.xml"
#define				ACTOR_CHARACTER_XML		"pda_dialog_character.xml"


CUIActorInfoWnd::CUIActorInfoWnd()
{
	ActionRepeaters()->Register(this, kUI_DOWN);
	ActionRepeaters()->Register(this, kUI_UP);
	ActionRepeaters()->Register(this, kUI_SECONDARY_DOWN);
	ActionRepeaters()->Register(this, kUI_SECONDARY_UP);
}

CUIActorInfoWnd::~CUIActorInfoWnd()
{
	ActionRepeaters()->UnregisterOwner(this);
}

void CUIActorInfoWnd::Init()
{
	CUIXml									uiXml;
	CUIXmlInit								xml_init;
	uiXml.Load(CONFIG_PATH, UI_PATH,ACTOR_STATISTIC_XML);

	xml_init.InitWindow						(uiXml, "main_wnd", 0, this);

	// Декоративное оформление
	UICharIconFrame							= new CUIFrameWindow();	UICharIconFrame->SetAutoDelete	(true);
	xml_init.InitFrameWindow				(uiXml, "chicon_frame_window", 0, UICharIconFrame);
	AttachChild								(UICharIconFrame);

	UICharIconHeader						= new CUIFrameLineWnd();	UICharIconHeader->SetAutoDelete	(true);
	xml_init.InitFrameLine					(uiXml, "chicon_frame_line", 0, UICharIconHeader);
	UICharIconFrame->AttachChild			(UICharIconHeader);

	UIAnimatedIcon							= new CUIAnimatedStatic();	UIAnimatedIcon->SetAutoDelete	(true);
	xml_init.InitAnimatedStatic				(uiXml, "a_static", 0, UIAnimatedIcon);
	UICharIconHeader->AttachChild			(UIAnimatedIcon);

	UIInfoFrame								= new CUIFrameWindow(); UIInfoFrame->SetAutoDelete	(true);
	xml_init.InitFrameWindow				(uiXml, "info_frame_window", 0, UIInfoFrame);
	AttachChild								(UIInfoFrame);
	
	UIInfoHeader							= new CUIFrameLineWnd();UIInfoHeader ->SetAutoDelete(true);
	xml_init.InitFrameLine					(uiXml, "info_frame_line", 0, UIInfoHeader);
	UIInfoFrame->AttachChild				(UIInfoHeader);

	if (uiXml.NavigateToNode("stat_tabs", 0))
	{
		m_statTabs = new CUITabControl();
		m_statTabs->SetAutoDelete(true);
		AttachChild(m_statTabs);
		CUIXmlInit::InitTabControl(uiXml, "stat_tabs", 0, m_statTabs);
		m_statTabs->SetMessageTarget(this);
		m_statTabs->SelectTabSilently(m_statTab);
		const int count = int(m_statTabs->GetTabsCount());
		float overlap = 36.f;
		UI().ClientToScreenScaledWidth(overlap);
		for (int i = 0; i < count; ++i)
		{
			auto* button = m_statTabs->GetButtonByIndex(i);
			const float step = (m_statTabs->GetWidth() - overlap) / count;
			button->SetWndPos(Fvector2().set(i * step, 0.f));
			button->SetWidth(step + overlap);
		}
	}
	if (uiXml.GetNodesNum(uiXml.GetRoot(), "gear_name") == 5 && uiXml.GetNodesNum(uiXml.GetRoot(), "gear_value") == 5)
	{
		m_loadout = new CUIWindow();
		m_loadout->SetAutoDelete(true);
		UIInfoFrame->AttachChild(m_loadout);
		xml_init.InitWindow(uiXml, "loadout", 0, m_loadout);
		for (int i = 0; i < 5; ++i)
		{
			m_gearNames[i] = new CUIStatic();
			m_gearCondition[i] = new CUIStatic();
			xml_init.InitStatic(uiXml, "gear_name", i, m_gearNames[i]);
			xml_init.InitStatic(uiXml, "gear_value", i, m_gearCondition[i]);
			for (auto* st : {m_gearNames[i], m_gearCondition[i]})
			{
				st->SetAutoDelete(true);
				m_loadout->AttachChild(st);
			}
		}
	}
	if (uiXml.GetNodesNum(uiXml.GetRoot(), "vital") == 3 && uiXml.GetNodesNum(uiXml.GetRoot(), "vital_bar") == 3)
	{
		for (int i = 0; i < 3; ++i)
		{
			m_vitals[i] = new CUIStatic();
			m_bars[i] = new CUIStatic();
			xml_init.InitStatic(uiXml, "vital", i, m_vitals[i]);
			xml_init.InitStatic(uiXml, "vital_bar", i, m_bars[i]);
			for (auto* widget : {m_vitals[i], m_bars[i]})
			{
				widget->SetAutoDelete(true);
				UICharIconFrame->AttachChild(widget);
			}
		}
	}

	UIDetailList							= new CUIScrollView();UIDetailList->SetAutoDelete(true);
	UIInfoFrame->AttachChild				(UIDetailList);
	xml_init.InitScrollView					(uiXml, "detail_list", 0, UIDetailList);

	UIMasterList							= new CUIScrollView();UIMasterList->SetAutoDelete(true);
	UIInfoFrame->AttachChild				(UIMasterList);
	xml_init.InitScrollView					(uiXml, "master_list", 0, UIMasterList);

	UICharacterWindow						= new CUIWindow();UICharacterWindow->SetAutoDelete(true);
	UICharIconFrame->AttachChild			(UICharacterWindow);
	xml_init.InitWindow						(uiXml, "character_info", 0, UICharacterWindow);

	UICharacterInfo							= new CUICharacterInfo(); UICharacterInfo->SetAutoDelete(true);
	UICharacterWindow->AttachChild			(UICharacterInfo);
	UICharacterInfo->InitCharacterInfo		(Fvector2().set(0,0),UICharacterWindow->GetWndSize(), ACTOR_CHARACTER_XML);

	//Элементы автоматического добавления
	int leftStaticCount					= uiXml.GetNodesNum(uiXml.GetRoot(), "left_auto_static");
	for (int i = 0; i < leftStaticCount; ++i)
	{
		CUIStatic* leftStatic = new CUIStatic();
		leftStatic->SetAutoDelete(true);
		UIInfoFrame->AttachChild(leftStatic);
		xml_init.InitStatic(uiXml, "left_auto_static", i, leftStatic);
	}
	
	int rightStaticCount					= uiXml.GetNodesNum(uiXml.GetRoot(), "right_auto_static");
	for (int i = 0; i < rightStaticCount; ++i)
	{
		CUIStatic* rightStatic = new CUIStatic();
		rightStatic->SetAutoDelete(true);
		UICharIconFrame->AttachChild(rightStatic);
		xml_init.InitStatic(uiXml, "right_auto_static", i, rightStatic);
	}
	m_gamepad_legend = UIHelper::CreateGamepadLegend(uiXml, "gamepad_legend", this, false);

	if (uiXml.NavigateToNode("actor_preview", 0))
	{
		m_actorPreview = new CUIActorPreviewWnd();
		m_actorPreview->SetAutoDelete(true);
		if (m_actorPreview->InitFromXml(uiXml, "actor_preview"))
		{
			AttachChild(m_actorPreview);
		}
		else
		{
			xr_delete(m_actorPreview);
		}
	}
}

void CUIActorInfoWnd::Show(bool status)
{
	inherited::Show(status);

	if (m_actorPreview)
	{
		m_actorPreview->Show(status);
		if (status)
		{
			m_actorPreview->ResetView();
			m_actorPreview->SetCaptionText(Actor()->Name());
			m_actorPreview->RefreshVisual(true);
		}
	}

	if (!status) return;
	
	UICharacterInfo->InitCharacter			(Actor()->ID());
	UICharIconHeader->UITitleText.SetText	(Actor()->Name());
	FillPointsInfo							();
}

void CUIActorInfoWnd::UpdateVitals()
{
	if (!m_vitals[0] || !g_actor) return;
	auto& state = g_actor->conditions();
	const float values[] = {state.GetHealth(), state.GetPower(), state.GetSatiety()};
	for (int i = 0; i < 3; ++i)
	{
		const int value = std::min(100, std::max(0, int(values[i] * 100.f + 0.5f)));
		if (m_percent[i] == value) continue;
		m_percent[i] = value;
		string32 number;
		xr_sprintf(number, "%d%%", value);
		m_vitals[i]->SetText(number);
		const u32 color = value <= 20 ? color_rgba(226,86,72,255) :
			value <= 45 ? color_rgba(232,163,61,255) : color_rgba(142,196,110,255);
		m_bars[i]->Show(value > 0);
		m_bars[i]->SetWidth(1.13f * value);
		m_bars[i]->SetTextureColor(color);
		m_vitals[i]->SetTextColor(color);
	}
}

void CUIActorInfoWnd::Update()
{
	UpdateVitals();
	inherited::Update();

	if (m_actorPreview && m_actorPreview->IsShown())
	{
		m_actorPreview->Tick();
		m_actorPreview->RefreshVisual();
	}
}

void CUIActorInfoWnd::SendMessage(CUIWindow* pWnd, s16 msg, void* pData)
{
	if (msg == TAB_CHANGED && pWnd == m_statTabs)
	{
		m_statTab = m_statTabs->GetActiveId();
		FillPointsInfo();
	}

	inherited::SendMessage(pWnd, msg, pData);
}


void CUIActorInfoWnd::FillPointsInfo			()
{
	CUIXml									uiXml;
	uiXml.Load								(CONFIG_PATH, UI_PATH,ACTOR_STATISTIC_XML);

	UIMasterList->Clear						();
	UIMasterSelectableItems.clear();

#ifndef PRIQUEL
	int items_num = uiXml.GetNodesNum		("actor_stats_wnd", 0, "master_part");
	uiXml.SetLocalRoot						(uiXml.NavigateToNode("actor_stats_wnd",0));
	string64								buff;
	
	for(int i=0; i<items_num; ++i)
	{
		CUIActorStaticticHeader* itm		= new CUIActorStaticticHeader(this);
		itm->Init							(&uiXml, "master_part", i);

		const shared_str& ItemId = itm->m_id;
		const bool bInTab = (m_statTab == "combat")
			? (ItemId == "stalkerkills" || ItemId == "monsterkills")
			: (m_statTab == "progress")
				? (ItemId == "quests" || ItemId == "artefacts" || ItemId == "treasures" || ItemId == "time" || ItemId == "surges" || ItemId == "reputation")
				: false;

		if (!bInTab)
		{
			xr_delete(itm);
			continue;
		}
		
		if(itm->m_id!="foo")
		{

			if(itm->m_id=="reputation")
			{
				itm->m_text2->SetTextST				(InventoryUtilities::GetReputationAsText(Actor()->Reputation()));
				itm->m_text2->SetTextColor			(InventoryUtilities::GetReputationColor(Actor()->Reputation()));
			}else if (itm->m_id == "achievements")
			{
				itm->m_text2->SetText("");
			}else
			{
				s32 _totl = Actor()->StatisticMgr().GetSectionPoints(itm->m_id);
				
				if(_totl==-1)
				{
					itm->m_text2->SetTextST				("");
				}else
				{
					xr_sprintf							(buff,"%d", _totl);
					itm->m_text2->SetTextST				(buff);
				}
			}
		}
		UIMasterList->AddWindow				(itm, true);
		if (itm->m_bSelectable)
			UIMasterSelectableItems.push_back(itm);
	}
#else
	const vStatSectionData& _storage	= Actor()->StatisticMgr().GetCStorage();
	vStatSectionData::const_iterator	it		= _storage.begin();
	vStatSectionData::const_iterator	it_e	= _storage.end();
	
	FillMasterPart						(&uiXml, "foo");
	
	for(; it!=it_e; ++it)
	{
		FillMasterPart					(&uiXml, (*it).key);
	}
	FillMasterPart						(&uiXml, "total");
#endif
	if (m_statTabs)
	{
		const float height = std::min(206.f, 30.f * float(UIMasterList->GetSize()));
		float top = UIMasterList->GetWndPos().y + height + 6.f;
		if (m_loadout)
		{
			m_loadout->Show(m_statTab == "combat");
			if (m_loadout->IsShown())
			{
				m_loadout->SetWndPos(Fvector2().set(17.f, top));
				top += m_loadout->GetHeight() + 6.f;
				const int slots[] = {INV_SLOT_2, INV_SLOT_3, PISTOL_SLOT_NEW, OUTFIT_SLOT, HELMET_SLOT};
				for (int i = 0; i < 5; ++i)
				{
					auto* item = Actor()->inventory().ItemFromSlot(slots[i]);
					if (!item)
					{
						m_gearNames[i]->SetTextST("koster_hero_empty_slot");
						m_gearNames[i]->SetTextColor(color_rgba(120,128,136,255));
						m_gearCondition[i]->SetText("");
						continue;
					}
					m_gearNames[i]->SetText(item->NameItem());
					m_gearNames[i]->SetTextColor(color_rgba(222,226,228,255));
					const int percent = int(item->GetConditionToShow() * 100.f + 0.5f);
					string32 text;
					xr_sprintf(text, "%d%%", percent);
					m_gearCondition[i]->SetText(text);
					m_gearCondition[i]->SetTextColor(percent < 30 ? color_rgba(226,86,72,255) :
						percent < 65 ? color_rgba(232,163,61,255) : color_rgba(142,196,110,255));
				}
			}
		}
		UIMasterList->Show(height > 0.f);
		UIMasterList->SetHeight(std::max(1.f, height));
		UIInfoHeader->SetWndPos(Fvector2().set(2.f, top));
		UIDetailList->SetWndPos(Fvector2().set(17.f, top + 36.f));
		UIDetailList->SetHeight(UIInfoFrame->GetHeight() - top - 48.f);
		UIDetailList->SetScrollPos(0);
	}
	if (m_statTab == "ach")
	{
		FillPointsDetail("achievements");
		return;
	}

	if (UIMasterList->GetSize() > 1)
	{
		CUIWindow* Default = UIMasterList->GetItem(1);
		for (CUIActorStaticticHeader* Item : UIMasterSelectableItems)
		{
			if (Item->m_id == "reputation")
			{
				Default = Item;
				break;
			}
		}
		UIMasterList->SetSelected(Default);
	}
	else if (UIMasterList->GetSize() > 0)
	{
		UIMasterList->SetSelected(UIMasterList->GetItem(0));
	}
}

void CUIActorInfoWnd::FillMasterPart(CUIXml* xml, const shared_str& key_name)
{
	CUIActorStaticticHeader* itm		= new CUIActorStaticticHeader(this);
	string128							buff;
	xr_strconcat						(buff, "actor_stats_wnd:master_part_", key_name.c_str() );
	itm->Init							(xml, buff, 0);

	if(key_name!="foo")
	{

		if(key_name=="reputation")
		{
			itm->m_text2->SetTextST				(InventoryUtilities::GetReputationAsText(Actor()->Reputation()));
			itm->m_text2->SetTextColor			(InventoryUtilities::GetReputationColor(Actor()->Reputation()));
		}else
		{
			s32 _totl = Actor()->StatisticMgr().GetSectionPoints(key_name);
			
			if(_totl==-1)
			{
				itm->m_text2->SetTextST				("");
			}else
			{
				xr_sprintf							(buff,"%d", _totl);
				itm->m_text2->SetTextST				(buff);
			}
		}
	}
	UIMasterList->AddWindow							(itm, true);
	if (itm->m_bSelectable)
		UIMasterSelectableItems.push_back(itm);
}

void CUIActorInfoWnd::FillAchievementsDetail(CUIXml* xml, const char* path)
{
	xr_vector<SKosterAchievement> List;
	LoadKosterAchievements(List);

	auto AddRow = [&](const char* Text1, const char* Text2, const char* Text3) -> CUIActorStaticticDetail*
	{
		CUIActorStaticticDetail* It = new CUIActorStaticticDetail();
		It->Init(xml, path, 0);
		if (Text1)
			It->m_text1->SetTextST(Text1);
		if (Text2)
			It->m_text2->SetTextST(Text2);
		if (Text3)
			It->m_text3->SetTextST(Text3);
		UIDetailList->AddWindow(It, true);
		return It;
	};

	auto AddHeader = [&](const char* Key)
	{
		CUIActorStaticticDetail* It = new CUIActorStaticticDetail();
		It->Init(xml, path, 0);
		It->SetHeight(38.f);
		It->m_text1->SetWndPos(Fvector2().set(0.f, 6.f));
		It->m_text1->SetTextST(Key);
		It->m_text1->SetTextColor(color_rgba(232, 163, 61, 255));
		UIDetailList->AddWindow(It, true);
	};

	auto AddIcon = [&](CUIActorStaticticDetail* Row, const SKosterAchievement& Item)
	{
		if (Item.Icon.size() == 0)
			return;

		CUIStatic* Icon = new CUIStatic();
		Icon->SetAutoDelete(true);
		Row->AttachChild(Icon);
		CUIXmlInit::InitStatic(*xml, "detail_part_achievements:icon", 0, Icon);
		Icon->InitTexture(Item.Icon.c_str());
		const float aspect = UI().ClientToScreenScaledY(1.f) / std::max(0.01f, UI().ClientToScreenScaledX(1.f));
		Icon->SetWndSize(Fvector2().set(62.f * aspect, 62.f));
		Icon->SetWndPos(Fvector2().set((78.f - Icon->GetWidth()) * 0.5f, 14.f));
	};

	auto AddDesc = [&](CUIActorStaticticDetail* Row, const SKosterAchievement& Item)
	{
		CUIStatic* Desc = new CUIStatic();
		Desc->SetAutoDelete(true);
		Row->AttachChild(Desc);
		CUIXmlInit::InitStatic(*xml, "detail_part_achievements:desc", 0, Desc);
		Desc->SetTextST(Item.Desc.c_str());
		Desc->SetTextComplexMode(true);
		Desc->AdjustHeightToText();
		Row->SetHeight(std::max(98.f, Desc->GetHeight() + 68.f));
	};

	auto AddProgress = [&](CUIActorStaticticDetail* Row, float Fraction)
	{
		if (Fraction < 0.0f)
			Fraction = 0.0f;
		if (Fraction > 1.0f)
			Fraction = 1.0f;

		CUIStatic* Back = new CUIStatic();
		Back->SetAutoDelete(true);
		Row->AttachChild(Back);
		CUIXmlInit::InitStatic(*xml, "detail_part_achievements:progress_bg", 0, Back);

		CUIStatic* Fill = new CUIStatic();
		Fill->SetAutoDelete(true);
		Row->AttachChild(Fill);
		CUIXmlInit::InitStatic(*xml, "detail_part_achievements:progress_fill", 0, Fill);

		Back->SetWndPos(Fvector2().set(83.f, Row->GetHeight() - 19.f));
		Fill->SetWndPos(Back->GetWndPos());
		Fill->Show(Fraction > 0.f);
		Fvector2 Size = Fill->GetWndSize();
		Size.x *= Fraction;
		Fill->SetWndSize(Size);
	};

	int ReceivedCount = 0;
	for (const SKosterAchievement& Item : List)
	{
		if (Item.Received)
			++ReceivedCount;
	}

	UIInfoHeader->GetTitleStatic()->SetTextST("st_koster_ach_list");
	if (ReceivedCount > 0)
	{
		AddHeader("st_koster_ach_header_received");
		for (const SKosterAchievement& Item : List)
		{
			if (!Item.Received)
				continue;

			CUIActorStaticticDetail* Row = AddRow(Item.Name.c_str(), "st_koster_ach_received", nullptr);
			AddIcon(Row, Item);
			AddDesc(Row, Item);
			Row->m_text2->SetTextColor(color_rgba(142, 196, 110, 255));
		}
	}

	bool bPending = false;
	for (const SKosterAchievement& Item : List)
	{
		if (!Item.Received)
			bPending = true;
	}
	if (bPending)
	{
		AddHeader("st_koster_ach_header_pending");
		for (const SKosterAchievement& Item : List)
		{
			if (Item.Received)
				continue;

			const int Left = Item.Target > Item.Progress ? Item.Target - Item.Progress : 0;
			string128 Status;
			xr_sprintf(Status, sizeof(Status), *g_pStringTable->translate("st_koster_ach_left"), Left);

			string64 Numbers;
			xr_sprintf(Numbers, sizeof(Numbers), "%d / %d", Item.Progress, Item.Target);

			CUIActorStaticticDetail* Row = AddRow(Item.Name.c_str(), Status, Numbers);
			AddIcon(Row, Item);
			AddDesc(Row, Item);
			AddProgress(Row, Item.Target > 0 ? float(Item.Progress) / float(Item.Target) : 0.0f);
		}
	}

}

void CUIActorInfoWnd::FillPointsDetail(const shared_str& id)
{

	UIDetailList->Clear						();
	CUIXml									uiXml;
	uiXml.Load								(CONFIG_PATH, UI_PATH,ACTOR_STATISTIC_XML);
	uiXml.SetLocalRoot						(uiXml.NavigateToNode("actor_stats_wnd",0));
	
	string512 path;
	xr_sprintf								(path,"detail_part_%s",id.c_str());
	
	XML_NODE* n								= uiXml.NavigateToNode(path,0);
	if(!n)
		xr_sprintf								(path,"detail_part_def");

	if(id=="achievements")
	{
		UIInfoHeader->GetTitleStatic()->SetTextST	("st_koster_ach_list");
		FillAchievementsDetail						(&uiXml, path);
		return;
	}

	if(id=="reputation")//reputation
	{
		UIInfoHeader->GetTitleStatic()->SetTextST	("st_detail_list_for_community_relations");
		FillReputationDetails						(&uiXml, path);
		return;
	}
	string256									str;
	xr_sprintf									(str,"st_detail_list_for_%s", id.c_str());
	UIInfoHeader->GetTitleStatic()->SetTextST	(str);

	SStatSectionData&	section				= Actor()->	StatisticMgr().GetSection(id);
	vStatDetailData::const_iterator it		= section.data.begin();
	vStatDetailData::const_iterator it_e	= section.data.end();

	if (it == it_e && m_statTabs)
	{
		auto* empty = new CUIActorStaticticDetail();
		empty->Init(&uiXml, path, 0);
		empty->m_text1->SetTextST("koster_stat_empty");
		UIDetailList->AddWindow(empty, true);
	}
	int _cntr = 1;
	string64 buff;
	for(;it!=it_e;++it,++_cntr)
	{
		CUIActorStaticticDetail* itm		= new CUIActorStaticticDetail();
		itm->Init							(&uiXml, path, 0);

		xr_sprintf							(buff,"%d.",_cntr);
		itm->m_text0->SetText				(buff);

		itm->m_text1->SetTextST				(*g_pStringTable->translate((*it).key));
		itm->m_text1->AdjustHeightToText	();

		if( 0==(*it).str_value.size() )
		{
			xr_sprintf							(buff,"x%d", (*it).int_count);
			itm->m_text2->SetTextST				(buff);

			xr_sprintf							(buff,"%d", (*it).int_points);
			itm->m_text3->SetTextST				(buff);
		}else
		{
			itm->m_text2->SetTextST				((*it).str_value.c_str());
			itm->m_text3->SetTextST				("");
		}

		Fvector2 sz							= itm->GetWndSize();
		float _height;
		_height								= std::max(sz.y, itm->m_text1->GetWndPos().y+itm->m_text1->GetWndSize().y+3);
		sz.y								= _height;
		itm->SetWndSize						(sz);
		UIDetailList->AddWindow				(itm, true);
	}
}
void	CUIActorInfoWnd::Reset()
{
	inherited::Reset();
}

void	CUIActorInfoWnd::FillReputationDetails(CUIXml* xml, const char* path)
{
	XML_NODE* _list_node					= xml->NavigateToNode	("relation_communities_list",0);
	int cnt = xml->GetNodesNum				("relation_communities_list",0,"r");

	CHARACTER_COMMUNITY						comm;


	CHARACTER_REPUTATION					rep_actor, rep_neutral;
	rep_actor.set							(Actor()->Reputation());
	rep_neutral.set							(0);

	s32 d_neutral			= CHARACTER_REPUTATION::relation(rep_actor.index(), rep_neutral.index());


	string64 buff;
	for(int i=0;i<cnt;++i)
	{
		CUIActorStaticticDetail* itm		= new CUIActorStaticticDetail();
		itm->Init							(xml, path, 0);
		comm.set							(xml->Read(_list_node,"r",i,"unknown_community"));
		itm->m_text1->SetTextST				(*(comm.id()));
		
		s32	gw				= RELATION_REGISTRY().GetCommunityGoodwill(comm.index(), Actor()->ID());
		gw									+= CHARACTER_COMMUNITY::relation(Actor()->Community(),comm.index());
		gw									+= d_neutral;

		itm->m_text2->SetTextST				(InventoryUtilities::GetGoodwillAsText(gw));
		itm->m_text2->SetTextColor			(InventoryUtilities::GetGoodwillColor(gw));

		xr_sprintf							(buff,"%d", gw);
		itm->m_text3->SetTextST				(buff);

		UIDetailList->AddWindow				(itm, true);
	}
}


bool CUIActorInfoWnd::MoveSelectionUp(bool bAllowLoop)
{
	if (UIMasterSelectableItems.size() <2)
		return false;

	CUIActorStaticticHeader* pSelected = static_cast<CUIActorStaticticHeader*>(UIMasterList->GetSelected());
	xr_vector<CUIActorStaticticHeader*>::iterator fIt = std::find(UIMasterSelectableItems.begin(), UIMasterSelectableItems.end(), pSelected);
	if (fIt == UIMasterSelectableItems.end())
		return false;
	if (fIt == UIMasterSelectableItems.begin())
	{
		if (bAllowLoop)
		{
			fIt = --UIMasterSelectableItems.end();
		}
		else
			return false;
	}
	else
		fIt = --fIt;

	pSelected->SetSelected(false);
	UIMasterList->SetSelected(*fIt);
	return true;
}

bool CUIActorInfoWnd::MoveSelectionDown(bool bAllowLoop)
{
	if (UIMasterSelectableItems.size() <2)
		return false;

	CUIActorStaticticHeader* pSelected = static_cast<CUIActorStaticticHeader*>(UIMasterList->GetSelected());
	xr_vector<CUIActorStaticticHeader*>::iterator fIt = std::find(UIMasterSelectableItems.begin(), UIMasterSelectableItems.end(), pSelected);
	if (fIt == UIMasterSelectableItems.end())
		return false;
	++fIt;
	if (fIt == UIMasterSelectableItems.end())
	{
		if (bAllowLoop)
		{
			fIt = UIMasterSelectableItems.begin();
		}
		else
			return false;
	}

	pSelected->SetSelected(false);
	UIMasterList->SetSelected(*fIt);
	return true;
}

bool CUIActorInfoWnd::OnGamepadKeyAction(int id, EUIMessages gamepad_action)
{
	if (gamepad_action == WINDOW_KEY_PRESSED)
	{
		if (is_binded(kUI_UP, id))
		{
			ActionRepeaters()->SetActionStarted(this, kUI_UP);
			MoveSelectionUp(true);
			return true;
		}
		else if (is_binded(kUI_DOWN, id))
		{
			ActionRepeaters()->SetActionStarted(this, kUI_DOWN);
			MoveSelectionDown(true);
			return true;
		}
		else if (is_binded(kUI_SECONDARY_UP, id))
		{
			ActionRepeaters()->SetActionStarted(this, kUI_SECONDARY_UP);
			if (CUIScrollBar* bar = UIDetailList->ScrollBar())
			{
				bar->TryScrollDec();
			}
			return true;
		}
		else if (is_binded(kUI_SECONDARY_DOWN, id))
		{
			ActionRepeaters()->SetActionStarted(this, kUI_SECONDARY_DOWN);
			if (CUIScrollBar* bar = UIDetailList->ScrollBar())
			{
				bar->TryScrollInc();
			}
			return true;
		}
	}

	return inherited::OnGamepadKeyAction(id, gamepad_action);
}

bool CUIActorInfoWnd::OnGamepadKeyHold(int id)
{
	if (is_binded(kUI_UP, id))
	{
		if (ActionRepeaters()->CanRepeatActionNow(this, kUI_UP))
			MoveSelectionUp(false);
		return true;
	}
	else if (is_binded(kUI_DOWN, id))
	{
		if (ActionRepeaters()->CanRepeatActionNow(this, kUI_DOWN))
			MoveSelectionDown(false);
		return true;
	}
	else if (is_binded(kUI_SECONDARY_UP, id))
	{
		if (ActionRepeaters()->CanRepeatActionNow(this, kUI_SECONDARY_UP))
		{
			if (CUIScrollBar* bar = UIDetailList->ScrollBar())
			{
				bar->TryScrollDec();
			}
		}
		return true;
	}
	else if (is_binded(kUI_SECONDARY_DOWN, id))
	{
		if (ActionRepeaters()->CanRepeatActionNow(this, kUI_SECONDARY_DOWN))
		{
			if (CUIScrollBar* bar = UIDetailList->ScrollBar())
			{
				bar->TryScrollInc();
			}
		}
		return true;
	}

	return inherited::OnGamepadKeyHold(id);
}

CUIActorStaticticHeader::CUIActorStaticticHeader(CUIActorInfoWnd* w)
:m_actorInfoWnd(w)
{}


void CUIActorStaticticHeader::Init	(CUIXml* xml, const char* path, int idx_in_xml)
{
	XML_NODE* _stored_root				= xml->GetLocalRoot();

	CUIXmlInit							xml_init;
	xml_init.InitWindow					(*xml, path, idx_in_xml, this);

	m_bSelectable = !!xml->ReadAttribInt(xml->NavigateToNode(path, idx_in_xml), "selectable", 0);

	xml->SetLocalRoot					(xml->NavigateToNode(path,idx_in_xml));

	m_text1								= new CUIStatic(); m_text1->SetAutoDelete(true);
	AttachChild							(m_text1);
	xml_init.InitStatic					(*xml, "text_1", 0, m_text1);

	m_text2								= new CUIStatic(); m_text2->SetAutoDelete(true);
	AttachChild							(m_text2);
	xml_init.InitStatic					(*xml, "text_2", 0, m_text2);

	xml_init.InitAutoStaticGroup		(*xml, "auto", 0, this);

#ifndef PRIQUEL
	m_id								= xml->ReadAttrib(xml->GetLocalRoot(),"id",nullptr);
#else
	const char* _id							= strstr(path,"master_part_")+xr_strlen("master_part_");
	m_id								= _id;
#endif

	m_stored_alpha						= color_get_A(m_text1->TextItemControl()->GetTextColor());
	xml->SetLocalRoot					(_stored_root);

}

bool CUIActorStaticticHeader::OnMouseDown	(int mouse_btn)
{
	if(mouse_btn==MOUSE_1 && m_id != "total" && m_id != "foo")
	{
		m_actorInfoWnd->MasterList().SetSelected	(this);
		return true;
	}else
		return true;
}

void CUIActorStaticticHeader::SetSelected(bool b)
{
	CUISelectable::SetSelected(b);
	m_text1->SetTextColor(b ? color_rgba(232,163,61,255) : color_rgba(166,175,183,m_stored_alpha));
	if(b){ 
		m_actorInfoWnd->FillPointsDetail			(m_id);
	}
}


void CUIActorStaticticDetail::Init		(CUIXml* xml, const char* path, int idx)
{
	XML_NODE* _stored_root				= xml->GetLocalRoot();

	CUIXmlInit							xml_init;
	xml_init.InitWindow					(*xml, path, idx, this);

	xml->SetLocalRoot					(xml->NavigateToNode(path,idx));

	m_text0								= new CUIStatic(); m_text0->SetAutoDelete(true);
	AttachChild							(m_text0);
	xml_init.InitStatic					(*xml, "text_0", 0, m_text0);

	m_text1								= new CUIStatic(); m_text1->SetAutoDelete(true);
	AttachChild							(m_text1);
	xml_init.InitStatic					(*xml, "text_1", 0, m_text1);

	m_text2								= new CUIStatic(); m_text2->SetAutoDelete(true);
	AttachChild							(m_text2);
	xml_init.InitStatic					(*xml, "text_2", 0, m_text2);
	
	m_text3								= new CUIStatic(); m_text3->SetAutoDelete(true);
	AttachChild							(m_text3);
	xml_init.InitStatic					(*xml, "text_3", 0, m_text3);

	xml_init.InitAutoStaticGroup		(*xml, "auto", 0, this);

	xml->SetLocalRoot					(_stored_root);
}
