#include "stdafx.h"
#include "pch_script.h"
#include "UIEncyclopediaWnd.h"

#include <map>
#include <set>
#include <vector>

#include "../../xrUI/xrUIXmlParser.h"
#include "../../xrUI/UIXmlInit.h"
#include "../../xrUI/Widgets/UIStatic.h"
#include "../../xrUI/Widgets/UIFrameWindow.h"
#include "../../xrUI/Widgets/UIListBox.h"
#include "../../xrUI/Widgets/UIListBoxItem.h"
#include "../../xrUI/Widgets/UIScrollView.h"
#include "../../xrUI/Widgets/UIEditBox.h"
#include "../../xrUI/Widgets/UI3tButton.h"
#include "../../xrUI/Widgets/UICheckButton.h"
#include "../../xrCore/xr_ini.h"
#include "../../xrEngine/string_table.h"
#include "../../xrEngine/xr_input.h"
#include "../Actor.h"
#include "../ai_space.h"
#include "../../xrScripts/script_engine.h"
#include "../Level.h"
#include "UIPdaWnd.h"

// Lua is used ONLY as an optional source of extra categories/articles:
//   gamedata\scripts\koster_encyclopedia_data.script
// Everything else (UI, input, state, unlocking, code-locks) is native C++.

namespace
{
	struct SEncyclopediaCategory
	{
		std::string section;
		std::vector<std::string> articles;
	};

	struct SInfoTrigger
	{
		std::string info;
		std::vector<std::string> articles;
	};

	struct SEncyclopediaConfig
	{
		bool loaded;
		bool enabled;
		std::vector<std::string> initial;
		std::vector<SInfoTrigger> unlock_by_info;
		std::map<std::string, std::vector<std::string>> unlock_by_level;
		std::map<std::string, std::string> code_locks;
		std::map<std::string, std::string> code_unlock_info;
		std::set<std::string> disabled_categories;
		std::vector<std::string> appear_by_info;

		SEncyclopediaConfig() : loaded(false), enabled(true) {}
	};

	SEncyclopediaConfig g_cfg;
	std::vector<SEncyclopediaCategory> g_catalog;
	std::set<std::string> g_article_set;
	bool g_catalog_loaded = false;

	struct SEncyclopediaNotice
	{
		std::string section;
		std::string reason;
		std::string source;
		bool locked;
	};
	std::vector<SEncyclopediaNotice> g_pending_notices;

	const char* const kUnlockedPrefix = "koster_enc_u_";
	const char* const kDiscoveredPrefix = "koster_enc_d_";
	const char* const kMuteInfo = "koster_enc_mute_news";
	const char* const kImageBelowInfo = "koster_enc_img_below";

	std::string TrimCopy(const std::string& src)
	{
		size_t a = 0, b = src.size();
		while (a < b && (src[a] == ' ' || src[a] == '\t' || src[a] == '\r' || src[a] == '\n')) ++a;
		while (b > a && (src[b - 1] == ' ' || src[b - 1] == '\t' || src[b - 1] == '\r' || src[b - 1] == '\n')) --b;
		return src.substr(a, b - a);
	}

	std::vector<std::string> SplitList(LPCSTR value)
	{
		std::vector<std::string> result;
		if (!value) return result;
		std::string v(value);
		size_t from = 0;
		for (;;)
		{
			size_t pos = v.find(',', from);
			std::string item = TrimCopy(v.substr(from, pos == std::string::npos ? std::string::npos : pos - from));
			if (!item.empty()) result.push_back(item);
			if (pos == std::string::npos) break;
			from = pos + 1;
		}
		return result;
	}

	bool OpenGameConfigIni(LPCSTR relative, string_path& fname, CInifile*& out)
	{
		FS.update_path(fname, "$game_config$", relative);
		if (!FS.exist(fname)) return false;
		out = new CInifile(fname, TRUE, TRUE, FALSE);
		return true;
	}

	std::string TranslateText(const std::string& id)
	{
		if (!g_pStringTable) return id;
		shared_str tr = g_pStringTable->translate(id.c_str());
		return tr.c_str();
	}

	// Anomaly has a historical typo: article sections use "artefacts",
	// text ids use "artifacts" and drop the "af_" prefix.
	std::string ArtAliasBase(const std::string& section)
	{
		const std::string prefix = "encyclopedia_artefacts_";
		if (section.compare(0, prefix.size(), prefix) != 0) return section;
		std::string rest = section.substr(prefix.size());
		if (rest.compare(0, 3, "af_") == 0) rest = rest.substr(3);
		return "encyclopedia_artifacts_" + rest;
	}

	std::string GetArticleTitle(const std::string& section)
	{
		std::string t = TranslateText(section);
		if (t != section) return t;
		std::string alias = ArtAliasBase(section);
		if (alias != section)
		{
			t = TranslateText(alias);
			if (t != alias) return t;
		}
		return section;
	}

	std::string GetArticleText(const std::string& section, bool second)
	{
		const std::string suffix = second ? "_text2" : "_text";
		std::string id = section + suffix;
		std::string t = TranslateText(id);
		if (t != id) return t;
		std::string alias = ArtAliasBase(section);
		if (alias != section)
		{
			id = alias + suffix;
			t = TranslateText(id);
			if (t != id) return t;
		}
		return "";
	}

