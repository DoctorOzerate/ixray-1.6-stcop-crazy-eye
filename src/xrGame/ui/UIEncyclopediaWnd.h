#pragma once

#include "../../xrUI/Widgets/UIWindow.h"
#include <string>

class CUIPdaWnd;
class CUIGamepadLegend;
class CUIListBox;
class CUIScrollView;
class CUIStatic;
class CUIStatic;
class CUIEditBox;
class CUI3tButton;
class CUICheckButton;

// Native (engine-side) PDA encyclopedia tab.
// Lua is only used as an optional data source for new categories/articles
// (gamedata\scripts\koster_encyclopedia_data.script).
class CUIEncyclopediaWnd : public CUIWindow
{
	typedef CUIWindow inherited;

public:
	CUIGamepadLegend* m_gamepad_legend = nullptr;
	CUIEncyclopediaWnd();
	virtual ~CUIEncyclopediaWnd();

	static bool IsEnabledInConfig();
	static bool IsTabVisibleNow();
	void Init(CUIPdaWnd* pda);
	void ReloadArticles() {}
	void ResetAll() {}

	virtual void Show(bool status);
	virtual void Update();
	void UpdateBackground();
	virtual void SendMessage(CUIWindow* pWnd, s16 msg, void* pData = nullptr);
	virtual bool OnKeyboardAction(int dik, EUIMessages keyboard_action);

private:
	void InitControls();
	void InitCallbacks();

	void RefreshAll(const std::string& wanted_category, const std::string& wanted_article);
	void SelectCategoryBySection(const std::string& section, const std::string& wanted_article);
	void SelectArticleBySection(const std::string& section);
	void OnCategoryClicked();
	void OnArticleClicked();

	void ShowArticle(const std::string& section);
	void ShowCodePrompt(const std::string& section);
	void HideCodeControls();
	void ShowCodeControls(const std::string& section);
	void TryCode();
	void OnImageToggle();

	bool ApplyTriggers();
	bool ApplyInitial();
	bool ApplyLevelTrigger();
	bool ApplyInfoTriggers();
	void FlushNotices();

	std::string SelectedCategorySection() const;
	std::string SelectedArticleSection() const;
	bool IsImageAboveText() const;
	void SyncImageCheckbox();

private:
	CUIPdaWnd* m_pda;
	CUIListBox* m_category_list;
	CUIListBox* m_article_list;
	CUIScrollView* m_scroll;
	CUIStatic* m_information;
	CUIStatic* m_information2;
	CUIStatic* m_image_container;
	CUIStatic* m_image;
	CUIStatic* m_code_label;
	CUIEditBox* m_code_edit;
	CUI3tButton* m_code_button;
	CUIStatic* m_code_error;
	CUICheckButton* m_image_checkbox;
	CUICheckButton* m_messages = nullptr;

	std::string m_selected_category;
	std::string m_selected_article;
	std::string m_locked_section;
	u32 m_last_trigger_check;
	bool m_controls_ready;
};
