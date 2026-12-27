// Included inside UIDebugger's private namespace.
struct LayoutLab
{
    bool open = false, box = false, rulers = false, guides = false, pick = false, trace = false;
    ImVec2 start{}, guide{320, 240};
    float delta[2]{}, factor = 1, palette[8][4]{};
    int swatch = 0, profile = 1, resolution[2] = {1920, 1080};
    xr_vector<CUIWindow *> group;
    xr_map<CUIWindow *, bool> locks;
    xr_map<CUIWindow *, xr_string> issues;
    xr_map<CUIWindow *, Fvector2> watched;
    xr_map<CUIWindow *, xr_vector<void *>> stacks;
    xr_map<xr_string, int> destroyed;
    xr_map<xr_string, SWidgetState> shots[2];
    xr_map<xr_string, bool> favorites;
    bool loaded = false;
    void remove(CUIWindow *w)
    {
        group.erase(std::remove(group.begin(), group.end(), w), group.end());
        locks.erase(w);
        issues.erase(w);
        watched.erase(w);
        stacks.erase(w);
    }
};
LayoutLab &Lab()
{
    static LayoutLab *data = new LayoutLab();
    return *data;
}
void ClearLayoutPointers()
{
    auto &l = Lab();
    l.group.clear();
    l.locks.clear();
    l.issues.clear();
    l.watched.clear();
    l.stacks.clear();
    l.box = l.pick = false;
}
bool Locked(CUIWindow *w)
{
    return Lab().locks.count(w) != 0;
}
xr_string LayoutKey(CUIWindow *w)
{
    auto &sources = State().Sources;
    auto it = sources.find(w);
    if (it != sources.end() && it->second.XmlFile.size() && !it->second.XmlNodePath.empty())
        return xr_string(it->second.XmlFile.c_str()) + " / " + it->second.XmlNodePath.c_str();
    xr_string result = TypeName(w);
    for (auto p = w; p; p = p->GetParent())
        if (p->WindowName().size())
            result = xr_string(p->WindowName().c_str()) + "/" + result;
    return result;
}
void ToggleMember(CUIWindow *w)
{
    auto &g = Lab().group;
    auto i = std::find(g.begin(), g.end(), w);
    if (i == g.end())
        g.push_back(w);
    else
        g.erase(i);
}
void LayoutInput(const ImVec2 &m, bool over)
{
    auto &l = Lab();
    if (l.pick && !over && ImGui::IsMouseClicked(0))
    {
#ifdef _WIN32
        POINT pt{};
        if (GetCursorPos(&pt))
        {
            HDC dc = GetDC(nullptr);
            if (dc)
            {
                const auto c = GetPixel(dc, pt.x, pt.y);
                ReleaseDC(nullptr, dc);
                if (c != CLR_INVALID)
                {
                    float *p = l.palette[l.swatch];
                    p[0] = GetRValue(c) / 255.f;
                    p[1] = GetGValue(c) / 255.f;
                    p[2] = GetBValue(c) / 255.f;
                    p[3] = 1;
                }
                else
                    SetStatus("Screen pixel unavailable");
            }
        }
#endif
        l.pick = false;
        return;
    }
    if (!over && ImGui::GetIO().KeyCtrl && ImGui::IsMouseClicked(0))
    {
        l.box = true;
        l.start = m;
        l.open = true;
    }
    if (!l.box)
        return;
    if (ImGui::IsKeyPressed(ImGuiKey_Escape))
    {
        l.box = false;
        return;
    }
    ImVec2 a(ImMin(l.start.x, m.x), ImMin(l.start.y, m.y)), b(ImMax(l.start.x, m.x), ImMax(l.start.y, m.y));
    ImGui::GetForegroundDrawList()->AddRect(a, b, IM_COL32(0, 230, 200, 255));
    if (!ImGui::IsMouseDown(0))
    {
        l.box = false;
        if (b.x - a.x < 4 && b.y - a.y < 4)
        {
            if (State().Hovered)
                ToggleMember(State().Hovered);
            return;
        }
        l.group.clear();
        for (auto w : State().Drawn)
            if (IsAlive(w) && !IsServicePartHidden(w))
            {
                ImVec2 x, y;
                GetScaledRect(w, x, y);
                if (x.x >= a.x && x.y >= a.y && y.x <= b.x && y.y <= b.y && y.x > x.x && y.y > x.y)
                    l.group.push_back(w);
            }
    }
}
void TransformGroup(int mode)
{
    auto &l = Lab();
    auto g = l.group;
    if (g.empty())
        return;
    for (auto w : g)
        if (!IsAlive(w) || Locked(w) || w->GetParent() != g.front()->GetParent())
        {
            SetStatus("Group requires unlocked siblings");
            return;
        }
    const int axis = mode == 3 ? 1 : 0;
    auto coord = [axis](Fvector2 v) { return axis ? v.y : v.x; };
    std::sort(g.begin(), g.end(), [&](auto a, auto b) { return coord(a->GetWndPos()) < coord(b->GetWndPos()); });
    Fvector2 anchor = g.front()->GetWndPos();
    float total = 0;
    for (auto w : g)
    {
        auto p = w->GetWndPos();
        anchor.y = ImMin(anchor.y, p.y);
        total += coord(w->GetWndSize());
    }
    float cursor = coord(g.front()->GetWndPos());
    float gap = (coord(g.back()->GetWndPos()) + coord(g.back()->GetWndSize()) - cursor - total) /
                float(ImMax(2, int(g.size())) - 1);
    for (auto w : g)
    {
        auto old = CaptureState(w);
        auto p = old.Pos;
        if (mode == 0)
        {
            p.x += l.delta[0];
            p.y += l.delta[1];
        }
        else if (mode == 1)
        {
            p.x = anchor.x + (p.x - anchor.x) * l.factor;
            p.y = anchor.y + (p.y - anchor.y) * l.factor;
            w->SetWndSize(Fvector2().set(old.Size.x * l.factor, old.Size.y * l.factor));
        }
        else
        {
            (axis ? p.y : p.x) = cursor;
            cursor += gap + coord(old.Size);
        }
        w->SetWndPos(p);
        PushUndo(w, old, "Group transform");
    }
}
void InspectLayout()
{
    auto &l = Lab();
    l.issues.clear();
    auto screen = ImGui::GetIO().DisplaySize;
    xr_map<CUIWindow *, xr_map<xr_string, CUIWindow *>> names;
    xr_map<CUIWindow *, xr_vector<CUIWindow *>> siblings;
    for (auto w : State().Drawn)
        if (IsAlive(w) && !IsServicePartHidden(w))
        {
            ImVec2 a, b;
            GetScaledRect(w, a, b);
            auto parent = w->GetParent();
            xr_string msg;
            if (!(b.x > a.x && b.y > a.y))
                msg += "Invalid size. ";
            if (a.x < 0 || a.y < 0 || b.x > screen.x || b.y > screen.y)
                msg += "Outside screen. ";
            if (parent)
            {
                ImVec2 x, y;
                GetScaledRect(parent, x, y);
                if (a.x < x.x - 0.5f || a.y < x.y - 0.5f || b.x > y.x + 0.5f || b.y > y.y + 0.5f)
                    msg += "Parent overflow. ";
            }
            for (auto peer : siblings[parent])
            {
                ImVec2 x, y;
                GetScaledRect(peer, x, y);
                if (x.x < b.x && x.y < b.y && y.x > a.x && y.y > a.y)
                {
                    msg += "Overlaps ";
                    msg += WindowLabel(peer);
                    msg += ". ";
                    break;
                }
            }
            siblings[parent].push_back(w);
            if (w->WindowName().size() && State().Sources.count(w))
            {
                auto &first = names[parent][w->WindowName().c_str()];
                if (first && first != w)
                    msg += "Repeated XML sibling name. ";
                first = w;
            }
            if (auto st = dynamic_cast<CUIStatic *>(w))
            {
                auto text = st->PeekText();
                if (text && *text && st->GetFont() && st->GetFont()->SizeOf_(text) > b.x - a.x)
                    msg += "Text wider than box (check wrapping). ";
                if (st->GetTextureRect().width() > 0 && (!st->GetShader() || !st->GetShader()->inited()))
                    msg += "Texture rect without shader. ";
            }
            auto repeated = l.destroyed.find(LayoutKey(w));
            if (repeated != l.destroyed.end() && repeated->second >= 3)
                msg += "Repeated destruction/recreation. ";
            if (!msg.empty())
                l.issues[w] = msg;
        }
}
#include "GuideCanvas.inl"
void DrawLayoutLab()
{
    auto &l = Lab();
    auto &s = State();
    if (!l.open)
    {
        l.trace = false;
        l.box = l.pick = false;
        return;
    }
    auto draw = ImGui::GetForegroundDrawList();
    const auto screen = ImGui::GetIO().DisplaySize;
    const auto color = IM_COL32(60, 220, 210, 210);
    for (auto w : l.group)
        if (IsAlive(w))
        {
            ImVec2 a, b;
            GetScaledRect(w, a, b);
            draw->AddRect(a, b, color, 0, 0, 2);
        }
    for (auto &row : l.watched)
        if (IsAlive(row.first))
        {
            auto p = row.first->GetWndPos();
            if (p.x != row.second.x || p.y != row.second.y)
            {
                if (s.DragWindow != row.first)
                    l.issues[row.first] = "Position changed since last frame (check scripts/animation).";
                row.second = p;
            }
        }
    ImGui::SetNextWindowSize({580, 550}, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(DevText("Layout tools"), &l.open))
    {
        ImGui::End();
        return;
    }
    auto w = IsAlive(s.Selected) ? s.Selected : nullptr;
    string_path file{};
    FS.update_path(file, "$app_data_root$", "ui_favorites.txt");
    if (!l.loaded)
    {
        l.loaded = true;
        std::ifstream in(file);
        std::string line;
        while (std::getline(in, line))
            l.favorites[line.c_str()] = true;
    }
    if (w)
    {
        ImGui::TextWrapped("%s", LayoutKey(w).c_str());
        if (ImGui::Button(DevText("Toggle group")))
            ToggleMember(w);
        ImGui::SameLine();
        if (ImGui::Button(Locked(w) ? DevText("Unlock") : DevText("Lock inspector + canvas")))
        {
            if (Locked(w))
                l.locks.erase(w);
            else
                l.locks[w] = true;
        }
        ImGui::SameLine();
        if (ImGui::Button(l.watched.count(w) ? DevText("Stop watch") : DevText("Watch position")))
        {
            if (l.watched.count(w))
                l.watched.erase(w);
            else
                l.watched[w] = w->GetWndPos();
        }
        auto key = LayoutKey(w);
        if (ImGui::Button(l.favorites.count(key) ? DevText("Unfavorite") : DevText("Favorite")))
        {
            if (l.favorites.count(key))
                l.favorites.erase(key);
            else
                l.favorites[key] = true;
            std::ofstream out(file);
            for (auto &f : l.favorites)
                out << f.first.c_str() << '\n';
            if (!out)
                SetStatus("Cannot save favorites");
        }
    }
    if (ImGui::CollapsingHeader(DevText("Favorites (drawn)")))
        for (auto item : s.Drawn)
            if (IsAlive(item) && l.favorites.count(LayoutKey(item)))
            {
                ImGui::PushID(item);
                if (ImGui::Selectable(LayoutKey(item).c_str()))
                {
                    s.Selected = item;
                    s.RevealSelected = true;
                }
                ImGui::PopID();
            }
    if (ImGui::CollapsingHeader(DevText("Group and distances"), ImGuiTreeNodeFlags_DefaultOpen))
    {
        ImGui::Text("Ctrl + click / drag box. %u selected. Transform siblings only.", unsigned(l.group.size()));
        if (ImGui::Button(DevText("Clear group")))
            l.group.clear();
        if (l.group.size() == 2 && IsAlive(l.group[0]) && IsAlive(l.group[1]))
        {
            ImVec2 a, b, c, d;
            GetScaledRect(l.group[0], a, b);
            GetScaledRect(l.group[1], c, d);
            ImGui::Text("Gaps px: X %.1f  Y %.1f (negative = overlap)", ImMax(a.x, c.x) - ImMin(b.x, d.x),
                        ImMax(a.y, c.y) - ImMin(b.y, d.y));
        }
        ImGui::InputFloat2(DevText("Offset"), l.delta);
        if (ImGui::Button(DevText("Move group")))
            TransformGroup(0);
        ImGui::SliderFloat(DevText("Factor"), &l.factor, 0.1f, 4.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        if (ImGui::Button(DevText("Scale group")))
            TransformGroup(1);
        ImGui::SameLine();
        if (ImGui::Button(DevText("Space X")))
            TransformGroup(2);
        ImGui::SameLine();
        if (ImGui::Button(DevText("Space Y")))
            TransformGroup(3);
    }
    if (ImGui::CollapsingHeader(DevText("Diagnostics and creation stack")))
    {
        ImGui::Checkbox(DevText("Capture future construction stacks"), &l.trace);
        if (w && l.stacks.count(w))
            for (auto addr : l.stacks[w])
            {
#ifdef _WIN32
                HMODULE module = nullptr;
                char path[MAX_PATH]{};
                if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                           GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                       reinterpret_cast<LPCSTR>(addr), &module) &&
                    GetModuleFileNameA(module, path, MAX_PATH) > 0)
                {
                    const char *name = strrchr(path, '\\');
                    name = name ? name + 1 : path;
                    ImGui::Text("%s + 0x%llX %s", name,
                                static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(addr) -
                                                                reinterpret_cast<uintptr_t>(module)),
                                DebuggerSearch::Contains(name, "lua") ? "[Lua bridge]" : "");
                    continue;
                }
#endif
                ImGui::Text("%p", addr);
            }
        if (ImGui::Button(DevText("Scan drawn layout")))
            InspectLayout();
        ImGui::SameLine();
        if (ImGui::Button(DevText("Clear diagnostics")))
        {
            l.issues.clear();
            l.destroyed.clear();
        }
        ImGui::TextDisabled("Potential issues only. Intentional overlap and wrapping are common.");
        for (auto &row : l.issues)
            if (IsAlive(row.first))
            {
                ImGui::PushID(row.first);
                if (ImGui::Selectable(WindowLabel(row.first).c_str()))
                {
                    s.Selected = row.first;
                    s.RevealSelected = true;
                }
                ImGui::TextWrapped("%s", row.second.c_str());
                ImGui::PopID();
            }
    }
    if (ImGui::CollapsingHeader(DevText("Compare layouts")))
    {
        for (int i = 0; i < 2; ++i)
        {
            if (ImGui::Button(i ? DevText("Capture B") : DevText("Capture A")))
            {
                auto &shot = l.shots[i];
                shot.clear();
                xr_map<xr_string, int> counts;
                for (auto item : s.Drawn)
                    if (IsAlive(item))
                    {
                        auto key = LayoutKey(item);
                        int n = ++counts[key];
                        key += "#";
                        key += std::to_string(n).c_str();
                        shot[key] = CaptureState(item);
                    }
            }
            ImGui::SameLine();
            ImGui::Text("%u widgets", unsigned(l.shots[i].size()));
        }
        for (auto &row : l.shots[0])
        {
            auto it = l.shots[1].find(row.first);
            if (it == l.shots[1].end())
                ImGui::Text("Removed %s", row.first.c_str());
            else if (!SameState(row.second, it->second))
                ImGui::Text("Changed %s: dx %.1f dy %.1f dw %.1f dh %.1f", row.first.c_str(),
                            it->second.Pos.x - row.second.Pos.x, it->second.Pos.y - row.second.Pos.y,
                            it->second.Size.x - row.second.Size.x, it->second.Size.y - row.second.Size.y);
        }
        for (auto &row : l.shots[1])
            if (!l.shots[0].count(row.first))
                ImGui::Text("Added %s", row.first.c_str());
    }
    if (ImGui::CollapsingHeader(DevText("Viewport / screen rulers")))
    {
        GuidePanel();
        ImGui::InputInt2(DevText("Resolution"), l.resolution);
        ImGui::TextDisabled("Wireframe projection only. Does not reload aspect-specific XML.");
        if (l.resolution[0] > 0 && l.resolution[1] > 0 && screen.x > 0 && screen.y > 0)
        {
            float scale = ImMin(ImGui::GetContentRegionAvail().x / l.resolution[0], 260.f / l.resolution[1]);
            ImVec2 origin = ImGui::GetCursorScreenPos(), size(l.resolution[0] * scale, l.resolution[1] * scale);
            auto dl = ImGui::GetWindowDrawList();
            dl->AddRect(origin, {origin.x + size.x, origin.y + size.y}, color);
            for (auto item : s.Drawn)
                if (IsAlive(item))
                {
                    ImVec2 a, b;
                    GetScaledRect(item, a, b);
                    dl->AddRect({origin.x + a.x * size.x / screen.x, origin.y + a.y * size.y / screen.y},
                                {origin.x + b.x * size.x / screen.x, origin.y + b.y * size.y / screen.y},
                                item == w ? color : IM_COL32(180, 180, 180, 90));
                }
            ImGui::Dummy(size);
        }
    }
    if (ImGui::CollapsingHeader(DevText("Palette and profiles")))
    {
        ImGui::SliderInt(DevText("Swatch"), &l.swatch, 0, 7, "%d", ImGuiSliderFlags_AlwaysClamp);
        auto p = l.palette[l.swatch];
        ImGui::ColorEdit4("RGBA", p);
        if (ImGui::Button(DevText("Pick next canvas pixel")))
            l.pick = true;
        if (auto st = dynamic_cast<CUIStatic *>(w); st && !Locked(w))
        {
            auto c = color_rgba(int(p[0] * 255), int(p[1] * 255), int(p[2] * 255), int(p[3] * 255));
            if (ImGui::Button(DevText("Apply tint")))
                st->SetTextureColor(c);
            ImGui::SameLine();
            if (ImGui::Button(DevText("Apply text color")))
                st->SetTextColor(c);
        }
        ImGui::SliderInt(DevText("Profile"), &l.profile, 1, 4, "%d", ImGuiSliderFlags_AlwaysClamp);
        string64 name{};
        xr_sprintf(name, "ui_layout_profile_%d.txt", l.profile);
        FS.update_path(file, "$app_data_root$", name);
        if (ImGui::Button(DevText("Save profile")))
        {
            std::ofstream out(file);
            out << s.ShowAllBounds << ' ' << s.ShowLabels << ' ' << s.SnapToGrid << ' ' << s.GridSize << ' ' << l.rulers
                << ' ' << l.guides << ' ' << l.guide.x << ' ' << l.guide.y;
            for (auto &slot : l.palette)
                for (float v : slot)
                    out << ' ' << v;
            Guides().save(out);
            SetStatus(out ? "Profile saved" : "Write failed");
        }
        ImGui::SameLine();
        if (ImGui::Button(DevText("Load profile")))
        {
            std::ifstream in(file);
            bool bounds, labels, snap, rulers, guides;
            float grid, values[8][4]{};
            ImVec2 xy;
            in >> bounds >> labels >> snap >> grid >> rulers >> guides >> xy.x >> xy.y;
            for (auto &slot : values)
                for (float &v : slot)
                    in >> v;
            if (in && grid > 0 && Guides().load(in,guides,xy))
            {
                s.ShowAllBounds = bounds;
                s.ShowLabels = labels;
                s.SnapToGrid = snap;
                s.GridSize = grid;
                l.rulers = rulers;
                l.guides = guides;
                l.guide = xy;
                for (int i = 0; i < 8; i++)
                    for (int j = 0; j < 4; j++)
                        l.palette[i][j] = ImClamp(values[i][j], 0.f, 1.f);
            }
            else
                SetStatus("Missing or invalid profile");
        }
    }
    ImGui::End();
}