	bool HasKnownInfo(const std::string& id)
	{
		if (!g_actor) return false;
		return Actor()->HasInfo(shared_str(id.c_str()));
	}

	bool AddKnownInfo(const std::string& id)
	{
		if (!g_actor) return false;
		return Actor()->OnReceiveInfo(shared_str(id.c_str()));
	}

	void RemoveKnownInfo(const std::string& id)
	{
		if (g_actor) Actor()->OnDisableInfo(shared_str(id.c_str()));
	}

	std::string UnlockedInfo(const std::string& section) { return std::string(kUnlockedPrefix) + section; }
	std::string DiscoveredInfo(const std::string& section) { return std::string(kDiscoveredPrefix) + section; }

	bool IsUnlocked(const std::string& section) { return HasKnownInfo(UnlockedInfo(section)); }
	bool IsDiscovered(const std::string& section) { return HasKnownInfo(DiscoveredInfo(section)); }
	bool IsVisibleArticle(const std::string& section) { return IsUnlocked(section) || IsDiscovered(section); }

	bool ArticleExists(const std::string& section) { return g_article_set.find(section) != g_article_set.end(); }

	int FindCategoryIndex(const std::string& section)
	{
		for (int i = 0; i < (int)g_catalog.size(); ++i)
			if (g_catalog[i].section == section) return i;
		return -1;
	}

	void AddCatalogArticle(const std::string& cat_section, const std::string& article)
	{
		if (article.empty()) return;
		if (g_cfg.disabled_categories.find(cat_section) != g_cfg.disabled_categories.end()) return;
		int ci = FindCategoryIndex(cat_section);
		if (ci < 0)
		{
			SEncyclopediaCategory c;
			c.section = cat_section;
			g_catalog.push_back(c);
			ci = (int)g_catalog.size() - 1;
		}
		for (const std::string& a : g_catalog[ci].articles)
			if (a == article) return;
		g_catalog[ci].articles.push_back(article);
		g_article_set.insert(article);
	}

	void LoadConfigIfNeeded()
	{
		if (g_cfg.loaded) return;
		g_cfg.loaded = true;

		string_path fname;
		CInifile* ini = nullptr;
		if (!OpenGameConfigIni("plugins\\koster_encyclopedia.ltx", fname, ini)) return;

		if (ini->section_exist("koster_encyclopedia") && ini->line_exist("koster_encyclopedia", "enabled"))
			g_cfg.enabled = !!ini->r_bool("koster_encyclopedia", "enabled");

		if (ini->section_exist("initial"))
		{
			for (u32 i = 0;; ++i)
			{
				LPCSTR k = nullptr, v = nullptr;
				if (!ini->r_line("initial", i, &k, &v)) break;
				std::string name = TrimCopy(k ? k : "");
				if (!name.empty()) g_cfg.initial.push_back(name);
			}
		}

		if (ini->section_exist("unlock_by_info"))
		{
			for (u32 i = 0;; ++i)
			{
				LPCSTR k = nullptr, v = nullptr;
				if (!ini->r_line("unlock_by_info", i, &k, &v)) break;
				std::string info = TrimCopy(k ? k : "");
				std::vector<std::string> list = SplitList(v);
				if (!info.empty() && !list.empty())
				{
					SInfoTrigger tr;
					tr.info = info;
					tr.articles = list;
					g_cfg.unlock_by_info.push_back(tr);
				}
			}
		}

		if (ini->section_exist("unlock_by_level"))
		{
			for (u32 i = 0;; ++i)
			{
				LPCSTR k = nullptr, v = nullptr;
				if (!ini->r_line("unlock_by_level", i, &k, &v)) break;
				std::string lvl = TrimCopy(k ? k : "");
				std::vector<std::string> list = SplitList(v);
				if (!lvl.empty() && !list.empty()) g_cfg.unlock_by_level[lvl] = list;
			}
		}

		if (ini->section_exist("code_locks"))
		{
			for (u32 i = 0;; ++i)
			{
				LPCSTR k = nullptr, v = nullptr;
				if (!ini->r_line("code_locks", i, &k, &v)) break;
				std::string sec = TrimCopy(k ? k : "");
				std::string code = TrimCopy(v ? v : "");
				if (!sec.empty() && !code.empty()) g_cfg.code_locks[sec] = code;
			}
		}

		if (ini->section_exist("code_unlock_info"))
		{
			for (u32 i = 0;; ++i)
			{
				LPCSTR k = nullptr, v = nullptr;
				if (!ini->r_line("code_unlock_info", i, &k, &v)) break;
				std::string sec = TrimCopy(k ? k : "");
				std::string info = TrimCopy(v ? v : "");
				if (!sec.empty() && !info.empty()) g_cfg.code_unlock_info[sec] = info;
			}
		}

		if (ini->section_exist("disabled_categories"))
		{
			for (u32 i = 0;; ++i)
			{
				LPCSTR k = nullptr, v = nullptr;
				if (!ini->r_line("disabled_categories", i, &k, &v)) break;
				std::string cat = TrimCopy(k ? k : "");
				if (!cat.empty()) g_cfg.disabled_categories.insert(cat);
			}
		}

		if (ini->section_exist("appear_by_info"))
		{
			for (u32 i = 0;; ++i)
			{
				LPCSTR k = nullptr, v = nullptr;
				if (!ini->r_line("appear_by_info", i, &k, &v)) break;
				std::string info = TrimCopy(k ? k : "");
				if (!info.empty()) g_cfg.appear_by_info.push_back(info);
			}
		}

		xr_delete(ini);
	}

