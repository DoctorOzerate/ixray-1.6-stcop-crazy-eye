#pragma once
#include "../xrUI/UITextureMaster.h"
#include "../Include/xrRender/UIShader.h"
#include "../Include/xrRender/UIRender.h"
#include "KosterJournal.h"

extern ENGINE_API u32 hudReadingFrame;

// Only the ink is dynamic. The book and live hands are ordinary skinned HUD
// visuals. The layout binds each glyph to the same triangles as book.ogf.
namespace KosterJournalHud
{
class JournalInk
{
	struct Face { u16 v[3]; };
	struct Tex { u16 u,v; };
	struct Anchor { Fvector pos; u32 bone; };
	std::vector<Anchor> anchors;
	std::vector<Fvector> deformed;
	std::vector<Face> faces;
	std::vector<Tex> uv;
	ui_shader shader;
	bool ready = false;
	struct Page
	{
		u32 first, count;
	};
	Page pages[4]{};
	u8 widths[4][256]{};
	struct GlyphPoint
	{
		float x, y, a, b;
	};
	struct InkVertex
	{
		float a, b, u, v;
		u8 header;
	};
	std::vector<std::vector<InkVertex>> ink;
	bool useInkShader = true;
public:
	bool Load(IKinematics* model)
	{
		auto* file = FS.r_open("$game_meshes$", "dynamics\\devices\\kt_journal\\book.ink");
		if (!file) return false;
		const auto read = [&]()
		{
			if (file->length()<12 || file->r_u32()!=0x314b4e49) return false;
			const u32 n=file->r_u32(), count=file->r_u32();
			if (!n || !count || n>65535 || count>65535 ||
				file->elapsed()!=n*sizeof(Anchor)+count*18+sizeof(widths)+sizeof(pages)) return false;
			anchors.resize(n);
			deformed.resize(n);
			faces.resize(count);
			uv.resize(3*count);
			ink.resize(count);
			file->r(anchors.data(), n*sizeof(Anchor));
			file->r(faces.data(), count*sizeof(Face));
			file->r(uv.data(), count*3*sizeof(Tex));
			file->r(widths,sizeof(widths));
			file->r(pages,sizeof(pages));
			for (auto& vertex : anchors)
				if (vertex.bone>=model->LL_BoneCount()) return false;
			for (auto& face : faces)
				for (auto index : face.v) if (index>=n) return false;
			for (auto& page : pages)
				if (page.first>=count || page.count>count-page.first) return false;
			return true;
		};
		ready=read();
		FS.r_close(file);
		if (ready) shader=CUITextureMaster::CreateTextureShader("ui\\journal_fonts", "hud_journal_ink");
		return ready && shader->inited();
	}

	// Clip each glyph to its paper triangles once, in UV space. Its barycentric
	// coordinates remain valid as the sheet rolls over and reverses direction.
	void Stamp(int page, int font, u8 code, float x, float y, float size, int tint = -1)
	{
		const float h = size * .704f;
		const auto range = pages[page];
		for (u32 id = range.first; id < range.first + range.count; ++id)
		{
			GlyphPoint poly[10]{}, temp[10]{};
			for (int k = 0; k < 3; ++k)
			{
				const auto t = uv[id * 3 + 2 - k];
				float u = (t.u / 31.999f - 1539.f) / 506.f;
				if (page == 0 || page == 3)
				{
					u = 1 - u;
				}
				poly[k] = {u, (1021.f - t.v / 31.999f) / 506.f, float(k == 2), float(k == 1)};
			}
			if (std::min({poly[0].x, poly[1].x, poly[2].x}) >= x + size ||
				std::max({poly[0].x, poly[1].x, poly[2].x}) <= x ||
				std::min({poly[0].y, poly[1].y, poly[2].y}) >= y + h ||
				std::max({poly[0].y, poly[1].y, poly[2].y}) <= y)
			{
				continue;
			}
			int n = 3;
			for (int edge = 0; edge < 4 && n >= 3; ++edge)
			{
				auto distance = [&](GlyphPoint p)
				{
					if (edge == 0)
					{
						return p.x - x;
					}
					if (edge == 1)
					{
						return x + size - p.x;
					}
					if (edge == 2)
					{
						return p.y - y;
					}
					return y + h - p.y;
				};
				int len = 0;
				for (int i = 0; i < n; ++i)
				{
					auto a = poly[i], b = poly[(i + 1) % n];
					float da = distance(a), db = distance(b);
					if (da >= 0)
					{
						temp[len++] = a;
					}
					if ((da < 0) != (db < 0))
					{
						const float t = da / (da - db);
						temp[len++] = {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.a + (b.a - a.a) * t, a.b + (b.b - a.b) * t};
					}
				}
				std::copy_n(temp, len, poly);
				n = len;
			}
			for (int i = 1; i + 1 < n; ++i)
			{
				for (int k : {0, i, i + 1})
				{
					const auto p = poly[k];
					ink[id].push_back({p.a, p.b, ((code % 16) * 64 + .5f + 63 * (p.x - x) / size) / 2048.f, ((code / 16) * 64 + .5f + 63 * (p.y - y) / h) / 2048.f, u8(tint >= 0 ? tint : (page == 0 || page == 3) ? 255 : 32 + 64 * font)});
				}
			}
		}
	}

public:
	// Contents use one line per entry, with a separate right-aligned page number.
	void LayoutIndex(int page, const char* text)
	{
		auto line = [&](const std::string& str, float x, float y, float size, float limit, int tint, bool right = false)
		{
			float width = 0;
			for (u8 c : str) width += widths[0][c] / 64.f;
			if (width <= 0) return;
			size = std::min(size, limit / width);
			if (right) x -= width * size;
			for (u8 c : str)
			{
				if (c != ' ') Stamp(page, 0, c, x - .11f * size, y, size, tint);
				x += widths[0][c] * size / 64.f;
			}
		};
		for (int row = 0; *text && row <= 16; ++row)
		{
			const char* end = strchr(text, '\n');
			if (!end) end = text + strlen(text);
			std::string str(text, end);
			text = *end ? end + 1 : end;
			if (!row) line(str, .09f, .052f, .096f, .82f, 255);
			else if (str[0] == '#') line(str.substr(1), .09f, .89f, .06f, .82f, 255);
			else if (!str.empty())
			{
				const bool selected = str[0] == '>';
				const auto bar = str.rfind('|');
				const float y = .15f + (row - 1) * .048f;
				const int tint = selected ? 48 : 32;
				if (selected) line(">", .066f, y, .075f, .06f, tint);
				line(str.substr(1, bar - 1), .13f, y, .069f, .65f, tint);
				if (bar != std::string::npos) line(str.substr(bar + 1), .92f, y, .067f, .12f, tint, true);
			}
		}
	}

