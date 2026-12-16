#include "stdafx.h"
#include "UIPdaWnd.h"
#include "../PDA.h"

#include "../../xrUI/xrUIXmlParser.h"
#include "../../xrUI/UIXmlInit.h"
#include "UIInventoryUtilities.h"

#include "../Level.h"
#include "UIGameCustom.h"

#include "../../xrUI/Widgets/UIStatic.h"
#include "../../xrUI/Widgets/UIFrameWindow.h"
#include "../../xrUI/Widgets/UITabControl.h"
#include "UIMapWnd.h"
#include "../../xrUI/Widgets/UIFrameLineWnd.h"
#include "object_broker.h"
#include "UIMessagesWindow.h"
#include "UIMainIngameWnd.h"
#include "../../xrUI/Widgets/UITabButton.h"
#include "../../xrUI/Widgets/UIAnimatedStatic.h"

#include "../../xrUI/UIHelper.h"
#include "../../xrUI/Widgets/UIHint.h"
#include "../../xrUI/Widgets/UIBtnHint.h"
#include "UITaskWnd.h"
#include "UIRankingWnd.h"
#include "UILogsWnd.h"
#include "UIEncyclopediaWnd.h"
#include "UIFactionWarWnd.h"
#include "UIScriptWnd.h"
#include "UIPdaContactsWnd.h"

#define PDA_XML		"pda.xml"

u32 g_pda_info_state = 0;

void RearrangeTabButtons(CUITabControl* pTab);

CUIPdaWnd::CUIPdaWnd()
{
	LoadCallbackGlobals(m_isSetActiveSubdialog, m_onSetActiveSubdialog, "OnSetActiveSubdialog");

	pUITaskWnd       = nullptr;
	pUIFactionWarWnd = nullptr;
	pUIRankingWnd    = nullptr;
	pUILogsWnd       = nullptr;
	pUIEncyclopediaWnd = nullptr;
	UIPdaContactsWnd = nullptr;
	m_hint_wnd       = nullptr;
	m_tab_layout_left = 0.0f;
	m_tab_layout_right = 0.0f;

	LoadCallbackGlobals(m_isSetActiveSubdialog, m_onSetActiveSubdialog, "OnSetActiveSubdialog");
	Init();
}

CUIPdaWnd::~CUIPdaWnd()
{
	delete_data( pUITaskWnd );
	delete_data( pUIFactionWarWnd );
	delete_data( UIPdaContactsWnd );
	delete_data( pUIRankingWnd );
	delete_data( pUILogsWnd );
	delete_data( pUIEncyclopediaWnd );
	delete_data( m_hint_wnd );
	delete_data( UINoice );
}

void CUIPdaWnd::Init()
{
	CUIXml					uiXml;
	uiXml.Load				(CONFIG_PATH, UI_PATH, PDA_XML);

	m_pActiveDialog			= nullptr;
	m_sActiveSection		= "";

	CUIXmlInit::InitWindow	(uiXml, "main", 0, this);

	UIMainPdaFrame			= UIHelper::CreateStatic	( uiXml, "background_static", this );
	m_caption				= UIHelper::CreateStatic	( uiXml, "caption_static", this );
	m_caption_const			= ( m_caption->TextItemControl()->GetText() );
	if (uiXml.NavigateToNode("clock_wnd"))
	m_clock					= UIHelper::CreateTextWnd	( uiXml, "clock_wnd", this );

	if (uiXml.NavigateToNode("anim_static"))
	{
		m_anim_static = new CUIAnimatedStatic();
		AttachChild(m_anim_static);
		m_anim_static->SetAutoDelete(true);
		CUIXmlInit::InitAnimatedStatic(uiXml, "anim_static", 0, m_anim_static);
	}
	m_btn_close				= UIHelper::Create3tButton( uiXml, "close_button", this );
	m_hint_wnd				= UIHelper::CreateHint( uiXml, "hint_wnd" );

	UITabControl					= new CUITabControl();
	UITabControl->SetAutoDelete		(true);
	AttachChild						(UITabControl);
	CUIXmlInit::InitTabControl		(uiXml, "tab", 0, UITabControl);
	UITabControl->SetMessageTarget	(this);
	InitTabLayoutMetrics			();

	pUITaskWnd					= new CUITaskWnd();
	pUITaskWnd->hint_wnd		= m_hint_wnd;
	pUITaskWnd->Init			();

	if (UITabControl->GetButtonById("eptFractionWar"))
	{
		pUIFactionWarWnd = new CUIFactionWarWnd();
		pUIFactionWarWnd->hint_wnd = m_hint_wnd;
		pUIFactionWarWnd->Init();
	}

	if (UITabControl->GetButtonById("eptContacts"))
	{
		UIPdaContactsWnd = new CUIPdaContactsWnd();
		UIPdaContactsWnd->Init();
	}
	pUIRankingWnd					= new CUIRankingWnd();
	pUIRankingWnd->Init				();

	pUILogsWnd						= new CUILogsWnd();
	pUILogsWnd->Init				();

	if (CUIEncyclopediaWnd::IsEnabledInConfig())
	{
		pUIEncyclopediaWnd = new CUIEncyclopediaWnd();
		pUIEncyclopediaWnd->Init(this);
	}
	UpdateEncyclopediaTabVisibility();


	UINoice					= new CUIStatic();
	UINoice->SetAutoDelete	( true );
	CUIXmlInit::InitStatic	( uiXml, "noice_static", 0, UINoice );

	const static bool rearrangeButtons = EngineExternal()[EEngineExternalUI::PdaRearrangeTabButtons];
	if (rearrangeButtons)
		RearrangeTabButtons		(UITabControl);
	RearrangeVisibleTabs		();
}