	void LoadScriptAdditions()
	{
		CScriptEngine& se = ai().script_engine();
		if (!se.namespace_loaded("koster_encyclopedia_data", true))
			se.process_file("koster_encyclopedia_data");
		if (!se.namespace_loaded("koster_encyclopedia_messages", true))
			se.process_file("koster_encyclopedia_messages");

		luabind::object ns = se.name_space("koster_encyclopedia_data");
		if (ns.type() != LUA_TTABLE) return;
		luabind::object cats = ns["categories"];
		if (cats.type() != LUA_TTABLE) return;

		for (luabind::object::iterator i = cats.begin(); i != cats.end(); ++i)
		{
			luabind::object c = *i;
			if (c.type() != LUA_TTABLE) continue;
			luabind::object osec = c["section"];
			if (osec.type() != LUA_TSTRING) continue;
			const char* psec = luabind::object_cast<const char*>(osec);
			if (!psec || !*psec) continue;
			std::string sec = psec;
			if (g_cfg.disabled_categories.find(sec) != g_cfg.disabled_categories.end()) continue;

			luabind::object oarts = c["articles"];
			if (oarts.type() != LUA_TTABLE) continue;
			for (luabind::object::iterator j = oarts.begin(); j != oarts.end(); ++j)
			{
				luabind::object a = *j;
				if (a.type() != LUA_TSTRING) continue;
				const char* part = luabind::object_cast<const char*>(a);
				if (part && *part) AddCatalogArticle(sec, part);
			}
		}
	}

	void LoadCatalogIfNeeded()
	{
		if (g_catalog_loaded) return;
		g_catalog_loaded = true;
		LoadConfigIfNeeded();

		string_path fname;
		CInifile* ini = nullptr;
		if (OpenGameConfigIni("plugins\\encyclopedia.ltx", fname, ini))
		{
			std::vector<std::string> cat_names;
			if (ini->section_exist("encyclopedia"))
			{
				for (u32 i = 0;; ++i)
				{
					LPCSTR k = nullptr, v = nullptr;
					if (!ini->r_line("encyclopedia", i, &k, &v)) break;
					std::string cat = TrimCopy(k ? k : "");
					if (!cat.empty()) cat_names.push_back(cat);
				}
			}
			for (const std::string& cat : cat_names)
			{
				if (g_cfg.disabled_categories.find(cat) != g_cfg.disabled_categories.end()) continue;
				if (!ini->section_exist(cat.c_str())) continue;
				for (u32 i = 0;; ++i)
				{
					LPCSTR k = nullptr, v = nullptr;
					if (!ini->r_line(cat.c_str(), i, &k, &v)) break;
					std::string art = TrimCopy(k ? k : "");
					if (!art.empty()) AddCatalogArticle(cat, art);
				}
			}
			xr_delete(ini);
		}

		LoadScriptAdditions();

		u32 articles = 0;
		for (const SEncyclopediaCategory& c : g_catalog) articles += (u32)c.articles.size();
		Msg("[ENCYCLOPEDIA] catalog loaded: %u categories, %u articles (enabled=%d)", (u32)g_catalog.size(), articles, g_cfg.enabled ? 1 : 0);
	}

	void QueueNotice(const std::string& section, const char* reason, const std::string& source, bool locked)
	{
		if (!reason || strcmp(reason, "initial") == 0) return; // initial set is applied silently
		SEncyclopediaNotice n;
		n.section = section;
		n.reason = reason;
		n.source = source;
		n.locked = locked;
		g_pending_notices.push_back(n);
	}

	bool UnlockArticleFromTrigger(const std::string& section, const char* reason, const std::string& source)
	{
		if (!ArticleExists(section)) return false;
		if (IsUnlocked(section)) return false;
		if (g_cfg.code_locks.find(section) != g_cfg.code_locks.end())
		{
			if (IsDiscovered(section)) return false;
			bool added = AddKnownInfo(DiscoveredInfo(section));
			if (added) QueueNotice(section, reason, source, true);
			return added;
		}
		if (IsDiscovered(section)) RemoveKnownInfo(DiscoveredInfo(section));
		bool added = AddKnownInfo(UnlockedInfo(section));
		if (added) QueueNotice(section, reason, source, false);
		return added;
	}

	int ScancodeToDigit(int dik)
	{
		// SDL_SCANCODE_1..SDL_SCANCODE_9, SDL_SCANCODE_0
		if (dik >= 30 && dik <= 38) return dik - 29;
		if (dik == 39) return 0;
		return -1;
	}
}

