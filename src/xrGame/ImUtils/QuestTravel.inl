struct Destination
{
    TextKey label, level;
    Fvector position{};
    u16 object = u16(-1);
    GameGraph::_GRAPH_ID graph = GameGraph::_GRAPH_ID(-1);
    u32 node = u32(-1);
    int kind = 0;
    bool npc = false, offline = false;
};
struct Travel
{
    std::vector<Destination> rows;
    char filter[128]{};
    int kind = 0, selected = -1;
    bool local = false, loaded = false;
} travel;

TextKey GraphLevel(GameGraph::_GRAPH_ID gid)
{
    auto &graph = ai().game_graph();
    if (gid >= graph.header().vertex_count())
        return {};
    return graph.header().level(graph.vertex(gid)->level_id()).name().c_str();
}
bool ResolveObject(Destination &d)
{
    auto se = ai().alife().objects().object(d.object, true);
    auto online = Level().Objects.net_Find(d.object);
    if (online && online->getDestroy())
        return false;
    if (!online && !se)
        return false;
    d.offline = !online;
    d.npc = se && (se->cast_human_abstract() || se->cast_trader_abstract());
    if (se)
    {
        d.graph = se->m_tGraphID;
        d.node = se->m_tNodeID;
        d.level = GraphLevel(d.graph);
        d.position = se->o_Position;
    }
    if (online)
    {
        d.level = Level().name().c_str();
        d.position = online->Position();
    }
    return !d.level.empty() && _valid(d.position);
}
void RefreshTravel()
{
    travel.rows.clear();
    travel.selected = -1;
    travel.loaded = true;
    auto &graph = ai().game_graph();
    for (auto &k : Level().MapManager().Locations())
    {
        auto loc = k.location;
        if (!loc)
            continue;
        Destination d;
        d.kind = 1;
        d.label = Bytes(k.spot_type);
        if (loc->IsUserDefined())
        {
            d.level = Bytes(loc->GetLevelName());
            d.position = loc->GetLastPosition();
            if (d.level.empty() || !_valid(d.position))
                continue;
        }
        else
        {
            d.object = k.object_id;
            if (d.object == Actor()->ID() || !ResolveObject(d))
                continue;
            if(auto obj=ai().alife().objects().object(d.object,true);obj && obj->name_replace())
                d.label+=" / "+TextKey(obj->name_replace());
        }
        travel.rows.push_back(d);
    }
    for (auto &entry : ai().alife().objects().objects())
    {
        auto se = entry.second;
        if (!se || entry.first == Actor()->ID())
            continue;
        Destination d;
        d.kind = se->cast_human_abstract() || se->cast_trader_abstract() ? 2 : se->cast_smart_zone() ? 3 : 4;
        if (d.kind == 4 && !se->cast_creature_abstract() && se->m_story_id == ALife::_STORY_ID(-1))
            continue;
        d.object = entry.first;
        if (!ResolveObject(d))
            continue;
        d.label = se->name_replace() ? se->name_replace() : "object";
        if (auto trader = se->cast_trader_abstract(); trader && !trader->m_character_name.empty())
            d.label = TextKey(ToUtf8(trader->m_character_name).c_str()) + " / " + d.label;
        if (auto creature = se->cast_creature_abstract(); creature && !creature->g_Alive())
            d.label += " [dead]";
        travel.rows.push_back(d);
    }
    for (u32 i = 0; i < graph.header().vertex_count(); ++i)
    {
        Destination d;
        d.kind = 5;
        d.graph = GameGraph::_GRAPH_ID(i);
        auto v = graph.vertex(d.graph);
        d.level = GraphLevel(d.graph);
        d.position = v->level_point();
        d.node = v->level_vertex_id();
        d.label = "Game graph #" + std::to_string(i);
        travel.rows.push_back(d);
    }
    for (auto &d : travel.rows)
    {
        if (d.object != u16(-1))
            d.label += " #" + std::to_string(d.object) + (d.offline ? " [offline]" : " [online]");
        d.label = d.level + " | " + d.label;
    }
    std::sort(travel.rows.begin(), travel.rows.end(), [](auto &a, auto &b) { return a.label < b.label; });
}
void GoToPoint(Destination d)
{
    if (!IsGameTypeSingle() || !Actor()->g_Alive() || Actor()->Holder() || Device.Paused())
        return;
    if (d.object != u16(-1))
    {
        auto oldLevel = d.level;
        if (!ResolveObject(d) || d.level != oldLevel)
        {
            SetStatus("Object moved to another level or disappeared. Refresh.", kTextWarningColor);
            return;
        }
    }
    if (!_valid(d.position))
        return;
    auto &graph = ai().game_graph();
    if (d.level == Level().name().c_str())
    {
        auto &nav = ai().level_graph();
        Fvector pos = d.position;
        if (d.npc)
            pos.x += 1.5f;
        if (!nav.valid_vertex_position(pos))
        {
            SetStatus("Outside level navigation bounds.", kTextWarningColor);
            return;
        }
        auto node = nav.vertex_id(pos);
        if (!nav.valid_vertex_id(node))
        {
            SetStatus("No valid navigation vertex.", kTextWarningColor);
            return;
        }
        auto landing = nav.vertex_position(node);
        if (landing.distance_to_sqr(pos) > 100.f)
        {
            SetStatus("No nearby navigation vertex.", kTextWarningColor);
            return;
        }
        Actor()->SetActorPosition(landing);
        SetStatus("Teleported to navigation point.", kTextSuccessColor);
        return;
    }
    if (d.node == u32(-1) || d.graph >= graph.header().vertex_count())
    {
        float best = flt_max;
        for (u32 i = 0; i < graph.header().vertex_count(); ++i)
        {
            auto gid = GameGraph::_GRAPH_ID(i);
            if (GraphLevel(gid) != d.level)
                continue;
            auto v = graph.vertex(gid);
            float dist = v->level_point().distance_to_sqr(d.position);
            if (dist < best)
            {
                best = dist;
                d.graph = gid;
            }
        }
        if (best == flt_max)
        {
            SetStatus("No graph point on level.", kTextWarningColor);
            return;
        }
        auto v = graph.vertex(d.graph);
        d.position = v->level_point();
        d.node = v->level_vertex_id();
    }
    if (d.node == u32(-1) || GraphLevel(d.graph) != d.level)
        return;
    jump_level(d.position, d.node, d.graph, Fvector().set(0, 0, 0));
}
void DrawTravel()
{
    if (ImGui::Button(DevText("Refresh destinations")) || !travel.loaded)
        RefreshTravel();
    ImGui::SameLine();
    ImGui::Checkbox(DevText("Current level only"), &travel.local);
    const char *types[] = {DevText("All"), DevText("Map markers"), DevText("NPC"), DevText("Smart terrains"), DevText("Creatures / story objects"), DevText("Game graph")};
    if (ImGui::Combo(DevText("Category"), &travel.kind, types, 6))
        travel.selected = -1;
    if (ImGui::InputTextWithHint(DevText("Search"), DevText("Name, ID or level"), travel.filter, sizeof(travel.filter)))
        travel.selected = -1;
    std::vector<int> matches;
    for (int i = 0; i < int(travel.rows.size()); ++i)
    {
        auto &d = travel.rows[i];
        if (travel.kind && d.kind != travel.kind)
            continue;
        if (travel.local && d.level != Level().name().c_str())
            continue;
        if (DebuggerSearch::Contains(d.label.c_str(), travel.filter))
            matches.push_back(i);
    }
    ImGui::Text("%u destinations. Refresh to see new objects.", unsigned(matches.size()));
    if (ImGui::BeginChild("##travelList", {0, std::max(120.f, ImGui::GetContentRegionAvail().y - 155)},
                          ImGuiChildFlags_Borders))
    {
        ImGuiListClipper clip;
        clip.Begin(int(matches.size()));
        while (clip.Step())
            for (int k = clip.DisplayStart; k < clip.DisplayEnd; ++k)
            {
                int i = matches[k];
                ImGui::PushID(i);
                if (ImGui::Selectable(travel.rows[i].label.c_str(), travel.selected == i))
                    travel.selected = i;
                ImGui::PopID();
            }
    }
    ImGui::EndChild();
    if (travel.selected < 0)
        return;
    auto &d = travel.rows[travel.selected];
    bool remote = d.level != Level().name().c_str();
    if (remote && travel.local)
    {
        travel.selected = -1;
        return;
    }
    ImGui::TextWrapped("%s / %s", types[d.kind], d.label.c_str());
    ImGui::Text("XYZ %.1f  %.1f  %.1f", d.position.x, d.position.y, d.position.z);
    ImGui::TextColored(kTextWarningColor, "%s",
                       remote ? "Changes level. Missing node: nearest graph point. Save first."
                              : "Nearest navigation point. Collision clearance is not guaranteed.");
    ImGui::BeginDisabled(!IsGameTypeSingle() || !Actor()->g_Alive() || Actor()->Holder() || Device.Paused());
    if (ImGui::Button(remote ? DevText("Confirm level change") : DevText("Confirm teleport")))
    {
        travel.selected = -1;
        GoToPoint(d);
    }
    ImGui::EndDisabled();
}
