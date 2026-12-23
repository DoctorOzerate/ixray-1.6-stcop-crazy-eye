#include "StdAfx.h"
#include "UIPdaContactsWnd.h"
#include "../PdaContacts.h"
#include "../PDA.h"
#include "../Level.h"
#include "../entity_alive.h"
#include "../relation_registry.h"
#include "../../xrUI/UIXmlInit.h"
#include "../Actor.h"
#include "../../xrUI/Widgets/UIFrameWindow.h"
#include "../../xrUI/Widgets/UIFrameLineWnd.h"
#include "../../xrUI/Widgets/UIAnimatedStatic.h"
#include "../../xrUI/Widgets/UIScrollView.h"
#include "../../xrUI/Widgets/UITabControl.h"
#include "../../xrUI/Widgets/UIHint.h"
#include "../../xrUI/Widgets/UIStatic.h"
#include "../../xrUI/Widgets/UI3tButton.h"
#include "../../xrEngine/string_table.h"
#include "../../xrUI/UIHelper.h"
#include "../../xrServerEntities/xrServer_Objects_ALife_Monsters.h"
#include "../../xrUI/UICursor.h"
#include "../../xrEngine/xr_input.h"
#include "../../xrCore/xr_ini.h"
#include "UICharacterInfo.h"
#include "UIInventoryUtilities.h"
#include "PdaConstants.h"

extern CSE_ALifeTraderAbstract* ch_info_get_from_id(u16 id);

#define PDA_CONTACT_HEIGHT 70
#define PDA_FEED_ITEM_HEIGHT 56
#define PDA_CHAT_REPLY_BUTTONS 6

namespace
{
	const char*	PdaContactsDialogConfig = "misc\\pda_contacts_dialogs.ltx";

	void ParseOptionList(const char* source, xr_vector<shared_str>& options)
	{
		options.clear();
		if (!source)
		{
			return;
		}

		const char* cursor = source;
		while (*cursor)
		{
			const char* comma = strchr(cursor, ',');
			size_t length = comma ? static_cast<size_t>(comma - cursor) : strlen(cursor);
			while (length > 0 && (*cursor == ' ' || *cursor == '\t'))
			{
				++cursor;
				--length;
			}
			while (length > 0 && (cursor[length - 1] == ' ' || cursor[length - 1] == '\t'))
			{
				--length;
			}
			if (length > 0)
			{
				xr_string option(cursor, length);
				options.emplace_back(option.c_str());
			}
			if (!comma)
			{
				break;
			}
			cursor = comma + 1;
		}
	}

	bool HasDirectMessages(u16 npcId)
	{
		return PdaContacts::FindLastDirect(npcId) != nullptr;
	}

	CInifile* OpenChatConfig()
	{
		string_path path;
		FS.update_path(path, "$game_config$", PdaContactsDialogConfig);
		if (!FS.exist(path))
		{
			return nullptr;
		}
		return new CInifile(path, TRUE, TRUE, FALSE);
	}

	shared_str GetChatConfigSection(CInifile* ini, u16 npcId)
	{
		if (ini)
		{
			if (CSE_ALifeTraderAbstract* trader = ch_info_get_from_id(npcId))
			{
				const shared_str profile = trader->character_profile();
				if (profile.size() && ini->section_exist(profile.c_str()))
				{
					return profile;
				}
			}
		}
		return "default";
	}

	shared_str TranslateOrSelf(const shared_str& id)
	{
		return g_pStringTable ? g_pStringTable->translate(id.c_str()) : id;
	}

	const ALife::_TIME_ID PdaDayMs = 24ull * 60ull * 60ull * 1000ull;

	u32 PdaToday()
	{
		return static_cast<u32>(Level().GetGameTime() / PdaDayMs);
	}

	u32 PdaDayOf(ALife::_TIME_ID time)
	{
		// Tips created while a level is still loading can get timestamp 0; show them in today's log.
		if (time == 0)
		{
			return PdaToday();
		}
		return static_cast<u32>(time / PdaDayMs);
	}
}

CUIPdaContactsWnd::CUIPdaContactsWnd()
{
	m_flags.zero();
	m_hint_wnd = nullptr;
	UIRightFrame = nullptr;
	UIRightFrameHeader = nullptr;
	UIDetailsWnd = nullptr;
	m_sectionTabs = nullptr;
	m_emptyText = nullptr;
	m_section = eContactsKnown;
	m_actionButton = nullptr;
	m_chatBackButton = nullptr;
	m_chatHeader = nullptr;
	m_chatLog = nullptr;
	ActionRepeaters()->Register(this, kUI_DOWN);
	ActionRepeaters()->Register(this, kUI_UP);
}

CUIPdaContactsWnd::~CUIPdaContactsWnd()
{
	xr_delete(_layoutXml);
	ActionRepeaters()->UnregisterOwner(this);
}

void CUIPdaContactsWnd::Show(bool status)
{
	inherited::Show(status);
	if (status)
	{
		m_feedDay = 0;
		Reload();
	}
	else if (m_chatActive)
	{
		EndChat();
	}
}

void CUIPdaContactsWnd::SendMessage(CUIWindow* pWnd, s16 msg, void* pData)
{
	if (m_sectionTabs && pWnd == m_sectionTabs && msg == TAB_CHANGED)
	{
		const int idx = m_sectionTabs->GetActiveIndex();
		if (idx >= 0 && idx < static_cast<int>(eContactsSectionCount))
		{
			const EContactSection section = static_cast<EContactSection>(idx);
			if (m_section != section)
			{
				m_feedDay = 0;
				m_section = section;
				if (m_chatActive)
				{
					EndChat();
				}
				else
				{
					Reload();
				}
			}
		}
	}
	else if (msg == BUTTON_CLICKED)
	{
		if (pWnd == m_actionButton)
		{
			OnActionClicked();
		}
		else if (pWnd == m_dateButton)
		{
			OnDateClicked();
		}
		else if (pWnd == m_chatBackButton)
		{
			OnChatBack();
		}
		else
		{
			for (u32 i = 0; i < m_chatReplyButtons.size(); ++i)
			{
				if (pWnd == m_chatReplyButtons[i])
				{
					OnReplyClicked(i);
					break;
				}
			}
		}
	}

	inherited::SendMessage(pWnd, msg, pData);
}