CUIEncyclopediaWnd::CUIEncyclopediaWnd()
	: m_pda(nullptr),
	  m_category_list(nullptr),
	  m_article_list(nullptr),
	  m_scroll(nullptr),
	  m_information(nullptr),
	  m_information2(nullptr),
	  m_image_container(nullptr),
	  m_image(nullptr),
	  m_code_label(nullptr),
	  m_code_edit(nullptr),
	  m_code_button(nullptr),
	  m_code_error(nullptr),
	  m_image_checkbox(nullptr),
	  m_last_trigger_check(0),
	  m_controls_ready(false)
{
}

CUIEncyclopediaWnd::~CUIEncyclopediaWnd()
{
	if (m_scroll) m_scroll->Clear();
	xr_delete(m_information);
	xr_delete(m_information2);
	xr_delete(m_image_container);
	m_information = nullptr;
	m_information2 = nullptr;
	m_image_container = nullptr;
	m_image = nullptr;
}

bool CUIEncyclopediaWnd::IsEnabledInConfig()
{
	LoadConfigIfNeeded();
	return g_cfg.enabled;
}

// Tab visibility: globally enabled AND (no appear_by_info list OR actor has any listed info).
// Evaluated at CUIPdaWnd::Init/Show/Update, so after a dialogue gives the info the tab
// appears on the next (or current) PDA open without restarting the game.
bool CUIEncyclopediaWnd::IsTabVisibleNow()
{
	LoadConfigIfNeeded();
	if (!g_cfg.enabled) return false;
	if (g_cfg.appear_by_info.empty()) return true;
	if (!g_actor) return false;
	for (const std::string& info : g_cfg.appear_by_info)
		if (Actor()->HasInfo(shared_str(info.c_str()))) return true;
	return false;
}

void CUIEncyclopediaWnd::Init(CUIPdaWnd* pda)
{
	m_pda = pda;
	LoadConfigIfNeeded();
	LoadCatalogIfNeeded();
	InitControls();
	InitCallbacks();
	m_controls_ready = true;
}

static void FitEncyclopediaRow(CUIListBoxItem* item, CUIListBox* list)
{
	auto* label = item->GetTextItem();
	const float width = std::max(1.f, list->GetWidth() - 24.f);
	item->SetWidth(width);
	label->SetWidth(width);
	label->SetTextComplexMode(true);
	label->AdjustHeightToText();
	const float height = std::max(item->GetHeight(), label->GetHeight() + 6.f);
	label->SetHeight(height);
	item->SetHeight(height);
}

void CUIEncyclopediaWnd::InitControls()
{
	SetWndRect(Frect().set(0.0f, 0.0f, 1024.0f, 768.0f));

	CUIXml uiXml;
	uiXml.Load(CONFIG_PATH, UI_PATH, "pda_encyclopedia.xml");

	CUIFrameWindow* frame1 = new CUIFrameWindow();
	CUIXmlInit::InitFrameWindow(uiXml, "frame1", 0, frame1);
	frame1->SetAutoDelete(true);
	AttachChild(frame1);

	CUIFrameWindow* frame2 = new CUIFrameWindow();
	CUIXmlInit::InitFrameWindow(uiXml, "frame2", 0, frame2);
	frame2->SetAutoDelete(true);
	AttachChild(frame2);

	CUIFrameWindow* border = new CUIFrameWindow();
	CUIXmlInit::InitFrameWindow(uiXml, "border", 0, border);
	border->SetAutoDelete(true);
	AttachChild(border);

	// KOSTER: HD-HUD-оформление энциклопедии — опциональные статические элементы
	// decor1..decor8 из XML (шапки панелей, подписи разделов и т.п.).
	// Рисуются поверх рамок, но под списками/текстом.
	for (int i = 1; i <= 8; ++i)
	{
		string64 decor_path;
		xr_sprintf(decor_path, sizeof(decor_path), "decor%d", i);
		if (!uiXml.NavigateToNode(decor_path, 0))
			continue;
		CUIStatic* decor = new CUIStatic();
		CUIXmlInit::InitStatic(uiXml, decor_path, 0, decor);
		decor->SetAutoDelete(true);
		AttachChild(decor);
	}

	CUIStatic* caption = new CUIStatic();
	CUIXmlInit::InitStatic(uiXml, "frame1:caption", 0, caption);
	caption->SetAutoDelete(true);
	AttachChild(caption);

	m_image_checkbox = new CUICheckButton();
	CUIXmlInit::InitCheck(uiXml, "image_checkbox", 0, m_image_checkbox);
	m_image_checkbox->SetAutoDelete(true);
	AttachChild(m_image_checkbox);

	if (uiXml.NavigateToNode("messages_checkbox", 0))
	{
		m_messages = new CUICheckButton();
		CUIXmlInit::InitCheck(uiXml, "messages_checkbox", 0, m_messages);
		m_messages->SetAutoDelete(true);
		AttachChild(m_messages);
		m_messages->SetMessageTarget(this);
	}

	m_article_list = new CUIListBox();
	CUIXmlInit::InitListBox(uiXml, "article_list", 0, m_article_list);
	m_article_list->SetAutoDelete(true);
	AttachChild(m_article_list);

	m_category_list = new CUIListBox();
	CUIXmlInit::InitListBox(uiXml, "category_list", 0, m_category_list);
	m_category_list->SetAutoDelete(true);
	AttachChild(m_category_list);

	m_scroll = new CUIScrollView();
	CUIXmlInit::InitScrollView(uiXml, "description:scrollbar", 0, m_scroll);
	m_scroll->SetAutoDelete(true);
	AttachChild(m_scroll);

	m_information = new CUIStatic();
	CUIXmlInit::InitStatic(uiXml, "description:information", 0, m_information);
	m_information->SetAutoDelete(false);

	m_information2 = new CUIStatic();
	CUIXmlInit::InitStatic(uiXml, "description:information2", 0, m_information2);
	m_information2->SetAutoDelete(false);

	m_image_container = new CUIStatic();
	m_image_container->SetWndPos(Fvector2().set(0.0f, 0.0f));
	m_image_container->SetAutoDelete(false);

	m_image = new CUIStatic();
	CUIXmlInit::InitStatic(uiXml, "description:image_container:image", 0, m_image);
	m_image_container->AttachChild(m_image);
	m_image->SetAutoDelete(true);

	m_code_label = new CUIStatic();
	CUIXmlInit::InitStatic(uiXml, "code_label", 0, m_code_label);
	m_code_label->SetAutoDelete(true);
	AttachChild(m_code_label);

	m_code_edit = new CUIEditBox();
	CUIXmlInit::InitEditBox(uiXml, "code_edit", 0, m_code_edit);
	m_code_edit->SetAutoDelete(true);
	AttachChild(m_code_edit);

	m_code_button = new CUI3tButton();
	CUIXmlInit::Init3tButton(uiXml, "code_button", 0, m_code_button);
	m_code_button->SetAutoDelete(true);
	AttachChild(m_code_button);

	m_code_error = new CUIStatic();
	CUIXmlInit::InitStatic(uiXml, "code_error", 0, m_code_error);
	m_code_error->SetAutoDelete(true);
	AttachChild(m_code_error);

	HideCodeControls();
	SyncImageCheckbox();
}

