#pragma once

#include "../../xrUI/Widgets/UIWindow.h"


class CUIFrameWindow;
class CUIFrameLineWnd;
class CUIStatic;
class CUI3dStatic;
class CUIAnimatedStatic;
class CUIScrollView;
class CInventoryOwner;
class UIHint;
class CUIGamepadLegend;
class CUIXml;
class CUITabControl;
class CUI3tButton;

class CUIPdaContactsWnd: public CUIWindow  
{
private:
	typedef CUIWindow inherited;
	enum				{flNeedUpdate  =(1<<0),};
	Flags8				m_flags;
	xr_vector<CInventoryOwner*>	m_pda_list;
	enum EContactSection : u32
	{
		eContactsKnown = 0,
		eContactsNearby,
		eContactsFeed,
		eContactsSectionCount
	};
	EContactSection		m_section = eContactsKnown;
	CUITabControl*		m_sectionTabs = nullptr;
	CUIStatic*			m_emptyText = nullptr;
	CUIWindow* m_card = nullptr;
	CUIWindow* m_fullHeader = nullptr;
	CUIWindow* m_compactHeader = nullptr;
	Frect m_fullFields[5]{};
	Frect m_compactFields[5]{};
	Frect m_fullDetails{};
	CUI3dStatic* m_portrait = nullptr;
	CUIStatic* m_photo = nullptr;
	CUIStatic* m_fields[5]{};
	CUIStatic* m_noSelection = nullptr;
	u16 m_modelId = u16(-1);
	Fmatrix m_headFacing;
	u32 m_nextDistance = 0;
	void UpdatePortrait();
	CUI3tButton*		m_actionButton = nullptr;
	CUI3tButton*		m_dateButton = nullptr;
	class CUICheckButton* m_dialogCheck = nullptr;
	CUIStatic* m_dialogLabel = nullptr;
	CUIStatic* m_dialogEmpty = nullptr;
	CUIStatic* m_dialogDivider = nullptr;
	CUIScrollView* m_dialogList = nullptr;
	size_t m_newsCount = 0;
	u32 m_displayedDialogDay = 0;
	CUI3tButton*		m_chatBackButton = nullptr;
	CUIStatic*			m_chatHeader = nullptr;
	CUIScrollView*		m_chatLog = nullptr;
	xr_vector<CUI3tButton*>	m_chatReplyButtons;
	xr_vector<shared_str>	m_chatOptions;
	bool				m_chatActive = false;
	u16					m_chatContact = u16(-1);
	u16					m_selectedContact = u16(-1);
	u32					m_selectedMessage = 0;
	Frect				m_leftFrameDefaultRect;
	Frect				m_listDefaultRect;
	Frect				m_emptyTextDefaultRect;
	Fvector2			m_actionButtonDefaultPos;
	Fvector2			m_actionButtonDefaultSize;
	bool				m_generalWide = false;
	u32					m_feedDay = 0;
	u16					m_restoreContact = u16(-1);
	u32					m_restoreMessage = 0;
	u32					m_lastMessageCount = 0;
	CUIStatic*				m_detailsDistanceText = nullptr;
	u16							m_detailsDistanceContact = u16(-1);
	xr_string					m_detailsDistanceLast;
public:
								CUIPdaContactsWnd		();
	virtual						~CUIPdaContactsWnd		();

	void						Init					();


	virtual void				Draw					();
	virtual void				Update					();
	virtual void				DrawHint				();
	virtual void				Reset					();

	virtual bool				OnGamepadKeyAction		(int id, EUIMessages gamepad_action);
	virtual bool				OnGamepadKeyHold		(int id);

	virtual void				Show					(bool status);
	virtual void				SendMessage				(CUIWindow* pWnd, s16 msg, void* pData);

	void 						AddContact				(CInventoryOwner* pda);
	void						AddContactById			(u16 npcId);
	void 						RemoveAll				();
	void 						Reload					();
	void 						UpdateInfo				();

