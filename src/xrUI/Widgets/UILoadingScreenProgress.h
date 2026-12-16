#pragma once

#include "UIStatic.h"

class CUIStatic;

class UI_API CUILoadingScreenProgress : 
	public CUIStatic
{
	friend class CUIXmlInit;
public:
						CUILoadingScreenProgress		();
	virtual				~CUILoadingScreenProgress		();
	void				SetPos					(int pos, int max);
	void				SetPos					(float pos);
	void				Tick					(float dt);
	float				GetStage				() const { return m_stage; }

	virtual void		Draw					();
	bool				m_double_progress;

	virtual CUIWindow* ui_cast_window() { return this; }
	virtual CUIStatic* ui_cast_static() { return this; }

protected:
	u32					m_sectorCount;
	float				m_stage;
	float				m_targetStage;
	float				m_time;
};

// Радиальный индикатор загрузки. Рисует полное тёмное кольцо + дугу прогресса
// и бегущий блик. Не зависит от пропорций текстуры (в отличие от CUIProgressShape):
// UV фиксируется внутри сплошной текстуры, а геометрия считается по окружности.
class UI_API CUILoadingScreenRadialProgress :
	public CUIStatic
{
public:
						CUILoadingScreenRadialProgress		();
	void				SetPos					(float pos) { m_targetStage = pos; }
	void				SetSectorCount			(u32 count) { if (count >= 8) m_sectorCount = count; }
	void				Tick					(float dt);
	virtual void		Draw					();

	virtual CUIWindow* ui_cast_window() { return this; }
	virtual CUIStatic* ui_cast_static() { return this; }

protected:
	u32					m_sectorCount;
	float				m_stage;
	float				m_targetStage;
	float				m_time;
};