void CUIEncyclopediaWnd::InitCallbacks()
{
	m_article_list->SetMessageTarget(this);
	m_category_list->SetMessageTarget(this);
	m_code_button->SetMessageTarget(this);
	m_code_edit->SetMessageTarget(this);
	m_image_checkbox->SetMessageTarget(this);
}

void CUIEncyclopediaWnd::SyncImageCheckbox()
{
	if (m_messages) m_messages->SetCheck(!HasKnownInfo(kMuteInfo));
	if (m_image_checkbox) m_image_checkbox->SetCheck(IsImageAboveText());
}

bool CUIEncyclopediaWnd::IsImageAboveText() const
{
	if (!g_actor) return true;
	return !Actor()->HasInfo(shared_str(kImageBelowInfo));
}

void CUIEncyclopediaWnd::Show(bool status)
{
	inherited::Show(status);
	if (status)
	{
		ApplyTriggers();
		RefreshAll(m_selected_category, m_selected_article);
		FlushNotices();
		m_last_trigger_check = Device.dwTimeGlobal;
	}
}

void CUIEncyclopediaWnd::Update()
{
	inherited::Update();
	if (!IsShown() || !g_actor) return;
	u32 now = Device.dwTimeGlobal;
	if (now - m_last_trigger_check < 500) return;
	m_last_trigger_check = now;
	if (ApplyTriggers())
	{
		RefreshAll(m_selected_category, m_selected_article);
		FlushNotices();
	}
}

// Runs even when the PDA is closed (CUIGameCustom::OnFrame -> CUIPdaWnd).
// Unlocks articles as soon as their info/level trigger becomes true and sends
// the scripted notifications right away.
void CUIEncyclopediaWnd::UpdateBackground()
{
	if (!g_actor) return;
	u32 now = Device.dwTimeGlobal;
	if (m_last_trigger_check != 0 && now - m_last_trigger_check < 500) return;
	m_last_trigger_check = now;
	if (ApplyTriggers())
	{
		if (IsShown()) RefreshAll(m_selected_category, m_selected_article);
		FlushNotices();
	}
}

void CUIEncyclopediaWnd::SendMessage(CUIWindow* pWnd, s16 msg, void* pData)
{
	if (msg == LIST_ITEM_CLICKED)
	{
		if (pWnd == m_category_list) { OnCategoryClicked(); return; }
		if (pWnd == m_article_list) { OnArticleClicked(); return; }
	}
	else if (msg == BUTTON_CLICKED)
	{
		if (pWnd == m_code_button)
		{
			TryCode();
			return;
		}
		if (m_messages && pWnd == m_messages)
		{
			if (m_messages->GetCheck()) RemoveKnownInfo(kMuteInfo);
			else AddKnownInfo(kMuteInfo);
			return;
		}
		if (pWnd == m_image_checkbox)
		{
			OnImageToggle();
			return;
		}
	}
	else if (msg == EDIT_TEXT_COMMIT)
	{
		if (pWnd == m_code_edit)
		{
			TryCode();
			return;
		}
	}
	inherited::SendMessage(pWnd, msg, pData);
}