	void						OnContactSelected(u16 npcId);
	bool ShowDossier(u16 id, const char* name, const char* icon, const char* faction, const char* rank, const char* reputation, const char* attitude);
	CUITabControl* Sections() { return m_sectionTabs; }
	void						OnMessageSelected		(u32 messageId);
	void						ResetContactDistance	();
	void						SetContactDistanceText	(u16 npcId, CUIStatic* control);
	void						UpdateContactDistance	();

	CUIScrollView*				UIListWnd;
	CUIScrollView*				UIDetailsWnd;
	UIHint*						m_hint_wnd;
	CUIGamepadLegend*			m_gamepad_legend = nullptr;

	virtual CUIWindow* ui_cast_window() { return this; }

protected:
	void						UpdateActionButton		();
	void						OnActionClicked			();
	void						OnChatBack				();
	void						StartChat				(u16 npcId);
	void						EndChat					();
	void						RefreshChat				();
	void						RefreshReplyButtons		(const char* options);
	void						OnReplyClicked			(u32 index);
	void						FillKnownSection		(bool& hasItems);
	void						FillNearbySection		(bool& hasItems);
	void						FillMessageSection		(u8 channel, bool& hasItems);
	void						FillFeedSection			(bool& hasItems);
	void						SelectRestoredOrFirstItem();
	void						UpdateDateButton		();
	void						OnDateClicked			();
	void						AddMessageItem			(u32 messageId);
	void						SelectFirstItem			();
	void						ApplySectionLayout		();
	void						RefillListOnly			();

	CUIXml*						_layoutXml = nullptr;
	CUIFrameWindow*				m_background;
	CUIFrameWindow*				UIFrameContacts;
	CUIFrameLineWnd*			UIContactsHeader;
	CUIFrameWindow*				UIRightFrame;
	CUIFrameLineWnd*			UIRightFrameHeader;
	CUIAnimatedStatic*			UIAnimation;
};

#include "UIPdaListItem.h"
class CUIPdaContactItem :public CUIPdaListItem, public CUISelectable
{
	CUIPdaContactsWnd*			m_cw;
private:
	typedef CUIPdaListItem inherited;
public:
								CUIPdaContactItem		(CUIPdaContactsWnd* cw)		{m_cw = cw;}
	virtual						~CUIPdaContactItem		() = default;
	virtual void				SetSelected				(bool b);
	virtual bool				OnMouseDown				(int mouse_btn);

	virtual CUIWindow* ui_cast_window() { return this; }
	virtual CUISelectable* ui_cast_selectable() { return this; }

	virtual void				OnFocusReceive			();
			void				SetHintText				();
			u16					GetNpcId				() const;
};

class CUIPdaFeedItem : public CUIWindow, public CUISelectable
{
public:
	CUIPdaContactsWnd*			m_cw = nullptr;
	u32							m_message_id = 0;
	CUIPdaFeedItem* m_cells[2]{};
	CUIStatic*					m_time = nullptr;
	CUIStatic*					m_author = nullptr;
	CUIStatic*					m_text = nullptr;
public:
								CUIPdaFeedItem			(CUIPdaContactsWnd* cw, u32 messageId)
									: m_cw(cw), m_message_id(messageId) {}
	virtual						~CUIPdaFeedItem			() = default;
	virtual void				SetSelected				(bool b);
	virtual bool				OnMouseDown				(int mouse_btn);

	virtual CUIWindow* ui_cast_window() { return this; }
	virtual CUISelectable* ui_cast_selectable() { return this; }
};

class CUIPdaChatItem : public CUIWindow
{
public:
	CUIStatic*					m_icon = nullptr;
	CUIStatic*					m_header = nullptr;
	CUIStatic*					m_text = nullptr;
public:
								CUIPdaChatItem() = default;
	virtual						~CUIPdaChatItem() = default;
};