void CUIPdaContactsWnd::Init()
{
	xr_delete(_layoutXml);
	_layoutXml = new CUIXml();

	if (!_layoutXml->Load(CONFIG_PATH, UI_PATH, PdaXml::ContactsNew))
	{
		Msg("! CUIPdaContactsWnd: failed to load [%s] from configs/ui (check addon merge order)", PdaXml::ContactsNew);
		xr_delete(_layoutXml);
		return;
	}

	CUIXmlInit	xml_init;

	xml_init.InitWindow					(*_layoutXml, "main_wnd", 0, this);

	CUIWindow* frameParent = this;
	m_background = UIHelper::CreateFrameWindow(*_layoutXml, PdaXml::ContactsBackground, this, false);
	if (m_background)
	{
		frameParent = m_background;
	}

	UIFrameContacts						= UIHelper::CreateFrameWindow(*_layoutXml, PdaXml::ContactsLeftFrame, frameParent);

	UIContactsHeader					= UIHelper::CreateFrameLine(*_layoutXml, "left_frame_line", UIFrameContacts);

	UIRightFrame						= UIHelper::CreateFrameWindow(*_layoutXml, PdaXml::ContactsRightFrame, frameParent, false);

	UIRightFrameHeader					= UIHelper::CreateFrameLine(*_layoutXml, "right_frame_line", UIRightFrame, false);

	UIAnimation							= new CUIAnimatedStatic();UIAnimation->SetAutoDelete(true);
	UIContactsHeader->AttachChild		(UIAnimation);
	xml_init.InitAnimatedStatic			(*_layoutXml, "a_static", 0, UIAnimation);

	UIListWnd							= new CUIScrollView();UIListWnd->SetAutoDelete(true);
	UIFrameContacts->AttachChild		(UIListWnd);
	xml_init.InitScrollView				(*_layoutXml, "list", 0, UIListWnd);

	if (_layoutXml->NavigateToNode("section_tab"))
	{
		m_sectionTabs = new CUITabControl();
		m_sectionTabs->SetAutoDelete(true);
		UIFrameContacts->AttachChild(m_sectionTabs);
		xml_init.InitTabControl(*_layoutXml, "section_tab", 0, m_sectionTabs);
		m_sectionTabs->SetMessageTarget(this);
		m_sectionTabs->SelectTabSilently("contacts_known");
		m_section = eContactsKnown;
	}

	if (_layoutXml->NavigateToNode("date_button"))
	{
		m_dateButton = new CUI3tButton();
		m_dateButton->SetAutoDelete(true);
		UIFrameContacts->AttachChild(m_dateButton);
		xml_init.Init3tButton(*_layoutXml, "date_button", 0, m_dateButton);
		m_dateButton->SetMessageTarget(this);
		m_dateButton->Show(false);
	}

	UIDetailsWnd						= UIHelper::CreateScrollView(*_layoutXml, PdaXml::ContactsDetailList, UIRightFrame, false);

	if (_layoutXml->NavigateToNode("empty_text"))
	{
		m_emptyText = new CUIStatic();
		m_emptyText->SetAutoDelete(true);
		UIFrameContacts->AttachChild(m_emptyText);
		xml_init.InitStatic(*_layoutXml, "empty_text", 0, m_emptyText);
	}

	if (_layoutXml->NavigateToNode("btn_action"))
	{
		m_actionButton = new CUI3tButton();
		m_actionButton->SetAutoDelete(true);
		UIRightFrame->AttachChild(m_actionButton);
		xml_init.Init3tButton(*_layoutXml, "btn_action", 0, m_actionButton);
		m_actionButton->SetMessageTarget(this);
		m_actionButton->Show(false);
	}

	if (_layoutXml->NavigateToNode("chat_header"))
	{
		m_chatHeader = new CUIStatic();
		m_chatHeader->SetAutoDelete(true);
		UIRightFrame->AttachChild(m_chatHeader);
		xml_init.InitStatic(*_layoutXml, "chat_header", 0, m_chatHeader);
		m_chatHeader->Show(false);
	}

	if (_layoutXml->NavigateToNode("chat_log"))
	{
		m_chatLog = new CUIScrollView();
		m_chatLog->SetAutoDelete(true);
		UIRightFrame->AttachChild(m_chatLog);
		xml_init.InitScrollView(*_layoutXml, "chat_log", 0, m_chatLog);
		m_chatLog->Show(false);
	}

	if (_layoutXml->NavigateToNode("chat_back_button"))
	{
		m_chatBackButton = new CUI3tButton();
		m_chatBackButton->SetAutoDelete(true);
		UIRightFrame->AttachChild(m_chatBackButton);
		xml_init.Init3tButton(*_layoutXml, "chat_back_button", 0, m_chatBackButton);
		m_chatBackButton->SetMessageTarget(this);
		m_chatBackButton->Show(false);
	}

	if (_layoutXml->NavigateToNode("chat_reply_button"))
	{
		for (u32 i = 0; i < PDA_CHAT_REPLY_BUTTONS; ++i)
		{
			CUI3tButton* button = new CUI3tButton();
			button->SetAutoDelete(true);
			UIRightFrame->AttachChild(button);
			xml_init.Init3tButton(*_layoutXml, "chat_reply_button", 0, button);
			const Fvector2 basePos = button->GetWndPos();
			button->SetWndPos(Fvector2().set(basePos.x, basePos.y + (button->GetHeight() + 6.0f) * i));
			button->SetMessageTarget(this);
			button->Show(false);
			m_chatReplyButtons.push_back(button);
		}
	}

	if (_layoutXml->NavigateToNode("hint_wnd"))
	{
		m_hint_wnd = UIHelper::CreateHint(*_layoutXml, "hint_wnd");
	}

	int leftStaticCount					= _layoutXml->GetNodesNum(_layoutXml->GetRoot(), "left_auto_static");
	for (int i = 0; i < leftStaticCount; ++i)
	{
		CUIStatic* leftStatic = new CUIStatic();
		leftStatic->SetAutoDelete(true);
		UIFrameContacts->AttachChild(leftStatic);
		xml_init.InitStatic(*_layoutXml, "left_auto_static", i, leftStatic);
	}

	int rightStaticCount					= _layoutXml->GetNodesNum(_layoutXml->GetRoot(), "right_auto_static");
	for (int i = 0; i < rightStaticCount; ++i)
	{
		CUIStatic* rightStatic = new CUIStatic();
		rightStatic->SetAutoDelete(true);
		UIRightFrame->AttachChild(rightStatic);
		xml_init.InitStatic(*_layoutXml, "right_auto_static", i, rightStatic);
	}

	m_leftFrameDefaultRect = UIFrameContacts->GetWndRect();
	m_listDefaultRect = UIListWnd->GetWndRect();
	if (m_emptyText)
	{
		m_emptyTextDefaultRect = m_emptyText->GetWndRect();
	}
	if (m_actionButton)
	{
		m_actionButtonDefaultPos = m_actionButton->GetWndPos();
		m_actionButtonDefaultSize = Fvector2().set(m_actionButton->GetWidth(), m_actionButton->GetHeight());
	}
	m_gamepad_legend = UIHelper::CreateGamepadLegend(*_layoutXml, "gamepad_legend", this, false);
}

void CUIPdaContactsWnd::Draw()
{
	inherited::Draw();
}

void CUIPdaContactsWnd::DrawHint()
{
	if (m_hint_wnd)
		m_hint_wnd->Draw();
}

void CUIPdaContactsWnd::Update()
{
	if (true == m_flags.test(flNeedUpdate))
	{
		UpdateInfo();
	}

	if (PdaContactsData* data = PdaContacts::GetData())
	{
		const u32 messageCount = static_cast<u32>(data->Messages.size());
		if (messageCount != m_lastMessageCount)
		{
			m_lastMessageCount = messageCount;
			if (m_chatActive)
			{
				RefreshChat();
			}
			else
			{
				Reload();
			}
		}
	}

	UpdateContactDistance();
	inherited::Update();
}

void CUIPdaContactsWnd::ResetContactDistance()
{
	m_detailsDistanceText = nullptr;
	m_detailsDistanceContact = u16(-1);
	m_detailsDistanceLast.clear();
}