void CUIPdaWnd::SendMessage(CUIWindow* pWnd, s16 msg, void* pData)
{
	switch ( msg )
	{
	case TAB_CHANGED:
		{
			if ( pWnd == UITabControl )
			{
				SetActiveSubdialog			(UITabControl->GetActiveId());
			}
			break;
		}
	case BUTTON_CLICKED:
		{
			if ( pWnd == m_btn_close )
			{
				HideDialog();
			}
			break;
		}
	default:
		{
		if (m_pActiveDialog)
			m_pActiveDialog->SendMessage	(pWnd, msg, pData);
		}
	};
}

void CUIPdaWnd::Show(bool status)
{
	inherited::Show						(status);
	if(status)
	{
		InventoryUtilities::SendInfoToActor	("ui_pda");
		UpdateEncyclopediaTabVisibility		();
		
		if (m_sActiveSection == nullptr || strcmp(m_sActiveSection.c_str(), "") == 0)
		{
			SetActiveSubdialog				("eptTasks");
			UITabControl->SetActiveTab		("eptTasks");
		}
		else
			SetActiveSubdialog(m_sActiveSection);
	}else
	{
		InventoryUtilities::SendInfoToActor	("ui_pda_hide");
		CurrentGameUI()->UIMainIngameWnd->SetFlashIconState_(CUIMainIngameWnd::efiPdaTask, false);
		if (m_pActiveDialog)
		{
			m_pActiveDialog->Show				(false);
			m_pActiveDialog = pUITaskWnd; //hack for script window
		}
		g_btnHint->Discard					();
		g_statHint->Discard					();
	}
}

void CUIPdaWnd::Update()
{
	UpdateEncyclopediaTabVisibility();
	inherited::Update();
	if (m_pActiveDialog)
		m_pActiveDialog->Update();
	if (m_clock)
		m_clock->TextItemControl().SetText(InventoryUtilities::GetGameTimeAsString(InventoryUtilities::etpTimeToMinutes).c_str());

	Device.seqParallel.push_back(xr_make_delegate(pUILogsWnd, &CUILogsWnd::PerformWork));
}