bool CUIEncyclopediaWnd::OnKeyboardAction(int dik, EUIMessages keyboard_action)
{
	if (keyboard_action == WINDOW_KEY_PRESSED && !m_locked_section.empty() && m_code_error)
	{
		if (ScancodeToDigit(dik) >= 0 || dik == 42) m_code_error->SetText("");
	}
	if (inherited::OnKeyboardAction(dik, keyboard_action)) return true;

	if (keyboard_action == WINDOW_KEY_PRESSED)
	{
		if (is_binded(kQUIT, dik))
		{
			if (m_pda) m_pda->HideDialog();
			return true;
		}
		if (!m_locked_section.empty() && m_code_edit)
		{
			int digit = ScancodeToDigit(dik);
			if (digit >= 0)
			{
				std::string cur = m_code_edit->GetText() ? m_code_edit->GetText() : "";
				cur.push_back((char)('0' + digit));
				m_code_edit->SetText(cur.c_str());
				m_code_error->SetText("");
				return true;
			}
			if (dik == 42) // SDL_SCANCODE_BACKSPACE
			{
				std::string cur = m_code_edit->GetText() ? m_code_edit->GetText() : "";
				if (!cur.empty()) cur.pop_back();
				m_code_edit->SetText(cur.c_str());
				return true;
			}
			if (dik == 40 || dik == 88) // Return / KP_Enter
			{
				TryCode();
				return true;
			}
		}
	}
	// Modal tab: never let unhandled keys fall through to the actor (weapon switching etc.).
	return true;
}

bool CUIEncyclopediaWnd::ApplyInitial()
{
	bool changed = false;
	for (const std::string& sec : g_cfg.initial)
	{
		if (UnlockArticleFromTrigger(sec, "initial", "")) changed = true;
	}
	return changed;
}

bool CUIEncyclopediaWnd::ApplyLevelTrigger()
{
	if (!g_actor) return false;
	shared_str lvl = Level().name();
	auto it = g_cfg.unlock_by_level.find(std::string(lvl.c_str()));
	if (it == g_cfg.unlock_by_level.end()) return false;
	bool changed = false;
	std::string source = lvl.c_str();
	for (const std::string& sec : it->second)
		if (UnlockArticleFromTrigger(sec, "level", source)) changed = true;
	return changed;
}

bool CUIEncyclopediaWnd::ApplyInfoTriggers()
{
	if (!g_actor) return false;
	bool changed = false;
	for (const SInfoTrigger& tr : g_cfg.unlock_by_info)
	{
		if (!Actor()->HasInfo(shared_str(tr.info.c_str()))) continue;
		for (const std::string& sec : tr.articles)
			if (UnlockArticleFromTrigger(sec, "info", tr.info)) changed = true;
	}
	return changed;
}

void CUIEncyclopediaWnd::FlushNotices()
{
	if (g_pending_notices.empty()) return;
	std::vector<SEncyclopediaNotice> batch;
	batch.swap(g_pending_notices);
	if (HasKnownInfo(kMuteInfo)) return;

	CScriptEngine& se = ai().script_engine();
	luabind::functor<void> fn;
	if (!se.functor("koster_encyclopedia_messages.notify_unlocked", fn)) return;
	for (const SEncyclopediaNotice& n : batch)
		fn(n.section.c_str(), n.reason.c_str(), n.source.c_str(), n.locked);
}

bool CUIEncyclopediaWnd::ApplyTriggers()
{
	if (!g_actor) return false;
	bool changed = false;
	if (ApplyInitial()) changed = true;
	if (ApplyLevelTrigger()) changed = true;
	if (ApplyInfoTriggers()) changed = true;
	SyncImageCheckbox();
	return changed;
}

std::string CUIEncyclopediaWnd::SelectedCategorySection() const
{
	return m_selected_category;
}

std::string CUIEncyclopediaWnd::SelectedArticleSection() const
{
	return m_selected_article;
}

void CUIEncyclopediaWnd::SelectCategoryBySection(const std::string& section, const std::string& wanted_article)
{
	int ci = FindCategoryIndex(section);
	if (ci < 0) return;
	m_selected_category = section;
	HideCodeControls();
	m_article_list->Clear();

	std::vector<std::string> visible;
	const SEncyclopediaCategory& cat = g_catalog[ci];
	for (size_t i = 0; i < cat.articles.size(); ++i)
	{
		const std::string& sec = cat.articles[i];
		if (!IsVisibleArticle(sec)) continue;
		bool locked = (g_cfg.code_locks.find(sec) != g_cfg.code_locks.end()) && !IsUnlocked(sec);
		std::string title = GetArticleTitle(sec);
		if (locked)
		{
			title += " ";
			title += TranslateText("pda_encyclopedia_encrypted_mark");
		}
		CUIListBoxItem* item = m_article_list->AddTextItem(title.c_str());
		FitEncyclopediaRow(item, m_article_list);
		item->SetTAG((u32)i);
		if (locked) item->SetTextColor(color_rgba(165, 140, 105, 255));
		visible.push_back(sec);
	}

	for (u32 j = 0; j < m_category_list->GetSize(); ++j)
	{
		CUIListBoxItem* it = m_category_list->GetItemByIDX((int)j);
		if (it && it->GetTAG() == (u32)ci)
		{
			m_category_list->SetSelectedIDX(j);
			break;
		}
	}

	if (visible.empty())
	{
		m_selected_article.clear();
		m_scroll->Clear();
		m_information->SetText("");
		m_information2->SetText("");
		return;
	}

	u32 selected_idx = 0;
	if (!wanted_article.empty())
	{
		for (u32 j = 0; j < visible.size(); ++j)
		{
			if (visible[j] == wanted_article) { selected_idx = j; break; }
		}
	}
	m_article_list->SetSelectedIDX(selected_idx);
	m_selected_article = visible[selected_idx];

	if (g_cfg.code_locks.find(m_selected_article) != g_cfg.code_locks.end() && !IsUnlocked(m_selected_article))
		ShowCodePrompt(m_selected_article);
	else
		ShowArticle(m_selected_article);
}