	int LayoutPage(int page, const char* text, bool draw, int style)
	{
		if (!ready || page < 0 || page >= 4 || !text)
		{
			return 0;
		}
		auto range = pages[page];
		if (draw)
		{
			for (u32 i = 0; i < range.count; ++i)
			{
				ink[range.first + i].clear();
			}
		}
		if (draw && style == 4) { LayoutIndex(page, text); return 0; }
		const bool title = page == 0 || page == 3;
		const int font = title || !useInkShader ? 0 : std::clamp(style, 0, 3);
		constexpr float sizes[] = {.078f, .081f, .077f, .074f};
		const float size = title ? .092f : sizes[font];
		const float left = title ? .09f : .098f;
		float x = left, y = .072f;
		const auto* cursor = reinterpret_cast<const u8*>(text);
		for (; *cursor && y < .92f; ++cursor)
		{
			const u8 c = *cursor;
			if (c == '\r')
			{
				continue;
			}
			if (c == '\n' || (c == '\\' && cursor[1] == 'n'))
			{
				if (c == '\\')
				{
					++cursor;
				}
				y += 1.f / 22;
				x = left;
				continue;
			}
			if (c <= 32)
			{
				float word = 0;
				for (auto it = cursor + 1; *it > 32 && word < 1; ++it)
				{
					word += size * widths[font][*it] / 64;
				}
				x += size * .22f;
				if (x + word > .916f)
				{
					x = left;
					y += 1.f / 22;
				}
				continue;
			}
			const float dx = size * widths[font][c] / 64;
			if (x + dx > .924f)
			{
				x = left;
				y += 1.f / 22;
			}
			if (y >= .92f)
			{
				break;
			}
			if (draw)
			{
				Stamp(page, font, c, x - size * .11f, y, size);
			}
			x += dx;
		}
		return int(cursor - reinterpret_cast<const u8*>(text));
	}

	// Lua can submit the destination before the HUD has evaluated the first
	// pose of the turn. Keep the last complete spread until the loose leaf
	// is on the starting side of the new animation.
	struct PendingPage
	{
		std::string text;
		int font = 0;
		bool dirty = false;
	};
	PendingPage pending[4];
	int startingSide = -1;
	void SetPage(int page, const char* text, int font)
	{
		if (page < 0 || page >= 4 || !text) return;
		pending[page] = {text, font, true};
	}
	void BeginMotion(const char* alias)
	{
		startingSide = !strcmp(alias, "anm_prev") ? 3 : !strcmp(alias, "anm_next") ? 2 : -1;
	}
	bool FacingCamera(size_t id) const
	{
		const auto& tri = faces[id].v;
		const auto& a = deformed[tri[0]];
		Fvector ab, ac, n;
		ab.sub(deformed[tri[1]], a);
		ac.sub(deformed[tri[2]], a);
		n.crossproduct(ab, ac);
		return n.dotproduct(a) > 0.f;
	}
	void CommitPages()
	{
		if (startingSide >= 0)
		{
			const auto& leaf = pages[startingSide];
			if (leaf.count && !FacingCamera(leaf.first + leaf.count / 2)) return;
			startingSide = -1;
		}
		for (int i = 0; i < 4; ++i)
		{
			auto& page = pending[i];
			if (!page.dirty) continue;
			LayoutPage(i, page.text.c_str(), true, page.font);
			page.dirty = false;
		}
	}
	int PageLength(const char* text, int font) { return LayoutPage(1, text, false, font); }