void CUIPdaContactsWnd::SetContactDistanceText(u16 npcId, CUIStatic* control)
{
	m_detailsDistanceContact = npcId;
	m_detailsDistanceText = control;
	m_detailsDistanceLast.clear();
}

void CUIPdaContactsWnd::UpdateContactDistance()
{
	if (m_chatActive || !m_detailsDistanceText || m_detailsDistanceContact == u16(-1))
	{
		return;
	}

	xr_string text = xr_string(TranslateOrSelf("pda_contacts_info_distance").c_str()) + ": ";
	CObject* object = Level().Objects.net_Find(m_detailsDistanceContact);
	CEntityAlive* entity = object ? object->cast_entity_alive() : nullptr;
	if (entity)
	{
		string64 buffer;
		xr_sprintf(buffer, "%.0f m", Actor()->Position().distance_to(entity->Position()));
		text += buffer;
	}
	else
	{
		text += TranslateOrSelf("pda_contacts_info_offline").c_str();
	}

	if (text != m_detailsDistanceLast)
	{
		m_detailsDistanceLast = text;
		m_detailsDistanceText->SetText(text.c_str());
	}
}

void CUIPdaContactsWnd::SelectFirstItem()
{
	if (!UIListWnd)
	{
		return;
	}

	if (UIListWnd->GetSize() == 0)
	{
		UpdateActionButton();
		return;
	}

	CUIWindow* first = UIListWnd->GetItem(0);
	UIListWnd->SetSelected(first);

	if (CUIPdaContactItem* item = smart_cast<CUIPdaContactItem*>(first))
	{
		if (pInput->GetControllerMode() && item->m_frame_selected)
		{
			item->m_frame_selected->Show(true);
		}
	}
}

void CUIPdaContactsWnd::UpdateInfo()
{
	if (m_chatActive)
	{
		m_flags.set(flNeedUpdate, false);
		return;
	}

	ApplySectionLayout();

	if (UIRightFrameHeader)
		UIRightFrameHeader->Show(true);
	if (UIDetailsWnd)
		UIDetailsWnd->Show(true);
	if (m_chatHeader)
		m_chatHeader->Show(false);
	if (m_chatLog)
		m_chatLog->Show(false);
	if (m_chatBackButton)
		m_chatBackButton->Show(false);
	for (CUI3tButton* button : m_chatReplyButtons)
	{
		button->Show(false);
		button->Enable(false);
	}

	RemoveAll();

	if (m_hint_wnd)
		m_hint_wnd->set_text("");

	bool hasItems = false;

	switch (m_section)
	{
	case eContactsKnown:	FillKnownSection(hasItems); break;
	case eContactsNearby:	FillNearbySection(hasItems); break;
	case eContactsFeed:		FillFeedSection(hasItems); break;
	default:				break;
	}

	UpdateDateButton();

	if (m_emptyText)
	{
		m_emptyText->Show(!hasItems);
		if (!hasItems)
		{
			switch (m_section)
			{
			case eContactsKnown:	m_emptyText->SetTextST("pda_contacts_empty_known"); break;
			case eContactsNearby:	m_emptyText->SetTextST("pda_contacts_empty_nearby"); break;
			case eContactsFeed:		m_emptyText->SetTextST("pda_contacts_empty_feed"); break;
			default: break;
			}
		}
	}

	if (hasItems)
	{
		SelectRestoredOrFirstItem();
	}
	else
	{
		m_restoreContact = u16(-1);
		m_restoreMessage = 0;
		UpdateActionButton();
	}

	m_flags.set(flNeedUpdate, false);
}

void CUIPdaContactsWnd::ApplySectionLayout()
{
	if (!UIFrameContacts || !UIListWnd || !UIRightFrame)
	{
		return;
	}

	const bool wide = (!m_chatActive && m_section == eContactsFeed);
	if (wide)
	{
		const float rightEdge = UIRightFrame->GetWndPos().x + UIRightFrame->GetWidth();
		Frect frameRect = m_leftFrameDefaultRect;
		frameRect.x2 = rightEdge;
		UIFrameContacts->SetWndRect(frameRect);

		Frect listRect = m_listDefaultRect;
		listRect.x2 = listRect.x1 + (frameRect.x2 - frameRect.x1) - 6.0f;
		if (m_actionButton)
		{
			listRect.y2 = listRect.y1 + (m_listDefaultRect.y2 - m_listDefaultRect.y1) - m_actionButton->GetHeight() - 10.0f;
		}
		UIListWnd->SetWndRect(listRect);

		if (m_emptyText)
		{
			Frect emptyRect = m_emptyTextDefaultRect;
			emptyRect.x2 = emptyRect.x1 + (frameRect.x2 - frameRect.x1) - 20.0f;
			m_emptyText->SetWndRect(emptyRect);
		}

		if (m_actionButton)
		{
			if (m_actionButton->GetParent() != UIFrameContacts)
			{
				CUIWindow* oldParent = m_actionButton->GetParent();
				if (oldParent)
				{
					// DetachChild deletes auto-delete children; keep the button alive while reparenting.
					m_actionButton->SetAutoDelete(false);
					oldParent->DetachChild(m_actionButton);
					m_actionButton->SetAutoDelete(true);
				}
				UIFrameContacts->AttachChild(m_actionButton);
			}
			m_actionButton->SetWndSize(m_actionButtonDefaultSize);
			m_actionButton->SetWndPos(Fvector2().set(
				(frameRect.x2 - frameRect.x1) - m_actionButton->GetWidth() - 16.0f,
				(frameRect.y2 - frameRect.y1) - m_actionButton->GetHeight() - 6.0f));
		}

		UIRightFrame->Show(false);
		if (m_dateButton)
		{
			m_dateButton->Show(true);
			const float y = m_sectionTabs ? m_sectionTabs->GetWndPos().y : 36.0f;
			m_dateButton->SetWndPos(Fvector2().set((frameRect.x2 - frameRect.x1) - m_dateButton->GetWidth() - 10.0f, y));
		}
		m_generalWide = true;
		return;
	}

	UIFrameContacts->SetWndRect(m_leftFrameDefaultRect);
	UIListWnd->SetWndRect(m_listDefaultRect);
	if (m_dateButton)
	{
		m_dateButton->Show(false);
	}
	if (m_emptyText)
	{
		m_emptyText->SetWndRect(m_emptyTextDefaultRect);
	}
	if (m_actionButton && m_actionButton->GetParent() != UIRightFrame)
	{
		CUIWindow* oldParent = m_actionButton->GetParent();
		if (oldParent)
		{
			// DetachChild deletes auto-delete children; keep the button alive while reparenting.
			m_actionButton->SetAutoDelete(false);
			oldParent->DetachChild(m_actionButton);
			m_actionButton->SetAutoDelete(true);
		}
		UIRightFrame->AttachChild(m_actionButton);
		m_actionButton->SetWndSize(m_actionButtonDefaultSize);
		m_actionButton->SetWndPos(m_actionButtonDefaultPos);
	}
	UIRightFrame->Show(true);
	m_generalWide = false;
}

