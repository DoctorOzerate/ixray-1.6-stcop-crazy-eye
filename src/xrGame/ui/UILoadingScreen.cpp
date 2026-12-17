#include "StdAfx.h"
#include "UILoadingScreen.h"

#include "../../xrEngine/GameFont.h"
#include "../../xrEngine/string_table.h"
#include "../../xrUI/UIHelper.h"
#include "../../xrUI/UIXmlInit.h"
#include "../../xrUI/UICursor.h"
#include "../Level.h"

UILoadingScreen::UILoadingScreen()
    : loadingProgressBackground(nullptr), loadingProgressRadial(nullptr), loadingProgressPercent(nullptr),
      loadingLogo(nullptr), loadingStage(nullptr), loadingHeader(nullptr),
      loadingTipNumber(nullptr), loadingTip(nullptr), loadingTipPrev(nullptr), loadingTipNext(nullptr),
      progressUnderBackground(true), hasLastTick(false), cursorShown(false), tipHover(0),
      tipButtonColor(0xffffffff), tipButtonHoverColor(0xffffffff), tipIndex(0), tipCount(0),
      tipSingle(true), kosterBrand(nullptr), kosterBrandSub(nullptr), kosterZone(nullptr),
      kosterTitle(nullptr), kosterLocation(nullptr), kosterPercent(nullptr), kosterProgressBg(nullptr),
      kosterProgress(nullptr), kosterBarWidth(0.f)
{
    UILoadingScreen::Initialize();
}

UILoadingScreen::~UILoadingScreen()
{
    if (cursorShown)
    {
        if (GetUICursor().IsVisible())
            GetUICursor().Hide();
        cursorShown = false;
    }
}

void UILoadingScreen::Initialize() 
{
    CUIXml uiXml;
    uiXml.Load(CONFIG_PATH, UI_PATH, "ui_mm_loading_screen.xml");

    const auto loadProgressBar = [&]()
        {
            if (uiXml.NavigateToNode("loading_progress_background", 0))
                loadingProgressBackground = UIHelper::CreateStatic(uiXml, "loading_progress_background", this);

            loadingProgress = new CUILoadingScreenProgress();
            AttachChild(loadingProgress);
            loadingProgress->SetAutoDelete(true);
            CUIXmlInit::InitLoadscreenProgress(uiXml, "loading_progress", 0, loadingProgress);
        };

    const auto loadBackground = [&] { CUIXmlInit::InitWindow(uiXml, "background", 0, this); };

    progressUnderBackground = uiXml.ReadAttribInt("loading_progress", 0, "under_background", 1) ? true : false;
    if (progressUnderBackground)
    {
        loadProgressBar();
        loadBackground();
    }
    else
    {
        loadBackground();
        loadProgressBar();
    }

    loadingLogo = UIHelper::CreateStatic(uiXml, "loading_logo", this);

    if (uiXml.NavigateToNode("loading_progress_percent", 0))
        loadingProgressPercent = UIHelper::CreateStatic(uiXml, "loading_progress_percent", this);

    loadingStage = UIHelper::CreateStatic(uiXml, "loading_stage", this);

    if (uiXml.NavigateToNode("loading_header", 0))
        loadingHeader = UIHelper::CreateStatic(uiXml, "loading_header", this);

    if (uiXml.NavigateToNode("loading_tip_number", 0))
        loadingTipNumber = UIHelper::CreateStatic(uiXml, "loading_tip_number", this);

    if (uiXml.NavigateToNode("loading_tip", 0))
        loadingTip = UIHelper::CreateStatic(uiXml, "loading_tip", this);

    if (uiXml.NavigateToNode("loading_tip_prev", 0))
        loadingTipPrev = UIHelper::CreateStatic(uiXml, "loading_tip_prev", this);

    if (uiXml.NavigateToNode("loading_tip_next", 0))
        loadingTipNext = UIHelper::CreateStatic(uiXml, "loading_tip_next", this);

    tipButtonColor = color_rgba(205, 205, 205, 255);
    tipButtonHoverColor = color_rgba(255, 196, 96, 255);

    if (uiXml.NavigateToNode("loading_progress_radial", 0))
    {
        loadingProgressRadial = new CUILoadingScreenRadialProgress();
        AttachChild(loadingProgressRadial);
        loadingProgressRadial->SetAutoDelete(true);
        CUIXmlInit::InitStatic(uiXml, "loading_progress_radial", 0, loadingProgressRadial);
        loadingProgressRadial->SetSectorCount((u32)uiXml.ReadAttribInt("loading_progress_radial", 0, "sector_count", 64));
    }

    InitKosterOverlay(uiXml);
}