	void Draw(IKinematics* model,float scale)
	{
		if (!ready) return;
		for (size_t i=0; i<anchors.size(); ++i)
		{
			const auto& v=anchors[i];
			model->LL_GetBoneInstance(u16(v.bone)).mRenderTransform.transform_tiny(deformed[i],v.pos);
		}
		CommitPages();
		UIRender->SetShader(*shader);
		UIRender->CacheSetCullMode(ERHI_CULLMODE::NONE);
		unsigned used=0;
		for (size_t id=0; id<faces.size(); ++id)
		{
			if (ink[id].empty()) continue;
			auto& tri=faces[id].v;
			const auto& a=deformed[tri[0]];
			const auto& b=deformed[tri[1]];
			const auto& c=deformed[tri[2]];
			if (!FacingCamera(id)) continue;
			// A resting leaf can be only 0.31 mm above the fixed sheet.
			const float bias = id < pages[2].first ? .9998f : .99945f;
			for (auto& v : ink[id])
			{
				if (!used) UIRender->StartPrimitive(12288,IUIRender::ptTriList,IUIRender::pttLIT);
				const float w=1-v.a-v.b;
				UIRender->PushPoint((a.x*v.a+b.x*v.b+c.x*w)*bias*scale,
					(a.y*v.a+b.y*v.b+c.y*w)*bias*scale,(a.z*v.a+b.z*v.b+c.z*w)*bias,
					color_rgba(200,200,200,v.header),v.u,v.v);
				if (++used==12288) { UIRender->FlushPrimitive(); used=0; }
			}
		}
		if (used) UIRender->FlushPrimitive();
		UIRender->CacheSetCullMode(ERHI_CULLMODE::BACK);
	}
};

static animator_item* book = nullptr;
static JournalInk* ink = nullptr;
static int command = 0;
static float scale = 1.f;
bool Active() { return book && book->IsPlaying; }
bool Prepared() { return book!=nullptr; }
void Reset()
{
	if (Active() && g_player_hud && g_player_hud->GetModel())
	{
		auto* hands=g_player_hud->GetModel();
		hands->PlayCycle("hand_idle_doun");
		hands->dcast_PKinematics()->CalculateBones_Invalidate();
	}
	delete book;
	book=nullptr;
	xr_delete(ink);
	command=0;
}
bool Prepare()
{
	if (book || !g_player_hud || !g_player_hud->GetModel() || !Render ||
		Render->get_dx_level()<0x000A0000 || !pSettings->section_exist("kt_journal_hud")) return false;
	auto* hands=g_player_hud->GetModel();
	for (const auto& entry : pSettings->r_section("kt_journal_hud").Data)
		if (strncmp(entry.first.c_str(),"anm_",4)==0 && !hands->ID_Cycle_Safe(entry.second.c_str()).valid()) return false;
	book=new animator_item(nullptr,g_player_hud,"kt_journal_hud");
	ink=new JournalInk();
	if (!book->m_item || !book->m_item->dcast_PKinematicsAnimated() || !ink->Load(book->m_item))
	{
		Reset();
		return false;
	}
	Msg("* [journal] animator_item ready, OGF bones=%u",u32(book->m_item->LL_BoneCount()));
	return true;
}
float Play(const char* alias)
{
	if (!book || !alias || strncmp(alias,"anm_",4)!=0 || !pSettings->line_exist("kt_journal_hud",alias)) return 0.f;
	ink->BeginMotion(alias);
	const CMotionDef* md=nullptr;
	const u32 ms=book->anim_play(shared_str(alias),false,md);
	if (ms) return float(ms)*.001f;
	auto* model=book->m_item->dcast_PKinematicsAnimated();
	const MotionID motion=model->ID_Cycle_Safe(pSettings->r_string("kt_journal_hud",alias));
	return motion.valid() ? model->LL_GetRootMotion(motion)->GetLength() : 0.f;
}
void Draw()
{
	if (Active()) ink->Draw(book->m_item,scale);
}
void SetPage(int page,const char* text,int font) { if (ink) ink->SetPage(page,text,font); }
int PageLength(const char* text,int font) { return ink ? ink->PageLength(text,font) : 0; }
int TakeCommand() { const int result=command; command=0; return result; }
void Request(int value) { if (command!=3) command=value; }
}