void CUIPdaContactsWnd::RefillListOnly()
{
	if (!UIListWnd)
	{
		return;
	}

	RemoveAll();
	bool hasItems = false;
	switch (m_section)
	{
	case eContactsKnown:	FillKnownSection(hasItems); break;
	case eContactsNearby:	FillNearbySection(hasItems); break;
	case eContactsFeed:		FillFeedSection(hasItems); break;
	default:				break;
	}
}

void CUIPdaContactsWnd::FillNearbySection(bool& hasItems)
{
	CPda* pPda = Actor()->GetPDA();
	if (!pPda)
	{
		return;
	}

	pPda->ActivePDAContacts(m_pda_list);
	for (CInventoryOwner* owner : m_pda_list)
	{
		AddContact(owner);
		hasItems = true;
	}
}

void CUIPdaContactsWnd::FillKnownSection(bool& hasItems)
{
	PdaContactsData* data = PdaContacts::GetData();
	if (!data)
	{
		return;
	}

	for (const PdaContactRecord& record : data->Contacts)
	{
		if (!record.Known)
		{
			continue;
		}
		if (!ch_info_get_from_id(record.NpcId))
		{
			continue;
		}
		AddContactById(record.NpcId);
		hasItems = true;
	}

	// Unknown senders stay as "Unknown" message entries until they introduce themselves.
	for (const PdaContactRecord& record : data->Contacts)
	{
		if (record.Known)
		{
			continue;
		}

		const PdaContactMessage* last = PdaContacts::FindLastDirect(record.NpcId);
		if (last && last->Author == static_cast<u8>(EPdaContactAuthor::Npc))
		{
			AddMessageItem(last->Id);
			hasItems = true;
		}
	}
}

void CUIPdaContactsWnd::FillMessageSection(u8 channel, bool& hasItems)
{
	PdaContactsData* data = PdaContacts::GetData();
	if (!data)
	{
		return;
	}

	for (auto it = data->Messages.rbegin(); it != data->Messages.rend(); ++it)
	{
		if (it->Channel != channel)
		{
			continue;
		}
		AddMessageItem(it->Id);
		hasItems = true;
	}
}

void CUIPdaContactsWnd::FillFeedSection(bool& hasItems)
{
	PdaContactsData* data = PdaContacts::GetData();
	if (!data)
	{
		return;
	}

	const u32 today = PdaToday();
	if (m_feedDay == 0 || m_feedDay > today)
	{
		m_feedDay = today;
	}

	const u8 systemChannel = static_cast<u8>(EPdaContactChannel::System);
	const u8 generalChannel = static_cast<u8>(EPdaContactChannel::General);
	const u8 systemAuthor = static_cast<u8>(EPdaContactAuthor::System);

	for (auto it = data->Messages.rbegin(); it != data->Messages.rend(); ++it)
	{
		if ((it->Channel != systemChannel && it->Channel != generalChannel) || PdaDayOf(it->Time) != m_feedDay)
		{
			continue;
		}

		// Older saves could contain both the System and the duplicated General copy of a tip.
		if (it->Channel == generalChannel && it->Author == systemAuthor)
		{
			bool duplicate = false;
			for (const PdaContactMessage& other : data->Messages)
			{
				if (other.Channel == systemChannel && other.Author == systemAuthor && other.Time == it->Time && other.Text == it->Text)
				{
					duplicate = true;
					break;
				}
			}
			if (duplicate)
			{
				continue;
			}
		}

		AddMessageItem(it->Id);
		hasItems = true;
	}
}

void CUIPdaContactsWnd::SelectRestoredOrFirstItem()
{
	if (!UIListWnd)
	{
		m_restoreContact = u16(-1);
		m_restoreMessage = 0;
		return;
	}

	CUIWindow* restored = nullptr;
	const u32 count = UIListWnd->GetSize();

	if (m_restoreMessage != 0)
	{
		for (u32 i = 0; i < count; ++i)
		{
			CUIWindow* window = UIListWnd->GetItem(i);
			CUIPdaFeedItem* feedItem = smart_cast<CUIPdaFeedItem*>(window);
			if (feedItem && feedItem->m_message_id == m_restoreMessage)
			{
				restored = window;
				break;
			}
		}
	}

	if (!restored && m_restoreContact != u16(-1))
	{
		for (u32 i = 0; i < count; ++i)
		{
			CUIWindow* window = UIListWnd->GetItem(i);
			CUIPdaContactItem* contactItem = smart_cast<CUIPdaContactItem*>(window);
			if (contactItem && contactItem->GetNpcId() == m_restoreContact)
			{
				restored = window;
				break;
			}
		}
	}

	m_restoreContact = u16(-1);
	m_restoreMessage = 0;

	if (!restored)
	{
		SelectFirstItem();
		return;
	}

	UIListWnd->SetSelected(restored);
	if (CUIPdaContactItem* item = smart_cast<CUIPdaContactItem*>(restored))
	{
		if (pInput->GetControllerMode() && item->m_frame_selected)
		{
			item->m_frame_selected->Show(true);
		}
	}
}

void CUIPdaContactsWnd::UpdateDateButton()
{
	if (!m_dateButton)
	{
		return;
	}

	const u32 today = PdaToday();
	if (m_feedDay == 0 || m_feedDay > today)
	{
		m_feedDay = today;
	}

	const shared_str date = InventoryUtilities::GetDateAsString(static_cast<ALife::_TIME_ID>(m_feedDay) * PdaDayMs, InventoryUtilities::edpDateToDay);
	const shared_str prefix = TranslateOrSelf("pda_contacts_date_prefix");
	const xr_string text = xr_string(prefix.c_str()) + " " + date.c_str();
	m_dateButton->SetText(text.c_str());
}

void CUIPdaContactsWnd::OnDateClicked()
{
	PdaContactsData* data = PdaContacts::GetData();
	if (!data)
	{
		return;
	}

	const u32 today = PdaToday();
	const u8 systemChannel = static_cast<u8>(EPdaContactChannel::System);
	const u8 generalChannel = static_cast<u8>(EPdaContactChannel::General);
	xr_vector<u32> days;
	days.push_back(today);

	for (const PdaContactMessage& message : data->Messages)
	{
		if (message.Channel != systemChannel && message.Channel != generalChannel)
		{
			continue;
		}
		const u32 day = PdaDayOf(message.Time);
		if (day <= today && std::find(days.begin(), days.end(), day) == days.end())
		{
			days.push_back(day);
		}
	}

	std::sort(days.begin(), days.end(), [](u32 left, u32 right) { return left > right; });

	u32 current = m_feedDay;
	if (current == 0 || current > today)
	{
		current = today;
	}
	const auto it = std::find(days.begin(), days.end(), current);
	const size_t index = it == days.end() ? 0 : static_cast<size_t>(it - days.begin());
	m_feedDay = days[(index + 1) % days.size()];
	Reload();
}