void CUIPdaWnd::SetActiveSubdialog(const shared_str& section)
{
	if ( m_pActiveDialog )
	{
		if (UIMainPdaFrame->IsChild(m_pActiveDialog))
			UIMainPdaFrame->DetachChild( m_pActiveDialog );
		m_pActiveDialog->Show( false );
	}

	if ( section == "eptTasks" )
	{
		m_pActiveDialog = pUITaskWnd;
	}
	else if ( section == "eptFractionWar" )
	{
		m_pActiveDialog = pUIFactionWarWnd;
	}
	else if (section == "eptContacts")
	{
		m_pActiveDialog = UIPdaContactsWnd;
	}
	else if (section == "eptRanking")
	{
		if (IsGameTypeSingle()) {
			m_pActiveDialog = pUIRankingWnd;
		}
	}
	else if ( section == "eptLogs" )
	{
		m_pActiveDialog = pUILogsWnd;
	}
	else if ( section == "eptEncyclopedia" )
	{
		if ( pUIEncyclopediaWnd )
			m_pActiveDialog = pUIEncyclopediaWnd;
		else
			m_pActiveDialog = pUITaskWnd;
	}
	if (m_isSetActiveSubdialog)
	{
		luabind::functor<CUIDialogWndEx*> funct;
		R_ASSERT2(ai().script_engine().functor(m_onSetActiveSubdialog, funct), "failed to get OnSetActiveSubdialog functor");

		CUIDialogWndEx* ret = funct((LPCSTR)section.c_str());
		CUIWindow* pScriptWnd = ret ? smart_cast<CUIWindow*>(ret) : (0);
		if (pScriptWnd)
			m_pActiveDialog = pScriptWnd;
		
			if (m_pActiveDialog)
			{
				if (!UIMainPdaFrame->IsChild(m_pActiveDialog))
					UIMainPdaFrame->AttachChild(m_pActiveDialog);
				m_pActiveDialog->Show(true);
				m_sActiveSection = section;
				SetActiveCaption();
			}
			else {
				m_sActiveSection = "";
			}
	}
	else
	{
		if (!UIMainPdaFrame->IsChild(m_pActiveDialog))
			UIMainPdaFrame->AttachChild(m_pActiveDialog);
		m_pActiveDialog->Show(true);

		if (UITabControl->GetActiveId() != section)
		{
			UITabControl->SetActiveTab(section);
		}
		m_sActiveSection = section;
		SetActiveCaption();
	}
}

void CUIPdaWnd::SetActiveCaption()
{
	TABS_VECTOR*	btn_vec		= UITabControl->GetButtonsVector();
	TABS_VECTOR::iterator it_b	= btn_vec->begin();
	TABS_VECTOR::iterator it_e	= btn_vec->end();
	for ( ; it_b != it_e; ++it_b )
	{
		if ( (*it_b)->m_btn_id == m_sActiveSection )
		{
			LPCSTR cur = (*it_b)->TextItemControl()->GetText();
			string256 buf;
			xr_strconcat(buf, m_caption_const.c_str(), cur );
			SetCaption( buf );
			return;
		}
	}
}

void CUIPdaWnd::UpdateEncyclopediaTabVisibility()
{
	if (!UITabControl) return;
	CUITabButton* enc_btn = UITabControl->GetButtonById("eptEncyclopedia");
	if (!enc_btn) return;

	bool should_show = (pUIEncyclopediaWnd != nullptr) && CUIEncyclopediaWnd::IsTabVisibleNow();
	bool is_shown = enc_btn->IsShown();
	if (should_show == is_shown)
	{
		if (should_show && !enc_btn->IsEnabled()) enc_btn->Enable(true);
		return;
	}

	if (should_show)
	{
		enc_btn->Show(true);
		enc_btn->Enable(true);
		Msg("[ENCYCLOPEDIA] tab revealed (appear_by_info)");
	}
	else
	{
		enc_btn->Enable(false);
		enc_btn->Show(false);
	}
	RearrangeVisibleTabs();
}

void CUIPdaWnd::InitTabLayoutMetrics()
{
	m_tab_layout_left = 0.0f;
	m_tab_layout_right = 0.0f;
	if (!UITabControl) return;
	TABS_VECTOR* vec = UITabControl->GetButtonsVector();
	if (!vec || vec->empty()) return;
	bool first = true;
	for (CUITabButton* b : *vec)
	{
		if (!b) continue;
		Fvector2 p = b->GetWndPos();
		Fvector2 s = b->GetWndSize();
		if (first)
		{
			m_tab_layout_left = p.x;
			m_tab_layout_right = p.x + s.x;
			first = false;
		}
		else
		{
			if (p.x < m_tab_layout_left) m_tab_layout_left = p.x;
			if (p.x + s.x > m_tab_layout_right) m_tab_layout_right = p.x + s.x;
		}
	}
}