void CUIEncyclopediaWnd::SelectArticleBySection(const std::string& section)
{
	int ci = FindCategoryIndex(m_selected_category);
	if (ci < 0) return;
	const SEncyclopediaCategory& cat = g_catalog[ci];
	for (u32 j = 0; j < m_article_list->GetSize(); ++j)
	{
		CUIListBoxItem* it = m_article_list->GetItemByIDX((int)j);
		if (!it) continue;
		u32 tag = it->GetTAG();
		if (tag < cat.articles.size() && cat.articles[tag] == section)
		{
			m_article_list->SetSelectedIDX(j);
			break;
		}
	}
	m_selected_article = section;
	if (g_cfg.code_locks.find(section) != g_cfg.code_locks.end() && !IsUnlocked(section))
		ShowCodePrompt(section);
	else
		ShowArticle(section);
}

void CUIEncyclopediaWnd::OnCategoryClicked()
{
	CUIListBoxItem* item = m_category_list->GetSelectedItem();
	if (!item) return;
	u32 ci = item->GetTAG();
	if (ci >= g_catalog.size()) return;
	SelectCategoryBySection(g_catalog[ci].section, "");
}

void CUIEncyclopediaWnd::OnArticleClicked()
{
	CUIListBoxItem* item = m_article_list->GetSelectedItem();
	if (!item) return;
	int ci = FindCategoryIndex(m_selected_category);
	if (ci < 0) return;
	u32 ai = item->GetTAG();
	if (ai >= g_catalog[ci].articles.size()) return;
	SelectArticleBySection(g_catalog[ci].articles[ai]);
}

void CUIEncyclopediaWnd::RefreshAll(const std::string& wanted_category, const std::string& wanted_article)
{
	if (!m_controls_ready) return;
	SyncImageCheckbox();
	m_category_list->Clear();
	m_article_list->Clear();

	int first_visible = -1;
	for (int i = 0; i < (int)g_catalog.size(); ++i)
	{
		int visible = 0;
		for (const std::string& sec : g_catalog[i].articles)
			if (IsVisibleArticle(sec)) ++visible;
		if (visible <= 0) continue;
		CUIListBoxItem* item = m_category_list->AddTextItem(TranslateText(g_catalog[i].section).c_str());
		FitEncyclopediaRow(item, m_category_list);
		item->SetTAG((u32)i);
		if (first_visible < 0) first_visible = i;
	}

	int selected = -1;
	if (!wanted_category.empty())
	{
		for (u32 j = 0; j < m_category_list->GetSize(); ++j)
		{
			CUIListBoxItem* it = m_category_list->GetItemByIDX((int)j);
			if (it && it->GetTAG() == (u32)FindCategoryIndex(wanted_category)) { selected = (int)it->GetTAG(); break; }
		}
	}
	if (selected < 0) selected = first_visible;

	if (selected < 0)
	{
		m_selected_category.clear();
		m_selected_article.clear();
		m_scroll->Clear();
		m_information->SetText("");
		m_information2->SetText("");
		return;
	}

	for (u32 j = 0; j < m_category_list->GetSize(); ++j)
	{
		CUIListBoxItem* it = m_category_list->GetItemByIDX((int)j);
		if (it && it->GetTAG() == (u32)selected) { m_category_list->SetSelectedIDX(j); break; }
	}
	SelectCategoryBySection(g_catalog[selected].section, wanted_article);
}

void CUIEncyclopediaWnd::HideCodeControls()
{
	if (m_code_label) m_code_label->Show(false);
	if (m_code_edit)
	{
		m_code_edit->Show(false);
		m_code_edit->CaptureFocus(false);
		SetKeyboardCapture(m_code_edit, false);
	}
	if (m_code_button) m_code_button->Show(false);
	if (m_code_error) m_code_error->Show(false);
	m_locked_section.clear();
}

void CUIEncyclopediaWnd::ShowCodeControls(const std::string& section)
{
	m_locked_section = section;
	m_code_label->Show(true);
	m_code_edit->Show(true);
	m_code_button->Show(true);
	m_code_error->Show(true);
	m_code_edit->SetText("");
	m_code_error->SetText("");
	m_code_edit->CaptureFocus(true);
}