void UILoadingScreen::Update(const int stagesCompleted, const int stagesTotal) 
{
    std::lock_guard<std::recursive_mutex> lock(syncMutex);
    if (!cursorShown)
    {
        if (!GetUICursor().IsVisible())
            GetUICursor().Show();
        cursorShown = true;
    }

    const auto now = std::chrono::steady_clock::now();
    float dt = 0.016f;
    if (hasLastTick)
    {
        dt = std::chrono::duration<float>(now - lastTick).count();
        clamp(dt, 0.f, 0.1f);
    }
    lastTick = now;
    hasLastTick = true;
    loadingProgress->SetPos(stagesCompleted, stagesTotal);
    loadingProgress->Tick(dt);
    if (loadingProgressRadial)
    {
        loadingProgressRadial->SetPos(loadingProgress->GetStage());
        loadingProgressRadial->Tick(dt);
    }

    UpdateKosterOverlay();
    UpdateTipButtons();
    CUIWindow::Update();
    Draw();
}

void UILoadingScreen::ForceFinish() 
{
    std::lock_guard<std::recursive_mutex> lock(syncMutex);
    loadingProgress->SetPos(1.f);
}

void UILoadingScreen::SetLevelLogo(const char* name) const 
{ 
    std::lock_guard<std::recursive_mutex> lock(syncMutex);
    loadingLogo->InitTexture(name); 
}

void UILoadingScreen::SetStageTitle(const char* title) const 
{
    std::lock_guard<std::recursive_mutex> lock(syncMutex);
    loadingStage->TextItemControl()->SetText(title);
}

void UILoadingScreen::SetStageTip(const char* header, const char* tipNumber,
                                  const char* tip) const 
{
    std::lock_guard<std::recursive_mutex> lock(syncMutex);
    tipHeader = header ? header : "";

    if (loadingHeader)
        loadingHeader->TextItemControl()->SetText(header);

    if (loadingTipNumber)
        loadingTipNumber->TextItemControl()->SetText(tipNumber);

    if (loadingTip)
        loadingTip->TextItemControl()->SetText(tip);

    // Запоминаем номер совета и набор строк (single: ls_tip_N, mp: ls_mp_tip_N),
    // чтобы кнопки могли листать советы без Lua.
    tipIndex = 0;
    if (tipNumber)
    {
        for (const char* p = tipNumber; *p; ++p)
        {
            if (*p >= '0' && *p <= '9')
                tipIndex = tipIndex * 10 + (*p - '0');
        }
    }

    tipCount = 0;
    tipSingle = true;
    if (g_pStringTable && tipIndex > 0)
    {
        auto count_tips = [](bool single)
        {
            int count = 0;
            for (int i = 1; i < 512; ++i)
            {
                char id[64];
                xr_sprintf(id, single ? "ls_tip_%d" : "ls_mp_tip_%d", i);
                shared_str translated = g_pStringTable->translate(id);
                if (!xr_strcmp(translated.c_str(), id))
                    break;
                count = i;
            }
            return count;
        };

        char id[64];
        xr_sprintf(id, "ls_tip_%d", tipIndex);
        tipSingle = !xr_strcmp(g_pStringTable->translate(id).c_str(), tip ? tip : "");
        tipCount = count_tips(tipSingle);
        if (tipCount <= 0)
        {
            tipSingle = true;
            tipCount = count_tips(true);
        }
    }
}

bool UILoadingScreen::HandleTipMousePress(int button)
{
    if (button != 0)
        return false;
    if (!loadingTipPrev && !loadingTipNext)
        return false;

    const Fvector2 pt = GetUICursor().GetCursorPosition();
    if (TipButtonContains(loadingTipPrev, pt))
        return SwitchTip(-1);
    if (TipButtonContains(loadingTipNext, pt))
        return SwitchTip(1);
    return false;
}

bool UILoadingScreen::HandleTipKeyPress(int dik)
{
    if (dik == SDL_SCANCODE_LEFT)
        return SwitchTip(-1);
    if (dik == SDL_SCANCODE_RIGHT)
        return SwitchTip(1);
    return false;
}

void UILoadingScreen::UpdateTipCursor(int dx, int dy)
{
    if (GetUICursor().IsVisible())
        GetUICursor().UpdateCursorPosition(dx, dy);
}

bool UILoadingScreen::SwitchTip(int delta)
{
    std::lock_guard<std::recursive_mutex> lock(syncMutex);
    if (tipIndex <= 0 || tipCount <= 1 || !g_pStringTable)
        return false;

    int next = tipIndex + delta;
    if (next < 1)
        next = tipCount;
    if (next > tipCount)
        next = 1;

    char id[64];
    xr_sprintf(id, tipSingle ? "ls_tip_%d" : "ls_mp_tip_%d", next);
    shared_str tip = g_pStringTable->translate(id);
    if (!xr_strcmp(tip.c_str(), id))
        return false;

    char number[96];
    xr_sprintf(number, "%s%d:", g_pStringTable->translate("ls_tip_number").c_str(), next);
    if (loadingTipNumber)
        loadingTipNumber->TextItemControl()->SetText(number);
    if (loadingTip)
        loadingTip->TextItemControl()->SetText(tip.c_str());

    tipIndex = next;
    Msg("* [TIPS] %d/%d", tipIndex, tipCount);
    return true;
}