void CUIPdaContactsWnd::AddMessageItem(u32 messageId)
{
	const PdaContactMessage* message = PdaContacts::FindMessage(messageId);
	if (!message)
	{
		return;
	}

	CUIPdaFeedItem* item = new CUIPdaFeedItem(this, messageId);
	UIListWnd->AddWindow(item, true);
	const float listWidth = UIListWnd->GetDesiredChildWidth();
	item->SetWndRect(Frect().set(0, 0, listWidth, PDA_FEED_ITEM_HEIGHT));

	CUIXmlInit xml_init;
	item->m_time = new CUIStatic();
	item->m_time->SetAutoDelete(true);
	item->AttachChild(item->m_time);
	xml_init.InitStatic(*_layoutXml, "feed_item:time", 0, item->m_time);

	item->m_author = new CUIStatic();
	item->m_author->SetAutoDelete(true);
	item->AttachChild(item->m_author);
	xml_init.InitStatic(*_layoutXml, "feed_item:author", 0, item->m_author);

	item->m_text = new CUIStatic();
	item->m_text->SetAutoDelete(true);
	item->AttachChild(item->m_text);
	xml_init.InitStatic(*_layoutXml, "feed_item:text", 0, item->m_text);

	item->m_author->SetWidth(listWidth - 116.0f);
	item->m_text->SetWidth(listWidth - 8.0f);

	const shared_str time = InventoryUtilities::GetTimeAsString(message->Time, InventoryUtilities::etpTimeToMinutes);
	item->m_time->SetText(time.c_str());

	shared_str author;
	if (message->Author == static_cast<u8>(EPdaContactAuthor::Actor))
	{
		author = g_pStringTable->translate("pda_contacts_you_name");
	}
	else if (message->Author == static_cast<u8>(EPdaContactAuthor::System))
	{
		author = PdaContacts::GetSystemName();
	}
	else
	{
		author = PdaContacts::GetDisplayName(message->ContactId);
	}
	item->m_author->SetText(author.c_str());
	item->m_text->SetText(message->Text.c_str());
}

void CUIPdaContactsWnd::AddContact(CInventoryOwner* owner)
{
	VERIFY(owner);

	CUIPdaContactItem* pItem		= nullptr;
	pItem							= new CUIPdaContactItem(this);
	UIListWnd->AddWindow			(pItem, true);
	pItem->Init						(0,0,UIListWnd->GetWidth(),85);
	pItem->InitCharacter			(owner);
	pItem->m_data					= (void*)owner;
	pItem->set_hint_wnd				(m_hint_wnd);
	pItem->set_hint_delay			(0);
}

void CUIPdaContactsWnd::AddContactById(u16 npcId)
{
	if (!ch_info_get_from_id(npcId))
	{
		return;
	}

	CUIPdaContactItem* pItem		= new CUIPdaContactItem(this);
	UIListWnd->AddWindow			(pItem, true);
	pItem->Init						(0,0,UIListWnd->GetWidth(),85);
	pItem->InitCharacter			(npcId);
	pItem->m_data					= nullptr;
	pItem->set_hint_wnd				(m_hint_wnd);
	pItem->set_hint_delay			(0);
}

void CUIPdaContactsWnd::RemoveAll()
{
	UIListWnd->Clear		();
	ResetContactDistance();
	if (UIDetailsWnd)
		UIDetailsWnd->Clear		();

	m_selectedContact = u16(-1);
	m_selectedMessage = 0;
	UpdateActionButton();
}

void CUIPdaContactsWnd::Reload()
{
	m_flags.set(flNeedUpdate, true);
}

void CUIPdaContactsWnd::Reset()
{
	inherited::Reset			();
	Reload						();
}

void CUIPdaContactsWnd::OnContactSelected(u16 npcId)
{
	if (m_chatActive)
	{
		if (PdaContacts::IsKnown(npcId) || PdaContacts::HasIncoming(npcId))
		{
			StartChat(npcId);
		}
		else
		{
			EndChat();
		}
	}

	m_selectedContact = npcId;
	m_selectedMessage = 0;
	UpdateActionButton();
}

void CUIPdaContactsWnd::OnMessageSelected(u32 messageId)
{
	PdaContactMessage* message = PdaContacts::FindMessage(messageId);
	if (m_chatActive && message)
	{
		const bool direct = message->Channel == static_cast<u8>(EPdaContactChannel::Direct);
		const bool generalReply = message->Channel == static_cast<u8>(EPdaContactChannel::General)
			&& message->Replyable && message->ContactId != u16(-1) && PdaContacts::IsKnown(message->ContactId);
		if (message->ContactId != u16(-1) && (direct || generalReply))
		{
			StartChat(message->ContactId);
		}
		else
		{
			EndChat();
		}
	}

	m_selectedMessage = messageId;
	m_selectedContact = u16(-1);

	if (!message || !UIDetailsWnd)
	{
		UpdateActionButton();
		return;
	}

	ResetContactDistance();
	UIDetailsWnd->Clear();

	const shared_str time = InventoryUtilities::GetTimeAsString(message->Time, InventoryUtilities::etpTimeToMinutes);
	shared_str author;
	if (message->Author == static_cast<u8>(EPdaContactAuthor::Actor))
	{
		author = g_pStringTable->translate("pda_contacts_you_name");
	}
	else if (message->Author == static_cast<u8>(EPdaContactAuthor::System))
	{
		author = PdaContacts::GetSystemName();
	}
	else
	{
		author = PdaContacts::GetDisplayName(message->ContactId);
	}

	xr_string header = xr_string("[") + time.c_str() + "] " + author.c_str();
	{
		CUIStatic* pSt = nullptr;
		ADD_TEXT_TO_VIEW3(header.c_str(), pSt, UIDetailsWnd);
	}
	{
		CUIStatic* pSt = nullptr;
		ADD_TEXT_TO_VIEW3(message->Text.c_str(), pSt, UIDetailsWnd);
	}

	UpdateActionButton();
}

void CUIPdaContactsWnd::UpdateActionButton()
{
	if (!m_actionButton)
	{
		return;
	}

	if (m_chatActive)
	{
		m_actionButton->Show(false);
		m_actionButton->Enable(false);
		return;
	}

	const char* textId = nullptr;

	if (m_selectedMessage != 0)
	{
		PdaContactMessage* message = PdaContacts::FindMessage(m_selectedMessage);
		if (message && message->ContactId != u16(-1))
		{
			if (m_section == eContactsFeed)
			{
				if (message->Replyable && PdaContacts::IsKnown(message->ContactId))
				{
					textId = "pda_contacts_btn_reply";
				}
			}
			else if (m_section == eContactsKnown)
			{
				if (!PdaContacts::IsKnown(message->ContactId) && PdaContacts::HasIncoming(message->ContactId))
				{
					textId = "pda_contacts_btn_read";
				}
			}
		}
	}
	else if (m_selectedContact != u16(-1))
	{
		if (m_section != eContactsFeed && PdaContacts::IsKnown(m_selectedContact))
		{
			textId = "pda_contacts_btn_write";
		}
	}

	if (textId)
	{
		m_actionButton->SetTextST(textId);
		m_actionButton->Enable(true);
		m_actionButton->Show(true);
	}
	else
	{
		m_actionButton->Enable(false);
		m_actionButton->Show(false);
	}
}

void CUIPdaContactsWnd::OnActionClicked()
{
	if (m_chatActive)
	{
		return;
	}

	u16 npcId = u16(-1);

	if (m_selectedMessage != 0)
	{
		PdaContactMessage* message = PdaContacts::FindMessage(m_selectedMessage);
		if (!message || message->ContactId == u16(-1))
		{
			return;
		}
		if (m_section == eContactsFeed)
		{
			if (!message->Replyable || !PdaContacts::IsKnown(message->ContactId))
			{
				return;
			}
		}
		npcId = message->ContactId;
	}
	else if (m_selectedContact != u16(-1))
	{
		if (!PdaContacts::IsKnown(m_selectedContact))
		{
			return;
		}
		npcId = m_selectedContact;
	}

	if (npcId != u16(-1))
	{
		StartChat(npcId);
	}
}