void CUIEncyclopediaWnd::ShowCodePrompt(const std::string& section)
{
	ShowCodeControls(section);
	m_information->SetText(TranslateText("pda_encyclopedia_code_prompt").c_str());
	m_information2->SetText("");
	m_information->AdjustHeightToText();
	m_information->SetWndSize(Fvector2().set(m_information->GetWidth(), m_information->GetHeight() + 10.0f));
	m_scroll->Clear();
	m_scroll->AddWindow(m_information, false);
	m_scroll->SetScrollPos(0);
}

void CUIEncyclopediaWnd::ShowArticle(const std::string& section)
{
	HideCodeControls();

	std::string body = GetArticleText(section, false);
	std::string body2 = GetArticleText(section, true);
	m_information->SetText(body.c_str());
	m_information2->SetText(body2.c_str());

	bool above = IsImageAboveText();
	float image_width = 0.0f, image_height = 0.0f;
	m_image->InitTexture((section + "_image").c_str(), false);
	Frect r = m_image->GetTextureRect();
	image_width = r.x2 - r.x1;
	image_height = r.y2 - r.y1;
	if (image_width < 0.0f) image_width = 0.0f;
	if (image_height < 0.0f) image_height = 0.0f;

	float image_offset = (image_height > 0.0f) ? (above ? 7.0f : 15.0f) : 0.0f;
	float x_coefficient = 1.0f;
	if (Device.Width > 0)
		x_coefficient = ((float)Device.Height / (float)Device.Width) / (768.0f / 1024.0f);

	// KOSTER: картинка статьи по центру области скролла.
	// CUIScrollView::RecalcSize() ставит контейнеру x = m_rightIndent (0), поэтому центрируем
	// саму картинку внутри контейнера — её позицию scroll не пересчитывает.
	float image_display_width = image_width * x_coefficient;
	const float scroll_width = std::max(1.f, m_scroll->GetWidth() - 20.f);
	m_information->SetWidth(scroll_width);
	m_information2->SetWidth(scroll_width);
	if (image_display_width > 0.f && image_height > 0.f)
	{
		const float fit = std::min(1.f, std::min(scroll_width / image_display_width, m_scroll->GetHeight() * 0.55f / image_height));
		image_display_width *= fit;
		image_height *= fit;
	}
	float image_x = 0.0f;
	if (scroll_width > image_display_width)
		image_x = (scroll_width - image_display_width) * 0.5f;
	m_image->SetWndPos(Fvector2().set(image_x, m_image->GetWndPos().y));
	m_image_container->SetWndPos(Fvector2().set(0.0f, 0.0f));
	m_image_container->SetWndSize(Fvector2().set(scroll_width, image_height + image_offset));
	m_image->SetWndSize(Fvector2().set(image_display_width, image_height));
	m_image->SetStretchTexture(true);
	m_image->InitTexture((section + "_image").c_str(), false);

	float information_offset = above ? 10.0f : 3.0f;
	m_information->AdjustHeightToText();
	m_information->SetWndSize(Fvector2().set(m_information->GetWidth(), m_information->GetHeight() + information_offset));
	m_information2->AdjustHeightToText();
	m_information2->SetWndSize(Fvector2().set(m_information2->GetWidth(), m_information2->GetHeight() + information_offset));

	Fvector2 pos2 = m_information->GetWndPos();
	m_information2->SetWndPos(Fvector2().set(pos2.x, pos2.y + m_information->GetHeight() + information_offset + 10.0f));

	m_scroll->Clear();
	if (above && image_width > 0.0f) m_scroll->AddWindow(m_image_container, false);
	m_scroll->AddWindow(m_information, false);
	m_scroll->AddWindow(m_information2, false);
	if (!above && image_width > 0.0f) m_scroll->AddWindow(m_image_container, false);
	m_scroll->SetScrollPos(0);
}

void CUIEncyclopediaWnd::TryCode()
{
	if (m_locked_section.empty()) return;
	auto it = g_cfg.code_locks.find(m_locked_section);
	if (it == g_cfg.code_locks.end()) return;

	std::string entered = TrimCopy(m_code_edit->GetText() ? m_code_edit->GetText() : "");
	if (entered != it->second)
	{
		m_code_error->SetText(TranslateText("pda_encyclopedia_code_error").c_str());
		return;
	}

	std::string section = m_locked_section;
	AddKnownInfo(UnlockedInfo(section));
	RemoveKnownInfo(DiscoveredInfo(section));
	QueueNotice(section, "code", "", false);
	auto cu = g_cfg.code_unlock_info.find(section);
	if (cu != g_cfg.code_unlock_info.end() && !cu->second.empty() && g_actor)
		Actor()->TransferInfo(shared_str(cu->second.c_str()), true);

	m_locked_section.clear();
	HideCodeControls();
	ApplyTriggers();
	RefreshAll(m_selected_category, section);
	FlushNotices();
}

void CUIEncyclopediaWnd::OnImageToggle()
{
	if (!g_actor || !m_image_checkbox) return;
	if (m_image_checkbox->GetCheck())
	{
		if (HasKnownInfo(kImageBelowInfo)) RemoveKnownInfo(kImageBelowInfo);
	}
	else
	{
		AddKnownInfo(kImageBelowInfo);
	}
	if (m_locked_section.empty() && !m_selected_article.empty())
		ShowArticle(m_selected_article);
}