void CUIPdaWnd::RearrangeVisibleTabs()
{
	if (!UITabControl) return;
	TABS_VECTOR* vec = UITabControl->GetButtonsVector();
	if (!vec || vec->empty()) return;
	if (m_tab_layout_right <= m_tab_layout_left) InitTabLayoutMetrics();
	float span = m_tab_layout_right - m_tab_layout_left;
	if (span <= 0.0f) return;

	std::vector<CUITabButton*> visible;
	for (CUITabButton* b : *vec)
		if (b && b->IsShown()) visible.push_back(b);
	if (visible.empty()) return;

	// Original buttons overlap by ~14% of width (angled button texture).
	// Stretch the visible buttons over the whole tab area.
	const float overlap_ratio = 0.141f;
	const int count = (int)visible.size();
	float width = span / ((float)count - overlap_ratio * (float)(count - 1));
	float step = width * (1.0f - overlap_ratio);
	for (int i = 0; i < count; ++i)
	{
		CUITabButton* b = visible[i];
		b->SetWndPos(Fvector2().set(m_tab_layout_left + step * (float)i, b->GetWndPos().y));
		b->SetWidth(width);
	}
}

void CUIPdaWnd::UpdateEncyclopediaBackground()
{
	if (pUIEncyclopediaWnd)
	{
		pUIEncyclopediaWnd->UpdateBackground();
		UpdateEncyclopediaTabVisibility();
	}
}

void CUIPdaWnd::Show_SecondTaskWnd( bool status )
{
	if ( status )
	{
		SetActiveSubdialog( "eptTasks" );
	}
	pUITaskWnd->Show_TaskListWnd( status );
}

void CUIPdaWnd::Show_MapLegendWnd( bool status )
{
	if ( status )
	{
		SetActiveSubdialog( "eptTasks" );
	}
	pUITaskWnd->ShowMapLegend( status );
}

void CUIPdaWnd::Draw()
{
	inherited::Draw();
//.	DrawUpdatedSections();
	DrawHint();
	UINoice->Draw(); // over all
}

void CUIPdaWnd::DrawHint()
{
	if (m_sActiveSection == "eptTasks")
	{
		pUITaskWnd->DrawHint();
	}
	else if (m_sActiveSection == "eptFractionWar")
	{
		//m_hint_wnd->Draw();
	}
	else if (m_sActiveSection == "eptRanking")
	{
		pUIRankingWnd->DrawHint();
	}
	else if (m_sActiveSection == "eptLogs")
	{

	}
	else if (m_sActiveSection == "eptContacts")
	{

	}
	m_hint_wnd->Draw();
}

void CUIPdaWnd::UpdatePda()
{
	pUILogsWnd->UpdateNews();

	if (m_sActiveSection == "eptTasks")
	{
		pUITaskWnd->ReloadTaskInfo();
	}
}

void CUIPdaWnd::UpdateRankingWnd()
{
	pUIRankingWnd->Update();
}

void CUIPdaWnd::Reset()
{
	inherited::ResetAll		();

	if ( pUITaskWnd )		pUITaskWnd->ResetAll();
	if ( pUIFactionWarWnd )	pUIFactionWarWnd->ResetAll();
	if ( UIPdaContactsWnd )	UIPdaContactsWnd->ResetAll();
	if ( pUIRankingWnd )	pUIRankingWnd->ResetAll();
	if ( pUILogsWnd )		pUILogsWnd->ResetAll();
}

void CUIPdaWnd::SetCaption( LPCSTR text )
{
	m_caption->TextItemControl()->SetText( text );
}

void RearrangeTabButtons(CUITabControl* pTab)
{
	TABS_VECTOR *	btn_vec		= pTab->GetButtonsVector();
	TABS_VECTOR::iterator it	= btn_vec->begin();
	TABS_VECTOR::iterator it_e	= btn_vec->end();

	Fvector2					pos;
	pos.set						((*it)->GetWndPos());
	float						size_x;

	for ( ; it != it_e; ++it )
	{
		(*it)->SetWndPos		(pos);
		(*it)->AdjustWidthToText();
		size_x					= (*it)->GetWndSize().x + 30.0f;
		(*it)->SetWidth			(size_x);
		pos.x					+= size_x - 6.0f;
	}
	
	pTab->SetWidth( pos.x + 5.0f );
	pos.x = pTab->GetWndPos().x - pos.x;
	pos.y = pTab->GetWndPos().y;
	pTab->SetWndPos( pos );
}

bool CUIPdaWnd::OnKeyboardAction(int dik, EUIMessages keyboard_action)
{
	if ( is_binded(kACTIVE_JOBS, dik) )
	{
		if ( WINDOW_KEY_PRESSED == keyboard_action )
			HideDialog();

		return true;
	}	

	return inherited::OnKeyboardAction(dik,keyboard_action);
}