void CUIPdaContactsWnd::OnChatBack()
{
	if (m_chatActive)
	{
		EndChat();
	}
}

void CUIPdaContactsWnd::StartChat(u16 npcId)
{
	if (!PdaContacts::IsKnown(npcId) && !PdaContacts::HasIncoming(npcId))
	{
		return;
	}

	if (!m_chatActive)
	{
		m_restoreContact = m_selectedContact;
		m_restoreMessage = m_selectedMessage;
	}

	const bool wasWide = m_generalWide;
	m_chatActive = true;
	m_chatContact = npcId;
	PdaContacts::MarkDirectRead(npcId);
	ApplySectionLayout();
	if (wasWide)
	{
		RefillListOnly();
	}

	CInifile* ini = OpenChatConfig();
	const shared_str chatSection = GetChatConfigSection(ini, npcId);
	if (PdaContacts::IsKnown(npcId) && !HasDirectMessages(npcId))
	{
		shared_str greetingId = "pda_chat_greeting";
		if (ini && ini->section_exist(chatSection) && ini->line_exist(chatSection, "greeting"))
		{
			greetingId = ini->r_string(chatSection, "greeting");
		}
		const shared_str greeting = TranslateOrSelf(greetingId);
		PdaContacts::AddMessage(npcId, EPdaContactChannel::Direct, EPdaContactAuthor::Npc, greeting.c_str(), true, false);
	}

	if (UIRightFrame)		UIRightFrame->Show(true);
	if (UIRightFrameHeader)	UIRightFrameHeader->Show(false);
	if (UIDetailsWnd)		UIDetailsWnd->Show(false);
	if (m_actionButton)
	{
		m_actionButton->Show(false);
		m_actionButton->Enable(false);
	}
	if (m_emptyText)		m_emptyText->Show(false);
	if (m_chatHeader)		m_chatHeader->Show(true);
	if (m_chatLog)			m_chatLog->Show(true);
	if (m_chatBackButton)	m_chatBackButton->Show(true);

	if (m_chatHeader)
	{
		const shared_str title = g_pStringTable->translate("pda_contacts_chat_title");
		const shared_str name = PdaContacts::GetDisplayName(npcId);
		xr_string header = xr_string(title.c_str()) + ": " + name.c_str();
		m_chatHeader->SetText(header.c_str());
	}

	RefreshChat();

	const char* options = nullptr;
	if (ini && ini->section_exist(chatSection) && ini->line_exist(chatSection, "options"))
	{
		options = ini->r_string(chatSection, "options");
	}
	RefreshReplyButtons(options);
	xr_delete(ini);
}

void CUIPdaContactsWnd::EndChat()
{
	if (!m_chatActive)
	{
		return;
	}

	m_chatActive = false;
	m_chatContact = u16(-1);
	m_chatOptions.clear();

	for (CUI3tButton* button : m_chatReplyButtons)
	{
		button->Show(false);
		button->Enable(false);
	}
	if (m_chatHeader)		m_chatHeader->Show(false);
	if (m_chatLog)			m_chatLog->Show(false);
	if (m_chatBackButton)	m_chatBackButton->Show(false);

	Reload();
}

void CUIPdaContactsWnd::RefreshChat()
{
	if (!m_chatLog)
	{
		return;
	}

	m_chatLog->Clear();

	PdaContactsData* data = PdaContacts::GetData();
	if (!data)
	{
		return;
	}

	for (const PdaContactMessage& message : data->Messages)
	{
		if (message.Channel != static_cast<u8>(EPdaContactChannel::Direct) || message.ContactId != m_chatContact)
		{
			continue;
		}

		const bool fromActor = message.Author == static_cast<u8>(EPdaContactAuthor::Actor);
		const shared_str time = InventoryUtilities::GetTimeAsString(message.Time, InventoryUtilities::etpTimeToMinutes);
		const shared_str author = fromActor ? g_pStringTable->translate("pda_contacts_you_name") : PdaContacts::GetDisplayName(m_chatContact);

		shared_str iconName = "ui_iconsTotal_grouping";
		if (fromActor)
		{
			iconName = Actor()->CharacterInfo().IconName();
		}
		else if (CSE_ALifeTraderAbstract* trader = ch_info_get_from_id(m_chatContact))
		{
			CCharacterInfo chInfo;
			chInfo.Init(trader);
			iconName = chInfo.IconName();
		}
		if (!iconName.size())
		{
			iconName = "ui_iconsTotal_grouping";
		}

		CUIPdaChatItem* item = new CUIPdaChatItem();
		item->SetAutoDelete(true);
		const float rowWidth = m_chatLog->GetDesiredChildWidth();

		CUIXmlInit xml_init;
		item->m_icon = new CUIStatic();
		item->m_icon->SetAutoDelete(true);
		item->AttachChild(item->m_icon);
		xml_init.InitStatic(*_layoutXml, "chat_item:icon", 0, item->m_icon);
		item->m_icon->InitTexture(iconName.c_str());
		item->m_icon->SetStretchTexture(true);

		item->m_header = new CUIStatic();
		item->m_header->SetAutoDelete(true);
		item->AttachChild(item->m_header);
		xml_init.InitStatic(*_layoutXml, "chat_item:header", 0, item->m_header);

		item->m_text = new CUIStatic();
		item->m_text->SetAutoDelete(true);
		item->AttachChild(item->m_text);
		xml_init.InitStatic(*_layoutXml, "chat_item:text", 0, item->m_text);

		const float iconWidth = item->m_icon->GetWidth();
		const float gap = 8.0f;
		const float textWidth = rowWidth - iconWidth - gap - 2.0f;
		if (fromActor)
		{
			// Own messages are aligned to the right, avatar on the right edge.
			item->m_icon->SetWndPos(Fvector2().set(rowWidth - iconWidth, item->m_icon->GetWndPos().y));
			item->m_header->SetWndPos(Fvector2().set(0.0f, item->m_header->GetWndPos().y));
			item->m_text->SetWndPos(Fvector2().set(0.0f, item->m_text->GetWndPos().y));
			item->m_header->SetTextAlignment(CGameFont::alRight);
			item->m_text->SetTextAlignment(CGameFont::alRight);
		}
		else
		{
			// Reply messages are aligned to the left, avatar on the left edge.
			const float textX = iconWidth + gap;
			item->m_header->SetWndPos(Fvector2().set(textX, item->m_header->GetWndPos().y));
			item->m_text->SetWndPos(Fvector2().set(textX, item->m_text->GetWndPos().y));
			item->m_header->SetTextAlignment(CGameFont::alLeft);
			item->m_text->SetTextAlignment(CGameFont::alLeft);
		}
		item->m_header->SetWidth(textWidth);
		item->m_text->SetWidth(textWidth);

		xr_string header = xr_string(author.c_str()) + ", " + time.c_str();
		item->m_header->SetText(header.c_str());
		item->m_text->SetText(message.Text.c_str());
		item->m_text->AdjustHeightToText();

		float rowHeight = item->m_text->GetWndPos().y + item->m_text->GetHeight() + 6.0f;
		const float iconHeight = item->m_icon->GetWndPos().y + item->m_icon->GetHeight() + 5.0f;
		if (rowHeight < iconHeight)
		{
			rowHeight = iconHeight;
		}

		m_chatLog->AddWindow(item, true);
		item->SetWndRect(Frect().set(0, 0, rowWidth, rowHeight));
	}

	m_chatLog->ScrollToEnd();
}