bool UILoadingScreen::TipButtonContains(CUIStatic* wnd, const Fvector2& pt) const
{
    if (!wnd)
        return false;
    Frect r;
    wnd->GetAbsoluteRect(r);
    return pt.x >= r.left && pt.x <= r.right && pt.y >= r.top && pt.y <= r.bottom;
}

void UILoadingScreen::UpdateTipButtons()
{
    int hover = 0;
    if (cursorShown)
    {
        const Fvector2 pt = GetUICursor().GetCursorPosition();
        if (TipButtonContains(loadingTipPrev, pt))
            hover = -1;
        else if (TipButtonContains(loadingTipNext, pt))
            hover = 1;
    }

    if (hover == tipHover)
        return;

    if (loadingTipPrev)
        loadingTipPrev->SetTextColor(hover == -1 ? tipButtonHoverColor : tipButtonColor);
    if (loadingTipNext)
        loadingTipNext->SetTextColor(hover == 1 ? tipButtonHoverColor : tipButtonColor);
    tipHover = hover;
}

void UILoadingScreen::Draw()
{
    std::lock_guard<std::recursive_mutex> lock(syncMutex);
    CUIWindow::Draw();
    if (cursorShown)
        GetUICursor().OnRender();
}

// KOSTER.FIELD: текстовый оверлей поверх стандартного экрана загрузки.
void UILoadingScreen::InitKosterOverlay(CUIXml& uiXml)
{
    if (!uiXml.NavigateToNode("koster_brand", 0))
        return;
    kosterBrand = UIHelper::CreateStatic(uiXml, "koster_brand", this);
    kosterBrandSub = UIHelper::CreateStatic(uiXml, "koster_brand_sub", this);
    kosterZone = UIHelper::CreateStatic(uiXml, "koster_zone", this);
    kosterTitle = UIHelper::CreateStatic(uiXml, "koster_title", this);
    kosterLocation = UIHelper::CreateStatic(uiXml, "koster_location", this);
    kosterPercent = UIHelper::CreateStatic(uiXml, "koster_percent", this);
    if (uiXml.NavigateToNode("koster_progress_bg", 0))
        kosterProgressBg = UIHelper::CreateStatic(uiXml, "koster_progress_bg", this);
    if (uiXml.NavigateToNode("koster_progress", 0))
        kosterProgress = UIHelper::CreateStatic(uiXml, "koster_progress", this);
    kosterBarWidth = (float)uiXml.ReadAttribInt("koster_progress", 0, "width", 466);

    if (kosterBrand) kosterBrand->TextItemControl()->SetText("KOSTER.FIELD");
    if (kosterBrandSub) kosterBrandSub->TextItemControl()->SetText("S.T.A.L.K.E.R. — ПОКА ГОРИТ КОСТЁР");
    if (kosterZone) kosterZone->TextItemControl()->SetText("ЗОНА ОТЧУЖДЕНИЯ · IX-RAY");
    if (kosterTitle) kosterTitle->TextItemControl()->SetText("ЗАГРУЗКА");
    if (kosterLocation && g_pGameLevel)
        kosterLocation->TextItemControl()->SetText(g_pStringTable ? g_pStringTable->translate(g_pGameLevel->name().c_str()).c_str() : g_pGameLevel->name().c_str());

    if (kosterProgressBg) kosterProgressBg->SetTextureColor(color_rgba(22, 18, 12, 210));
    if (kosterProgress) kosterProgress->SetTextureColor(color_rgba(232, 180, 92, 255));
}

void UILoadingScreen::UpdateKosterOverlay()
{
    if (!kosterProgress && !kosterPercent)
        return;
    const float stage = loadingProgress ? loadingProgress->GetStage() : 0.f;
    if (kosterLocation && g_pGameLevel && g_pStringTable)
        kosterLocation->TextItemControl()->SetText(g_pStringTable->translate(g_pGameLevel->name().c_str()).c_str());
    if (kosterProgress)
    {
        const Fvector2 sz = kosterProgress->GetWndSize();
        kosterProgress->SetWndSize(Fvector2().set(kosterBarWidth * stage, sz.y));
    }
    if (kosterPercent)
    {
        char buf[32];
        xr_sprintf(buf, sizeof(buf), "%d%%", (int)(stage * 100.f + 0.5f));
        kosterPercent->TextItemControl()->SetText(buf);
    }
}