////////////////////////////////////////////////////////////////////////////
//	Module 		: UILoadingScreenProgress.cpp
//	Created 	: 17.07.2025
//	Author		: St4lker0k765
//	Description : Smooth progress bar for loading screen implementation
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "UILoadingScreenProgress.h"

#include "UIStatic.h"
#include "../Include/xrRender/UIShader.h"
#include "../Include/xrRender/UIRender.h"
#include <cmath>

CUILoadingScreenProgress::CUILoadingScreenProgress()
{
	m_stage				= 0;
	m_targetStage		= 0;
	m_time				= 0;
	m_sectorCount		= 40;
	m_double_progress	= false;
};

CUILoadingScreenProgress::~CUILoadingScreenProgress()
{
}	

void CUILoadingScreenProgress::SetPos(int pos, int max)
{
    m_targetStage = max > 0 ? float(pos) / float(max) : 0.f;
}

void CUILoadingScreenProgress::SetPos(float pos) 
{
    m_targetStage = pos;
}

void CUILoadingScreenProgress::Tick(float dt)
{
    // Время анимации ведёт сам виджет: во время загрузки FrameMove() не вызывается
    // и Device.dwTimeGlobal стоит на месте.
    m_time += dt;
    const float k = 1.f - std::exp(-dt * 12.f);
    m_stage += (m_targetStage - m_stage) * k;
    if (std::fabs(m_targetStage - m_stage) < 0.0005f)
        m_stage = m_targetStage;
}

u32 calc_progress_color(u32 idx, u32 total, float stage, float max_stage, bool useLegacyCount, float animTime)
{
    if (useLegacyCount && idx > (total / 2))
        idx = total - idx;

    float kk = (stage / max_stage) * (float((total) / (1 + useLegacyCount)));
    float f = 1 / (exp((float(idx) - kk) * 0.9f) + 1.0f);

    // Бегущий блик: даже на пустой части полосы видно, что загрузка жива.
    const float x = float(idx) / float(total);
    const float wavePos = fmodf(animTime * 0.55f, 1.f) * 1.25f - 0.125f;
    const float wave = exp(-powf((x - wavePos) / 0.085f, 2.f));
    f += wave * (0.12f + 0.35f * f);
    clamp(f, 0.f, 1.f);

    return color_argb_f(f, 1.0f, 1.0f, 1.0f);
}

void CUILoadingScreenProgress::Draw()
{
	UIRender->SetShader				(*GetShader());

	Fvector2						tsize;
	UIRender->GetActiveTextureResolution(tsize);

	
	UIRender->StartPrimitive		(2 * (m_sectorCount + 1),IUIRender::ptTriStrip, UI().m_currentPointType);
	
    Frect back_coords = GetWndRect();

    UI().ClientToScreenScaled(back_coords.lt, back_coords.x1, back_coords.y1);
    UI().ClientToScreenScaled(back_coords.rb, back_coords.x2, back_coords.y2);

    Frect back_tex_coords = GetUIStaticItem().GetTextureRect();

    back_tex_coords.lt.x /= tsize.x;
    back_tex_coords.lt.y /= tsize.y;
    back_tex_coords.rb.x /= tsize.x;
    back_tex_coords.rb.y /= tsize.y;

    static float offs = -0.5f;
    float pos_delta = back_coords.width() / m_sectorCount;
    float tc_delta = back_tex_coords.width() / m_sectorCount;

    for (u32 idx = 0; idx < m_sectorCount + 1; ++idx)
    {
        u32 clr = calc_progress_color(idx, m_sectorCount, m_stage, 1.0f, m_double_progress, m_time);
        UIRender->PushPoint(back_coords.lt.x + pos_delta * idx + offs, back_coords.rb.y + offs, 0 + EPS_S, clr, back_tex_coords.lt.x + tc_delta * idx, back_tex_coords.rb.y);
        UIRender->PushPoint(back_coords.lt.x + pos_delta * idx + offs, back_coords.lt.y + offs, 0 + EPS_S, clr, back_tex_coords.lt.x + tc_delta * idx, back_tex_coords.lt.y);
    }

	UIRender->FlushPrimitive();
}

CUILoadingScreenRadialProgress::CUILoadingScreenRadialProgress()
{
	m_sectorCount = 64;
	m_stage = 0.f;
	m_targetStage = 0.f;
	m_time = 0.f;
}

void CUILoadingScreenRadialProgress::Tick(float dt)
{
	m_time += dt;
	const float k = 1.f - std::exp(-dt * 12.f);
	m_stage += (m_targetStage - m_stage) * k;
	if (std::fabs(m_targetStage - m_stage) < 0.0005f)
		m_stage = m_targetStage;
}

void CUILoadingScreenRadialProgress::Draw()
{
	UIRender->SetShader(*GetShader());

	Fvector2 tsize;
	UIRender->GetActiveTextureResolution(tsize);

	Frect wnd = GetWndRect();
	UI().ClientToScreenScaled(wnd.lt, wnd.x1, wnd.y1);
	UI().ClientToScreenScaled(wnd.rb, wnd.x2, wnd.y2);

	const Frect tex = GetUIStaticItem().GetTextureRect();
	// Текстура полосы сплошная — берём её центр как постоянный цвет кольца.
	const float u = 0.5f * (tex.lt.x + tex.rb.x) / tsize.x;
	const float v = 0.5f * (tex.lt.y + tex.rb.y) / tsize.y;

	const float cx = 0.5f * (wnd.lt.x + wnd.rb.x);
	const float cy = 0.5f * (wnd.lt.y + wnd.rb.y);
	const float radius = 0.5f * std::min(wnd.width(), wnd.height()) - 2.f;
	const float inner = radius * 0.70f;
	if (radius <= 0.f)
		return;

	auto push_sector = [&](u32 idx, u32 clr)
	{
		const float a0 = -PI_MUL_2 * 0.25f + PI_MUL_2 * float(idx) / float(m_sectorCount);
		const float a1 = -PI_MUL_2 * 0.25f + PI_MUL_2 * float(idx + 1) / float(m_sectorCount);
		const float c0 = cosf(a0), s0 = sinf(a0), c1 = cosf(a1), s1 = sinf(a1);
		auto pt = [&](float c, float s, float rad)
		{
			UIRender->PushPoint(cx + c * rad, cy + s * rad, 0 + EPS_S, clr, u, v);
		};
		// Треугольники ориентированы так же, как в CUIProgressShape.
		pt(c0, s0, inner); pt(c0, s0, radius); pt(c1, s1, radius);
		pt(c0, s0, inner); pt(c1, s1, radius); pt(c1, s1, inner);
	};

	// 1. Полное тёмное кольцо (фон), чтобы низ/верх никогда не «пропадали».
	UIRender->StartPrimitive(m_sectorCount * 6, IUIRender::ptTriList, UI().m_currentPointType);
	const u32 track = color_argb_f(0.16f, 1.f, 1.f, 1.f);
	for (u32 i = 0; i < m_sectorCount; ++i)
		push_sector(i, track);
	UIRender->FlushPrimitive();

	// 2. Дуга прогресса + бегущий блик.
	UIRender->StartPrimitive(m_sectorCount * 6, IUIRender::ptTriList, UI().m_currentPointType);
	for (u32 i = 0; i < m_sectorCount; ++i)
		push_sector(i, calc_progress_color(i + 1, m_sectorCount, m_stage, 1.f, false, m_time));
	UIRender->FlushPrimitive();
}