void CUIPdaContactsWnd::RefreshReplyButtons(const char* options)
{
	ParseOptionList(options, m_chatOptions);

	for (CUI3tButton* button : m_chatReplyButtons)
	{
		button->Show(false);
		button->Enable(false);
	}

	if (!PdaContacts::IsKnown(m_chatContact))
	{
		m_chatOptions.clear();
		return;
	}

	CInifile* ini = OpenChatConfig();
	if (!ini)
	{
		return;
	}

	const u32 available = static_cast<u32>(m_chatOptions.size());
	const u32 limit = static_cast<u32>(m_chatReplyButtons.size());
	const u32 count = available < limit ? available : limit;
	for (u32 i = 0; i < count; ++i)
	{
		const char* section = m_chatOptions[i].c_str();
		if (!ini->section_exist(section) || !ini->line_exist(section, "text"))
		{
			continue;
		}

		CUI3tButton* button = m_chatReplyButtons[i];
		button->SetTextST(ini->r_string(section, "text"));
		button->Enable(true);
		button->Show(true);
	}
	xr_delete(ini);
}

void CUIPdaContactsWnd::OnReplyClicked(u32 index)
{
	if (!m_chatActive || index >= m_chatOptions.size())
	{
		return;
	}

	CInifile* ini = OpenChatConfig();
	if (!ini)
	{
		return;
	}

	const char* section = m_chatOptions[index].c_str();
	if (!ini->section_exist(section))
	{
		xr_delete(ini);
		return;
	}

	const bool hasText = ini->line_exist(section, "text");
	const bool hasReply = ini->line_exist(section, "reply");
	if (!hasText || !hasReply)
	{
		xr_delete(ini);
		return;
	}

	const shared_str actorText = TranslateOrSelf(ini->r_string(section, "text"));
	const shared_str npcText = TranslateOrSelf(ini->r_string(section, "reply"));
	const bool close = ini->line_exist(section, "close") && ini->r_bool(section, "close");
	xr_string nextOptions;
	if (ini->line_exist(section, "options"))
	{
		nextOptions = ini->r_string(section, "options");
	}
	xr_delete(ini);

	PdaContacts::AddMessage(m_chatContact, EPdaContactChannel::Direct, EPdaContactAuthor::Actor, actorText.c_str(), true, false);
	PdaContacts::AddMessage(m_chatContact, EPdaContactChannel::Direct, EPdaContactAuthor::Npc, npcText.c_str(), true, false);

	RefreshChat();

	if (close)
	{
		EndChat();
		return;
	}

	RefreshReplyButtons(nextOptions.c_str());
}

bool CUIPdaContactsWnd::OnGamepadKeyAction(int id, EUIMessages gamepad_action)
{
	if (gamepad_action == WINDOW_KEY_PRESSED)
	{
		if (is_binded(kUI_UP, id))
		{
			ActionRepeaters()->SetActionStarted(this, kUI_UP);
			CUIPdaContactItem* itm = smart_cast<CUIPdaContactItem*>(UIListWnd->GetSelected());
			if (itm && itm->m_frame_selected)
			{
				itm->m_frame_selected->Show(false);
			}
			UIListWnd->MoveSelectionUp(true);
			itm = smart_cast<CUIPdaContactItem*>(UIListWnd->GetSelected());
			if (itm && itm->m_frame_selected)
			{
				itm->m_frame_selected->Show(true);
			}
			if (UIListWnd->GetSelected())
			{
				const float barHeight = UIListWnd->ScrollBar() ? UIListWnd->ScrollBar()->GetHeight() : 0.0f;
				UIListWnd->ScrollToItem(UIListWnd->GetSelected(), iFloor(-barHeight / 2.0f + UIListWnd->GetSelected()->GetWndRect().height() / 2.0f));
			}
			return true;
		}
		else if (is_binded(kUI_DOWN, id))
		{
			ActionRepeaters()->SetActionStarted(this, kUI_DOWN);
			CUIPdaContactItem* itm = smart_cast<CUIPdaContactItem*>(UIListWnd->GetSelected());
			if (itm && itm->m_frame_selected)
			{
				itm->m_frame_selected->Show(false);
			}
			UIListWnd->MoveSelectionDown(true);
			itm = smart_cast<CUIPdaContactItem*>(UIListWnd->GetSelected());
			if (itm && itm->m_frame_selected)
			{
				itm->m_frame_selected->Show(true);
			}
			if (UIListWnd->GetSelected())
			{
				const float barHeight = UIListWnd->ScrollBar() ? UIListWnd->ScrollBar()->GetHeight() : 0.0f;
				UIListWnd->ScrollToItem(UIListWnd->GetSelected(), iFloor(-barHeight / 2.0f + UIListWnd->GetSelected()->GetWndRect().height() / 2.0f));
			}
			return true;
		}
	}

	return inherited::OnGamepadKeyAction(id, gamepad_action);
}

bool CUIPdaContactsWnd::OnGamepadKeyHold(int id)
{
	if (is_binded(kUI_UP, id))
	{
		if (ActionRepeaters()->CanRepeatActionNow(this, kUI_UP))
		{
			CUIPdaContactItem* itm = smart_cast<CUIPdaContactItem*>(UIListWnd->GetSelected());
			if (itm && itm->m_frame_selected)
			{
				itm->m_frame_selected->Show(false);
			}
			UIListWnd->MoveSelectionUp(false);
			itm = smart_cast<CUIPdaContactItem*>(UIListWnd->GetSelected());
			if (itm && itm->m_frame_selected)
			{
				itm->m_frame_selected->Show(true);
			}
			if (UIListWnd->GetSelected())
			{
				const float barHeight = UIListWnd->ScrollBar() ? UIListWnd->ScrollBar()->GetHeight() : 0.0f;
				UIListWnd->ScrollToItem(UIListWnd->GetSelected(), iFloor(-barHeight / 2.0f + UIListWnd->GetSelected()->GetWndRect().height() / 2.0f));
			}
		}
		return true;
	}
	else if (is_binded(kUI_DOWN, id))
	{
		if (ActionRepeaters()->CanRepeatActionNow(this, kUI_DOWN))
		{
			CUIPdaContactItem* itm = smart_cast<CUIPdaContactItem*>(UIListWnd->GetSelected());
			if (itm && itm->m_frame_selected)
			{
				itm->m_frame_selected->Show(false);
			}
			UIListWnd->MoveSelectionDown(false);
			itm = smart_cast<CUIPdaContactItem*>(UIListWnd->GetSelected());
			if (itm && itm->m_frame_selected)
			{
				itm->m_frame_selected->Show(true);
			}
			if (UIListWnd->GetSelected())
			{
				const float barHeight = UIListWnd->ScrollBar() ? UIListWnd->ScrollBar()->GetHeight() : 0.0f;
				UIListWnd->ScrollToItem(UIListWnd->GetSelected(), iFloor(-barHeight / 2.0f + UIListWnd->GetSelected()->GetWndRect().height() / 2.0f));
			}
		}
		return true;
	}

	return inherited::OnGamepadKeyHold(id);
}


