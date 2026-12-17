#pragma once

#include "../../xrEngine/ILoadingScreen.h"
#include "../../xrUI/Widgets/UIStatic.h"
#include "../../xrUI/Widgets/UIWindow.h"
#include "../../xrUI/Widgets/UILoadingScreenProgress.h"
#include <mutex>
#include <chrono>
#include <string>

class CApplication;

class UILoadingScreen final :
    public ILoadingScreen, 
    public CUIWindow 
{
    CUIStatic* loadingProgressBackground;
    CUILoadingScreenProgress* loadingProgress;
    CUILoadingScreenRadialProgress* loadingProgressRadial;
    CUIStatic* loadingLogo;
    CUIStatic* loadingProgressPercent;

    CUIStatic* loadingStage;
    CUIStatic* loadingHeader;
    CUIStatic* loadingTipNumber;
    CUIStatic* loadingTip;
    CUIStatic* loadingTipPrev;
    CUIStatic* loadingTipNext;
    CUIStatic* kosterBrand;
    CUIStatic* kosterBrandSub;
    CUIStatic* kosterZone;
    CUIStatic* kosterTitle;
    CUIStatic* kosterLocation;
    CUIStatic* kosterPercent;
    CUIStatic* kosterProgressBg;
    CUIStatic* kosterProgress;
    float kosterBarWidth;
    bool progressUnderBackground;
    // Worker-загрузка меняет тексты/стадии, главный поток рисует кадр.
    mutable std::recursive_mutex syncMutex;
    std::chrono::steady_clock::time_point lastTick;
    bool hasLastTick;
    bool cursorShown;
    int tipHover;
    u32 tipButtonColor;
    u32 tipButtonHoverColor;
    mutable int tipIndex;
    mutable int tipCount;
    mutable bool tipSingle;
    mutable std::string tipHeader;
    bool TipButtonContains(CUIStatic* wnd, const Fvector2& pt) const;
    void UpdateTipButtons();
    void InitKosterOverlay(CUIXml& uiXml);
    void UpdateKosterOverlay();
public:
    UILoadingScreen();
    ~UILoadingScreen() override;

    void Initialize() override;

    void Update(const int stagesCompleted, const int stagesTotal) override;
    void ForceFinish() override;

    void SetLevelLogo(const char* name) const override;
    void SetStageTitle(const char* title) const override;
    void SetStageTip(const char* header, const char* tipNumber, const char* tip) const override;
    bool HandleTipMousePress(int button) override;
    bool HandleTipKeyPress(int dik) override;
    void UpdateTipCursor(int dx, int dy) override;
    bool SwitchTip(int delta);
    virtual void Draw();

    virtual CUIWindow* ui_cast_window() { return this; }
};
