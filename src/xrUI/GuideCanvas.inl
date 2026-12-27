void SnapGuides(Fvector2 &pos, Fvector2 &size, const Fvector2 &rawPos, const Fvector2 &rawSize)
{
    auto &g = Guides();
    auto &s = State();
    if (!Lab().guides || !g.snap || ImGui::GetIO().KeyCtrl || g.lines.empty())
        return;
    Fvector2 absolute;
    s.DragWindow->GetAbsolutePos(absolute);
    auto local = s.DragWindow->GetWndPos();
    int h = s.DragHandle;
    const bool ratio = h && ImGui::GetIO().KeyShift && s.DragBefore.Size.x > 0 && s.DragBefore.Size.y > 0;
    auto p = ratio ? pos : rawPos;
    auto z = ratio ? size : rawSize;
    float scale[2] = {ui_core::get_current_zx(), ui_core::get_current_zy()};
    int side[2] = {h & HandleLeft ? -1 : h & HandleRight ? 1 : 0, h & HandleTop ? -1 : h & HandleBottom ? 1 : 0};
    float delta[2]{};
    for (int a = 0; a < 2; a++)
    {
        if ((h && !side[a]) || scale[a] <= 0)
            continue;
        float start = a ? absolute.y - local.y + p.y : absolute.x - local.x + p.x;
        delta[a] = GuideDelta(a, start * scale[a], (a ? z.y : z.x) * scale[a], side[a], scale[a]);
    }
    if (ratio && g.hit[0] >= 0 && g.hit[1] >= 0)
        g.hit[fabsf(delta[0] * scale[0]) <= fabsf(delta[1] * scale[1]) ? 1 : 0] = -1;
    for (int a = 0; a < 2; ++a)
        if (g.hit[a] >= 0)
        {
            auto &coord = a ? pos.y : pos.x;
            auto &extent = a ? size.y : size.x;
            coord = (a ? p.y : p.x) + (side[a] > 0 ? 0 : delta[a]);
            extent = (a ? z.y : z.x) + side[a] * delta[a];
            if (ratio)
            {
                float aspect = s.DragBefore.Size.x / s.DragBefore.Size.y;
                if (a)
                    size.x = size.y * aspect;
                else
                    size.y = size.x / aspect;
                if (side[0] < 0)
                    pos.x = s.DragBefore.Pos.x + s.DragBefore.Size.x - size.x;
                if (side[1] < 0)
                    pos.y = s.DragBefore.Pos.y + s.DragBefore.Size.y - size.y;
            }
        }
}
float RulerTop()
{
    return ImMax(ImGui::GetFrameHeight(), ImGui::GetMainViewport()->WorkPos.y);
}
bool GuideInput(ImVec2 m, bool over)
{
    auto &g = Guides();
    auto &l = Lab();
    auto &io = ImGui::GetIO();
    g.hover = -1;
    if (!io.WantTextInput && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
    {
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_R))
            l.rulers = !l.rulers;
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Semicolon))
            l.guides = !l.guides;
    }
    if (g.locked || (!l.guides && g.drag >= 0))
    {
        g.cancel();
        return false;
    }
    if (State().DragWindow || l.box || l.pick)
        return false;
    float top = RulerTop();
    if (g.drag < 0)
    {
        if (over || io.KeyCtrl || m.y < top)
            return false;
        int axis = l.rulers ? (m.x < 20 ? 0 : m.y < top + 20 ? 1 : -1) : -1;
        if (axis < 0 && l.guides)
        {
            float best = 4;
            for (int i = 0; i < int(g.lines.size()); i++)
            {
                float distance = fabsf(m[g.lines[i].axis] - g.lines[i].px);
                if (distance < best)
                {
                    best = distance;
                    g.hover = i;
                }
            }
        }
        if (axis < 0 && g.hover < 0)
            return false;
        if (axis < 0)
            axis = g.lines[g.hover].axis;
        ImGui::SetMouseCursor(axis ? ImGuiMouseCursor_ResizeNS : ImGuiMouseCursor_ResizeEW);
        if (!ImGui::IsMouseClicked(0))
            return false;
        g.fresh = g.hover < 0;
        if (g.fresh)
        {
            if (g.lines.size() >= 1024)
                return true;
            l.guides = true;
            g.drag = int(g.lines.size());
            g.lines.push_back({axis, m[axis]});
        }
        else
            g.drag = g.hover;
        g.original = g.lines[g.drag].px;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
    {
        g.cancel();
        return true;
    }
    auto &line = g.lines[g.drag];
    int a = line.axis;
    ImGui::SetMouseCursor(a ? ImGuiMouseCursor_ResizeNS : ImGuiMouseCursor_ResizeEW);
    line.px = roundf(m[a]);
    if (io.KeyShift)
        line.px = roundf(m[a] / 10) * 10;
    if (!ImGui::IsMouseDown(0))
    {
        if (m[a] < (l.rulers ? (a ? top + 20 : 20) : 0) || m[a] > io.DisplaySize[a])
            g.lines.erase(g.lines.begin() + g.drag);
        g.drag = g.hover = -1;
    }
    return true;
}
void GuideOverlay()
{
    auto &l = Lab();
    auto &g = Guides();
    auto dl = ImGui::GetForegroundDrawList();
    auto size = ImGui::GetIO().DisplaySize;
    float top = RulerTop();
    if (l.rulers)
    {
        dl->AddRectFilled({0, top}, {size.x, top + 20}, IM_COL32(29, 34, 41, 245));
        dl->AddRectFilled({0, top}, {20, size.y}, IM_COL32(29, 34, 41, 245));
        for (int a = 0; a < 2; a++)
            for (int i = 0; i < size[a]; i += 10)
            {
                float t = float(i), h = i % 50 ? 4.f : 9.f;
                if (t < (a ? top + 20 : 20))
                    continue;
                auto col = IM_COL32(193, 210, 220, 220);
                dl->AddLine(a ? ImVec2(20 - h, t) : ImVec2(t, top + 20 - h), a ? ImVec2(20, t) : ImVec2(t, top + 20),
                            col);
                if (i % 100 == 0)
                    dl->AddText(a ? ImVec2(1, t + 1) : ImVec2(t + 3, top), col, std::to_string(i).c_str());
            }
    }
    if (!l.guides)
        return;
    for (int i = 0; i < int(g.lines.size()); ++i)
    {
        auto line = g.lines[i];
        float t = line.px;
        bool active = i == g.drag || i == g.hover || i == g.hit[line.axis];
        auto col = active ? IM_COL32(255, 195, 53, 255) : IM_COL32(0, 227, 255, 190);
        dl->AddLine(line.axis ? ImVec2(0, t) : ImVec2(t, top), line.axis ? ImVec2(size.x, t) : ImVec2(t, size.y), col,
                    active ? 2.f : 1.f);
        if (i == g.drag)
            ImGui::SetTooltip("%s %.1f px", line.axis ? "Y" : "X", t);
    }
}
void GuidePanel()
{
    auto &g = Guides();
    auto &l = Lab();
    ImGui::Checkbox(DevText("Rulers (Ctrl+R)"), &l.rulers);
    ImGui::SameLine();
    ImGui::Checkbox(DevText("Guides (Ctrl+;)"), &l.guides);
    ImGui::Checkbox(DevText("Snap to guides"), &g.snap);
    ImGui::SameLine();
    ImGui::Checkbox(DevText("Lock guides"), &g.locked);
    ImGui::SliderFloat(DevText("Snap radius"), &g.radius, 1, 32, "%.0f px", ImGuiSliderFlags_AlwaysClamp);
    ImGui::TextWrapped("Drag from left/top ruler. Drop back to remove. Esc cancels. Shift rounds to 10 px. Hold Ctrl "
                       "during widget drag to bypass guides.");
    ImGui::BeginDisabled(g.locked || g.drag >= 0);
    ImGui::InputFloat(DevText("Position (px)"), &g.position, 1, 10);
    for (int a = 0; a < 2; a++)
    {
        if (a)
            ImGui::SameLine();
        if (ImGui::Button(a ? DevText("Add horizontal") : DevText("Add vertical")) && g.lines.size() < 1024 && std::isfinite(g.position))
        {
            g.lines.push_back({a, g.position});
            l.guides = true;
        }
    }
    if (ImGui::Button(DevText("Clear guides")))
        g.lines.clear();
    int remove = -1;
    if (ImGui::BeginChild("Guide list", {0, 135}, ImGuiChildFlags_Borders))
        for (int i = 0; i < int(g.lines.size()); i++)
        {
            auto &line = g.lines[i];
            ImGui::PushID(i);
            ImGui::SetNextItemWidth(170);
            ImGui::DragFloat(line.axis ? "Y" : "X", &line.px, 1, 0, 0, "%.1f px");
            ImGui::SameLine();
            if (ImGui::SmallButton(DevText("Remove")))
                remove = i;
            ImGui::PopID();
        }
    ImGui::EndChild();
    if (remove >= 0)
        g.lines.erase(g.lines.begin() + remove);
    ImGui::EndDisabled();
}