u16 CUIPdaContactItem::GetNpcId() const
{
	return UIInfo ? UIInfo->OwnerID() : u16(-1);
}

void CUIPdaContactItem::SetSelected	(bool b)
{
	CUISelectable::SetSelected(b);

	if (!b || !m_cw->UIDetailsWnd)
	{
		return;
	}

	const u16 npcId = UIInfo->OwnerID();
	m_cw->OnContactSelected(npcId);

	m_cw->ResetContactDistance();
	m_cw->UIDetailsWnd->Clear		();
	CSE_ALifeTraderAbstract*	T = ch_info_get_from_id(npcId);
	if (!T)
	{
		return;
	}
	CCharacterInfo				chInfo;
	chInfo.Init					(T);

	auto addLine = [this](const xr_string& text) -> CUIStatic*
	{
		CUIStatic* pSt = nullptr;
		ADD_TEXT_TO_VIEW3(text.c_str(), pSt, m_cw->UIDetailsWnd);
		return pSt;
	};

	addLine(xr_string(TranslateOrSelf("pda_contacts_info_name").c_str()) + ": " + T->m_character_name.c_str());
	addLine(xr_string(TranslateOrSelf("pda_contacts_info_faction").c_str()) + ": " + TranslateOrSelf(chInfo.Community().id().c_str()).c_str());
	addLine(xr_string(TranslateOrSelf("pda_contacts_info_rank").c_str()) + ": " + TranslateOrSelf(InventoryUtilities::GetRankAsText(chInfo.Rank().value())).c_str());
	addLine(xr_string(TranslateOrSelf("pda_contacts_info_reputation").c_str()) + ": " + TranslateOrSelf(InventoryUtilities::GetReputationAsText(chInfo.Reputation().value())).c_str());

	if (CSE_ALifeTraderAbstract* actorInfo = ch_info_get_from_id(Actor()->ID()))
	{
		const s32 goodwill = RELATION_REGISTRY().GetAttitude(T, actorInfo);
		addLine(xr_string(TranslateOrSelf("pda_contacts_info_attitude").c_str()) + ": " + TranslateOrSelf(InventoryUtilities::GetGoodwillAsText(goodwill)).c_str());
	}

	CObject* object = Level().Objects.net_Find(npcId);
	CEntityAlive* entity = object ? object->cast_entity_alive() : nullptr;
	CUIStatic* distanceLine = nullptr;
	if (entity)
	{
		string64 buffer;
		xr_sprintf(buffer, "%.0f m", Actor()->Position().distance_to(entity->Position()));
		distanceLine = addLine(xr_string(TranslateOrSelf("pda_contacts_info_distance").c_str()) + ": " + buffer);
	}
	else
	{
		distanceLine = addLine(xr_string(TranslateOrSelf("pda_contacts_info_distance").c_str()) + ": " + TranslateOrSelf("pda_contacts_info_offline").c_str());
	}
	m_cw->SetContactDistanceText(npcId, distanceLine);

	const shared_str bio = TranslateOrSelf(chInfo.Bio());
	if (bio.size() > 0)
	{
		addLine(xr_string(""));
		addLine(xr_string(bio.c_str()));
	}
}

bool CUIPdaContactItem::OnMouseDown(int mouse_btn)
{
	if (mouse_btn != MOUSE_1)
	{
		return false;
	}

	m_cw->UIListWnd->SetSelected(this);
	return true;
}

void CUIPdaContactItem::OnFocusReceive()
{
	inherited::OnFocusReceive();

	if (get_hint_wnd())
	{
		SetHintText();
	}
}

void CUIPdaContactItem::SetHintText()
{
	CSE_ALifeTraderAbstract* T = ch_info_get_from_id(UIInfo->OwnerID());
	if (!T)
	{
		set_hint_text("");
		return;
	}

	const char* stalkersKilled = "0";
	const char* mutantsKilled = "0";
	const char* artsFound = "0";
	const char* itemsSold = "0";

	bool cocFunctorsExist = false;
	luabind::functor<const char*> functorGetStalkersKilled;
	if (ai().script_engine().functor("pda.coc_contacts_get_stalkers_killed", functorGetStalkersKilled))
	{
		stalkersKilled = functorGetStalkersKilled(UIInfo->OwnerID());
		cocFunctorsExist = true;
	}

	luabind::functor<const char*> functorGetMutantsKilled;
	if (ai().script_engine().functor("pda.coc_contacts_get_mutants_killed", functorGetMutantsKilled))
	{
		mutantsKilled = functorGetMutantsKilled(UIInfo->OwnerID());
		cocFunctorsExist = true;
	}

	luabind::functor<const char*> functorGetArtsFound;
	if (ai().script_engine().functor("pda.coc_contacts_get_arts_found", functorGetArtsFound))
	{
		artsFound = functorGetArtsFound(UIInfo->OwnerID());
		cocFunctorsExist = true;
	}

	luabind::functor<const char*> functorGetItemsSold;
	if (ai().script_engine().functor("pda.coc_contacts_get_items_sold", functorGetItemsSold))
	{
		itemsSold = functorGetItemsSold(UIInfo->OwnerID());
		cocFunctorsExist = true;
	}

	xr_string str = "%c[255, 255, 160, 255] %c[default]";
	str += T->m_character_name.c_str();
	if (cocFunctorsExist)
	{
		str += "\\n \\n %c[255, 215, 215, 215]";
		str += g_pStringTable->translate("st_mm_pda_statistics").c_str();
		str += ": %c[default] \\n%c[255, 160, 160, 160]";
		str += g_pStringTable->translate("st_mm_pda_stalkers_killed").c_str();
		str += ": %c[default] ";
		str += stalkersKilled;
		str += "\\n%c[255, 160, 160, 160]";
		str += g_pStringTable->translate("st_mm_pda_mutants_killed").c_str();
		str += ": %c[default] ";
		str += mutantsKilled;
		str += "\\n%c[255, 160, 160, 160]";
		str += g_pStringTable->translate("st_mm_pda_artes_found").c_str();
		str += ": %c[default] ";
		str += artsFound;
		str += "\\n%c[255, 160, 160, 160]";
		str += g_pStringTable->translate("st_mm_pda_items_sold").c_str();
		str += ": %c[default] ";
		str += itemsSold;
	}

	set_hint_text(str.c_str());
}

void CUIPdaFeedItem::SetSelected(bool b)
{
	CUISelectable::SetSelected(b);
	if (b && m_cw)
	{
		m_cw->OnMessageSelected(m_message_id);
	}
}

bool CUIPdaFeedItem::OnMouseDown(int mouse_btn)
{
	if (mouse_btn != MOUSE_1 || !m_cw)
	{
		return false;
	}

	m_cw->UIListWnd->SetSelected(this);
	return true;
}
