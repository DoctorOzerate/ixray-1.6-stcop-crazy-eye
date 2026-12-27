// Nested in CImGuiQuestEditor. Keep only IDs and value snapshots across frames.
using TextKey = std::string;
using Values = std::map<TextKey, TextKey>;
struct SourceFacts
{
    std::vector<TextKey> lines, grants, dialogs, rewards, conflicts;
    std::set<TextKey> inputs, outputs, items, edges;
};
struct QuestLab
{
    Values last, shots[2];
    std::map<TextKey, SourceFacts> facts;
    std::vector<std::pair<TextKey, TextKey>> files;
    size_t cursor = 0, failed = 0;
    std::set<TextKey> stars;
    std::vector<TextKey> events;
    std::map<TextKey, ALife::_TIME_ID> changed;
    TextKey focus, watchId;
    bool smokeStarted = false, pausedByLab = false, started = false, notify = true, pause = false, mark = false, armed = false;
    u16 armedId = u16(-1);
    TextKey armedTask;
    char watch[128]{}, filter[96]{};
    int hours = 24;
    ALife::_TIME_ID time = 0;
} lab;

static TextKey Bytes(const shared_str &v)
{
    return v.size() ? v.c_str() : "";
}
static bool IdChar(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}
static TextKey WordAt(const TextKey &line, size_t i)
{
    size_t j = i;
    while (j < line.size() && IdChar(line[j]))
        ++j;
    return line.substr(i, j - i);
}
static bool DirectGrant(const TextKey &line, const TextKey &id)
{
    for (size_t i = line.find("give_task"); i != TextKey::npos; i = line.find("give_task", i + 1))
    {
        if (i && IdChar(line[i - 1]))
            continue;
        auto open = line.find_first_not_of(" \t", i + 9);
        if (open == TextKey::npos || line[open] != '(')
            continue;
        auto start = line.find_first_not_of(" \t'\"", open + 1);
        if (start != TextKey::npos && WordAt(line, start) == id)
        {
            auto end = line.find_first_not_of(" \t'\"", start + id.size());
            if (end != TextKey::npos && (line[end] == ')' || line[end] == ',' || line[end] == ':'))
                return true;
        }
    }
    return false;
}
static void ReadConditions(SourceFacts &facts, const TextKey &line, const TextKey &ref)
{
    bool condition = false, effect = false;
    std::set<TextKey> positive, negative;
    for (size_t i = 0; i < line.size(); ++i)
    {
        char c = line[i];
        if (c == '{')
        {
            condition = true;
            positive.clear();
            negative.clear();
        }
        if (c == '}')
            condition = false;
        if (c == '%')
            effect = !effect;
        if (c != '+' && c != '-')
            continue;
        auto id = WordAt(line, i + 1);
        if (id.empty())
            continue;
        if (condition)
        {
            (c == '+' ? positive : negative).insert(id);
            if (c == '+')
                facts.inputs.insert(id);
            if (positive.count(id) && negative.count(id))
                facts.conflicts.push_back(ref);
        }
        else if (effect && c == '+')
            facts.outputs.insert(id);
    }
    for (const char *key : {"actor_has_item(", "actor_has_item_count(", "actor_has_item_slot(", "has_item("})
    {
        for (auto pos = line.find(key); pos != TextKey::npos; pos = line.find(key, pos + 1))
        {
            auto id = WordAt(line, pos + strlen(key));
            if (!id.empty())
                facts.items.insert(id);
        }
    }
}
void IndexStart(CGameTaskManager *tm)
{
    if (!TemplatesLoaded)
        ReloadTemplates();
    lab.facts.clear();
    lab.files.clear();
    lab.cursor = lab.failed = 0;
    for (auto &t : Templates)
        lab.facts[t.Id.c_str()];
    for (auto &k : tm->GetGameTasks())
        if (auto t = k.getGameTask())
            lab.facts[Bytes(t->m_ID)];
    auto list = [&](const char *path, const char *pattern) {
        FS_FileSet files;
        FS.file_list(files, path, FS_ListFiles, pattern);
        for (auto &file : files)
            lab.files.emplace_back(path, file.name.c_str());
    };
    list("$game_config$", "*.ltx");
    list("$game_config$", "*.xml");
    list("$game_scripts$", "*.script");
}
void IndexStep()
{
    if (lab.cursor >= lab.files.size())
        return;
    const double start = double(clock()) / CLOCKS_PER_SEC;
    for (int n = 0; n < 16 && lab.cursor < lab.files.size(); ++n)
    {
        auto &f = lab.files[lab.cursor++];
        auto reader = FS.r_open(f.first.c_str(), f.second.c_str());
        if (!reader)
        {
            ++lab.failed;
            continue;
        }
        TextKey data;
        if (reader->length() && reader->length() <= 8 * 1024 * 1024)
            data.assign(static_cast<const char *>(reader->pointer()), reader->length());
        else
            ++lab.failed;
        FS.r_close(reader);
        const bool ltx = f.second.find(".ltx") != TextKey::npos;
        const bool script = f.second.find(".script") != TextKey::npos;
        const bool dialog = f.second.find("dialog") != TextKey::npos;
        TextKey section;
        size_t number = 0;
        for (size_t pos = 0; pos < data.size();)
        {
            auto end = data.find('\n', pos);
            auto line = data.substr(pos, end - pos);
            pos = end == TextKey::npos ? data.size() : end + 1;
            ++number;
            if (ltx || script)
            {
                auto comment = line.find(ltx ? ";" : "--");
                if (comment != TextKey::npos)
                    line.resize(comment);
            }
            auto begin = line.find_first_not_of(" \t\r");
            if (begin == TextKey::npos || line.size() > 4096)
                continue;
            if (ltx && line[begin] == '[')
                section = WordAt(line, begin + 1);
            std::set<TextKey> hits;
            if (!section.empty() && lab.facts.count(section))
                hits.insert(section);
            for (size_t i = 0; i < line.size();)
            {
                if (!IdChar(line[i]))
                {
                    ++i;
                    continue;
                }
                auto word = WordAt(line, i);
                i += word.size();
                if (lab.facts.count(word))
                    hits.insert(word);
            }
            if (hits.empty())
                continue;
            auto ref = f.second + ":" + std::to_string(number) + "  " + ToUtf8(xr_string(line.c_str())).c_str();
            for (auto &id : hits)
            {
                auto &facts = lab.facts[id];
                if (facts.lines.size() < 500)
                    facts.lines.push_back(ref);
                bool grant = DirectGrant(line, id);
                if (grant)
                    facts.grants.push_back(ref);
                if (dialog)
                    facts.dialogs.push_back(ref);
                if (section == id || grant)
                {
                    if (grant || line.compare(begin, 8, "condlist") == 0 || line.compare(begin, 3, "on_") == 0)
                        ReadConditions(facts, line, ref);
                    if (line.find("reward_") != TextKey::npos || line.find("give_item(") != TextKey::npos)
                        facts.rewards.push_back(ref);
                }
            }
        }
        if (double(clock()) / CLOCKS_PER_SEC - start > 0.004)
            break;
    }
    if (lab.cursor == lab.files.size())
    {
        std::map<TextKey, std::set<TextKey>> users;
        for (auto &row : lab.facts)
            for (auto &input : row.second.inputs)
                users[input].insert(row.first);
        for (auto &row : lab.facts)
            for (auto &output : row.second.outputs)
                for (auto &id : users[output])
                    if (id != row.first)
                        row.second.edges.insert(id);
    }
}
bool Cyclic(const TextKey &id)
{
    std::set<TextKey> seen;
    std::vector<TextKey> pending{id};
    while (!pending.empty())
    {
        auto current = pending.back();
        pending.pop_back();
        if (!seen.insert(current).second)
            continue;
        for (auto &next : lab.facts.at(current).edges)
        {
            if (next == id)
                return true;
            pending.push_back(next);
        }
    }
    return false;
}
void ObserveTasks(CGameTaskManager *tm)
{
    auto now = Level().GetGameTime();
    if (now < lab.time)
    {
        lab.started = false;
        lab.pause = false;
        lab.last.clear();
        lab.shots[0].clear();
        lab.shots[1].clear();
        lab.changed.clear();
        lab.events.clear();
        lab.armed = false;
    }
    lab.time = now;
    Values current;
    for (auto &key : tm->GetGameTasks())
        if (auto t = key.getGameTask())
        {
            auto id = Bytes(t->m_ID);
            TextKey state = TaskStateName(t->GetTaskState());
            for (u16 i = 0; i < t->GetObjectivesCount(); ++i)
                state += " / " + TextKey(TaskStateName(t->Objective(i).GetTaskState()));
            current[id] = state;
        }
    auto change = [&](const TextKey &id, const TextKey &before, const TextKey &after) {
        lab.changed[id] = now;
        if (!lab.started)
            return;
        auto msg = TextKey(GameTimeText(now).c_str()) + " " + id + ": " + before + " -> " + after;
        if (lab.events.size() >= 512)
            lab.events.erase(lab.events.begin());
        lab.events.push_back(msg);
        if (lab.notify)
            SetStatus(msg.c_str(), kTextAccentColor);
        if (lab.pause && id == lab.watchId && IsGameTypeSingle() && !Device.Paused())
        {
            lab.pause = false;
            Device.Pause(true, true, true, "Quest debugger breakpoint");
            lab.pausedByLab = Device.Paused();
        }
    };
    for (auto &row : current)
    {
        auto it = lab.last.find(row.first);
        if (!lab.started || it == lab.last.end() || it->second != row.second)
            change(row.first, it == lab.last.end() ? "absent" : it->second, row.second);
    }
    for (auto &row : lab.last)
        if (!current.count(row.first))
            change(row.first, row.second, "removed");
    lab.last.swap(current);
    lab.started = true;
}
void DrawWatch()
{
    ImGui::InputTextWithHint(DevText("Lua watch"), "global.table.key (raw read only)", lab.watch, sizeof(lab.watch));
    auto L = ai().script_engine().lua();
    if (!L || !lab.watch[0] || !lua_checkstack(L, 4))
        return;
    const int top = lua_gettop(L);
    lua_pushvalue(L, LUA_GLOBALSINDEX);
    TextKey path = lab.watch;
    size_t pos = 0;
    while (pos < path.size())
    {
        auto dot = path.find('.', pos);
        auto part = path.substr(pos, dot - pos);
        if (!lua_istable(L, -1))
        {
            lua_pushnil(L);
            break;
        }
        lua_pushlstring(L, part.data(), part.size());
        lua_rawget(L, -2);
        lua_remove(L, -2);
        if (dot == TextKey::npos)
            break;
        pos = dot + 1;
    }
    if (lua_isboolean(L, -1))
        ImGui::TextUnformatted(lua_toboolean(L, -1) ? "true" : "false");
    else if (lua_isstring(L, -1))
        ImGui::TextWrapped("%s", ToUtf8(xr_string(lua_tostring(L, -1))).c_str());
    else
        ImGui::TextUnformatted(lua_typename(L, lua_type(L, -1)));
    lua_settop(L, top);
}
void DrawWorldTarget(CGameTask *t)
{
    if (!t || SelectedObjective >= t->GetObjectivesCount())
        return;
    auto id = t->Objective(SelectedObjective).m_map_object_id;
    if (id == u16(-1))
    {
        ImGui::TextDisabled(DevText("No object for this objective."));
        return;
    }
    auto server = ai().alife().objects().object(id, true);
    auto obj = Level().Objects.net_Find(id);
    ImGui::Text("Object %u: %s", unsigned(id), obj ? "online" : server ? "offline" : "not registered");
    if (server)
    {
        if (auto name = server->name_replace())
            ImGui::TextUnformatted(name);
        if (auto creature = server->cast_creature_abstract())
            ImGui::Text("ALife creature: %s", creature->g_Alive() ? "alive" : "dead");
    }
    if (!obj || obj->getDestroy())
        return;
    ImGui::Checkbox(DevText("Mark online target"), &lab.mark);
    if (lab.mark)
    {
        Fvector4 clip;
        Device.mFullTransform.transform(clip, obj->Position());
        if (clip.w > 0.001f && clip.z > 0)
        {
            auto sz = ImGui::GetIO().DisplaySize;
            ImVec2 p((1 + clip.x / clip.w) * sz.x * 0.5f, (1 - clip.y / clip.w) * sz.y * 0.5f);
            auto dl = ImGui::GetForegroundDrawList();
            dl->AddCircle(p, 18, IM_COL32(255, 215, 70, 255), 24, 3);
            dl->AddText({p.x + 19, p.y}, IM_COL32(255, 215, 70, 255), t->m_ID.c_str());
        }
    }
    if (!IsGameTypeSingle() || !Actor()->g_Alive() || Actor()->Holder() || obj == Actor())
        return;
    if (ImGui::Button(DevText("Teleport near target...")))
    {
        lab.armed = true;
        lab.armedId = id;
        lab.armedTask = Bytes(t->m_ID);
    }
    if (lab.armed && lab.armedId == id && lab.armedTask == Bytes(t->m_ID))
    {
        ImGui::TextColored(kTextWarningColor, "Moves actor 1.5 m beside target. No collision or ground check.");
        if (ImGui::Button(DevText("Confirm teleport")))
        {
            auto p = obj->Position();
            p.x += 1.5f;
            lab.armed = false;
            Actor()->SetActorPosition(p);
        }
        ImGui::SameLine();
        if (ImGui::Button(DevText("Cancel teleport")))
            lab.armed = false;
    }
}
void DrawTaskTools(CGameTaskManager *tm)
{
    auto t = SelectedTask();
    if (!t || lab.armedTask != Bytes(t->m_ID) || SelectedObjective >= t->GetObjectivesCount() ||
        t->Objective(SelectedObjective).m_map_object_id != lab.armedId)
        lab.armed = false;
    if (t)
    {
        auto id = Bytes(t->m_ID);
        ImGui::Text("Selected in Tasks: %s / objective %u", id.c_str(), unsigned(SelectedObjective));
        if (ImGui::Button(lab.stars.count(id) ? DevText("Remove favorite") : DevText("Favorite task")))
        {
            if (lab.stars.count(id))
                lab.stars.erase(id);
            else
                lab.stars.insert(id);
        }
        ImGui::SameLine();
        if (ImGui::Button(DevText("Find sources")))
        {
            lab.focus = id;
            if (lab.facts.empty() || !lab.facts.count(id))
                IndexStart(tm);
        }
        ImGui::SameLine();
        if (ImGui::Button(DevText("Break on next change")))
        {
            lab.watchId = id;
            lab.pause = true;
        }
        if (ImGui::CollapsingHeader(DevText("World target")))
            DrawWorldTarget(t);
    }
    else
        ImGui::TextDisabled("Select a task and objective in Tasks first.");
    if (lab.pause)
    {
        ImGui::Text("Breakpoint: %s", lab.watchId.c_str());
        ImGui::SameLine();
        if (ImGui::Button(DevText("Disarm")))
            lab.pause = false;
    }
    if (!Device.Paused())
        lab.pausedByLab = false;
    if (lab.pausedByLab && Device.Paused() && ImGui::Button(DevText("Resume game")))
        Device.Pause(false, true, true, "Quest debugger resume");
    ImGui::Checkbox(DevText("Notify on task or objective changes"), &lab.notify);
    ImGui::TextDisabled("Observation runs while Quest Debugger is open. Session data resets on reload.");
    if (ImGui::CollapsingHeader(DevText("Favorites")))
        for (auto &id : lab.stars)
            if (ImGui::Selectable(id.c_str()))
            {
                SelectedTaskId = id.c_str();
                SelectedObjective = ROOT_TASK_OBJECTIVE;
                lab.focus = id;
                lab.armed = false;
            }
    if (ImGui::CollapsingHeader(DevText("Task graph and timeline")))
    {
        if (t)
        {
            auto dl = ImGui::GetWindowDrawList();
            auto origin = ImGui::GetCursorScreenPos();
            float h = ImGui::GetTextLineHeightWithSpacing() + 8;
            for (u16 i = 0; i < t->GetObjectivesCount(); ++i)
            {
                auto &obj = t->Objective(i);
                float y = origin.y + h * i;
                if (i)
                {
                    dl->AddLine({origin.x + 8, origin.y + h / 2}, {origin.x + 8, y + h / 2}, IM_COL32_WHITE);
                    dl->AddLine({origin.x + 8, y + h / 2}, {origin.x + 36, y + h / 2}, IM_COL32_WHITE);
                }
                ImGui::SetCursorScreenPos({origin.x + (i ? 38.f : 0.f), y});
                ImGui::PushID(int(i));
                ImGui::PushStyleColor(ImGuiCol_Text, TaskStateColor(obj.GetTaskState()));
                auto label = std::to_string(i) + " " + TaskStateName(obj.GetTaskState()) + " " +
                             (i ? Localize(obj.m_Description).c_str() : t->m_ID.c_str());
                if (ImGui::Selectable(label.c_str(), SelectedObjective == i, 0, {0, h - 4}))
                    SelectedObjective = i;
                ImGui::PopStyleColor();
                ImGui::PopID();
            }
            ImGui::SetCursorScreenPos({origin.x, origin.y + t->GetObjectivesCount() * h});
            ImGui::Dummy({1, 1});
        }
        std::multimap<ALife::_TIME_ID, TextKey> events;
        for (auto &k : tm->GetGameTasks())
            if (auto item = k.getGameTask())
            {
                events.emplace(item->m_ReceiveTime, "Received " + Bytes(item->m_ID));
                if (item->m_FinishTime)
                    events.emplace(item->m_FinishTime, "Finished " + Bytes(item->m_ID));
            }
        for (auto &row : events)
            ImGui::Text("%s  %s", GameTimeText(row.first).c_str(), row.second.c_str());
    }
    if (ImGui::CollapsingHeader(DevText("Events, snapshots and stalled tasks")))
    {
        DrawWatch();
        if (ImGui::Button(DevText("Capture A")))
            lab.shots[0] = lab.last;
        ImGui::SameLine();
        if (ImGui::Button(DevText("Capture B")))
            lab.shots[1] = lab.last;
        ImGui::Text("A: %u tasks, B: %u tasks", unsigned(lab.shots[0].size()), unsigned(lab.shots[1].size()));
        for (auto &row : lab.shots[0])
        {
            auto it = lab.shots[1].find(row.first);
            if (it == lab.shots[1].end())
                ImGui::Text("Removed %s", row.first.c_str());
            else if (it->second != row.second)
                ImGui::TextWrapped("%s: %s -> %s", row.first.c_str(), row.second.c_str(), it->second.c_str());
        }
        for (auto &row : lab.shots[1])
            if (!lab.shots[0].count(row.first))
                ImGui::Text("New %s", row.first.c_str());
        ImGui::SliderInt(DevText("Unchanged game hours"), &lab.hours, 1, 168);
        for (auto &k : tm->GetGameTasks())
            if (auto item = k.getGameTask(); item && item->GetTaskState() == eTaskStateInProgress)
            {
                auto id = Bytes(item->m_ID);
                if (lab.time >= lab.changed[id] + 3600000ULL * lab.hours)
                    ImGui::TextColored(kTextWarningColor, "Check stalled task: %s", id.c_str());
            }
        if (ImGui::Button(DevText("Clear events")))
            lab.events.clear();
        for (auto i = lab.events.rbegin(); i != lab.events.rend(); ++i)
            ImGui::TextWrapped("%s", i->c_str());
    }
    ImGui::SeparatorText(DevText("Source analysis"));
    if (lab.cursor < lab.files.size() && ImGui::Button(DevText("Cancel indexing")))
    {
        lab.files.clear();
        lab.facts.clear();
        lab.cursor = lab.failed = 0;
    }
    if (ImGui::Button(DevText("Index configs and scripts")))
        IndexStart(tm);
    ImGui::SameLine();
    ImGui::Text("%u / %u files, %u skipped", unsigned(lab.cursor), unsigned(lab.files.size()), unsigned(lab.failed));
    ImGui::TextWrapped("Static hints only. Dynamic Lua, alternate branches and indirect grants can change results. "
                       "Lines over 4096 bytes and files over 8 MiB are skipped.");
    if (lab.facts.empty())
        return;
    if (ImGui::CollapsingHeader(DevText("Check missing translations")))
    {
        for (auto &entry : Templates)
            for (const auto *key : {&entry.Title, &entry.Description})
            {
                if (key->empty() || WordAt(key->c_str(), 0) != key->c_str())
                    continue;
                auto value = Localize(shared_str(key->c_str()));
                if (value.empty() || value == *key)
                    ImGui::Text("%s: %s", entry.Id.c_str(), key->c_str());
            }
    }
    if (lab.cursor == lab.files.size() && ImGui::CollapsingHeader(DevText("Potentially unreachable / dependency cycles")))
    {
        for (auto &row : lab.facts)
        {
            auto &f = row.second;
            if (f.grants.empty() && !lab.last.count(row.first))
                ImGui::Text("No direct grant found: %s", row.first.c_str());
            if (Cyclic(row.first))
                ImGui::TextColored(kTextWarningColor, "Candidate cycle: %s", row.first.c_str());
        }
    }
    ImGui::InputText(DevText("Find ID"), lab.filter, sizeof(lab.filter));
    if (ImGui::BeginChild("##questIndex", {0, 105}, ImGuiChildFlags_Borders))
        for (auto &row : lab.facts)
            if (DebuggerSearch::Contains(row.first.c_str(), lab.filter))
                if (ImGui::Selectable(row.first.c_str(), lab.focus == row.first))
                    lab.focus = row.first;
    ImGui::EndChild();
    if (!lab.facts.count(lab.focus))
        return;
    auto &facts = lab.facts.at(lab.focus);
    ImGui::SeparatorText(lab.focus.c_str());
    if (ImGui::CollapsingHeader(DevText("Dependency graph (shared info effects -> requirements)"),
                                ImGuiTreeNodeFlags_DefaultOpen))
    {
        auto edge = [&](const TextKey &left, const TextKey &right) {
            ImGui::TextUnformatted(left.c_str());
            ImGui::SameLine();
            ImGui::TextColored(kTextAccentColor, " ---> ");
            ImGui::SameLine();
            ImGui::TextUnformatted(right.c_str());
        };
        for (auto &row : lab.facts)
            if (row.second.edges.count(lab.focus))
                edge(row.first, lab.focus);
        for (auto &id : facts.edges)
            edge(lab.focus, id);
        for (auto &id : facts.inputs)
            ImGui::Text("Referenced condition: +%s", id.c_str());
    }
    if (ImGui::CollapsingHeader(DevText("Item references / backpack and belt")))
    {
        if (facts.items.empty())
            ImGui::TextDisabled(DevText("No literal item checks found."));
        for (auto &id : facts.items)
            ImGui::Text("%s: %s", id.c_str(), Actor()->inventory().GetAny(id.c_str()) ? "present" : "absent");
    }
    auto lines = [](const char *title, const std::vector<TextKey> &rows) {
        ImGui::PushID(title);
        if (ImGui::CollapsingHeader(title))
        {
            if (rows.empty())
                ImGui::TextDisabled(DevText("No matches."));
            for (auto &line : rows)
                ImGui::TextWrapped("%s", line.c_str());
        }
        ImGui::PopID();
    };
    lines("Grant sites / conditions", facts.grants);
    lines("Dialog references", facts.dialogs);
    lines("Reward declarations", facts.rewards);
    lines("Contradictory +info and -info in one clause", facts.conflicts);
    lines("Source references (first 500)", facts.lines);
}
