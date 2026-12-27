// Structural edits are limited to children owned by InitAutoStaticGroup.
bool AutoTag(const char *tag)
{
    return tag && (!strcmp(tag, "auto_static") || !strcmp(tag, "auto_framewindow") || !strcmp(tag, "auto_frameline"));
}
bool EditableChild(CUIWindow *w)
{
    if (!IsAlive(w) || !w->IsAutoDelete() || !IsAlive(w->GetParent()))
        return false;
    auto &children = w->GetParent()->GetChildWndList();
    return std::find(children.begin(), children.end(), w) != children.end();
}
void ShiftSources(const SWidgetSource &removed)
{
    auto path = std::string(removed.XmlNodePath.c_str());
    auto open = path.rfind('[');
    if (open == std::string::npos)
        return;
    auto prefix = path.substr(0, open + 1);
    int index = atoi(path.c_str() + open + 1);
    for (auto &row : State().Sources)
    {
        auto &src = row.second;
        if (src.XmlFile != removed.XmlFile)
            continue;
        std::string p = src.XmlNodePath.c_str();
        if (p.compare(0, prefix.size(), prefix))
            continue;
        auto end = p.find(']', prefix.size());
        if (end == std::string::npos)
            continue;
        int n = atoi(p.c_str() + prefix.size());
        if (n == index)
            src.XmlNodePath.clear();
        else if (n > index)
            src.XmlNodePath = (prefix + std::to_string(n - 1) + p.substr(end)).c_str();
    }
}
bool EditChild(CUIWindow *w, const TextureEdit &preview, bool duplicate, const char *name, float dx, float dy)
{
    if (!EditableChild(w) || Locked(w) || Locked(w->GetParent()))
        return false;
    auto parent = w->GetParent();
    TextureEdit edit;
    tinyxml2::XMLDocument doc;
    auto node = LoadWidgetSource(w, edit, doc);
    if (!node || edit.original != preview.original || edit.description != preview.description ||
        !AutoTag(node->Name()) || !node->Parent()->ToElement())
        return false;
    auto root = node->Parent()->ToElement();
    auto src = State().Sources.at(w);
    CUIWindow *child = nullptr;
    if (duplicate)
    {
        if (!name || !*name)
            return false;
        for (auto c : std::string(name))
            if (!isalnum((unsigned char)c) && c != '_' && c != '-')
                return false;
        int index = 0;
        for (auto sibling = root->FirstChildElement(); sibling; sibling = sibling->NextSiblingElement())
        {
            if (!strcmp(sibling->Name(), node->Name()))
                ++index;
            auto id = sibling->FirstChildElement("window_name");
            if (id && id->GetText() && !strcmp(id->GetText(), name))
                return false;
        }
        for (auto item : parent->GetChildWndList())
            if (item && item->WindowName().size() && !strcmp(item->WindowName().c_str(), name))
                return false;
        auto copy = node->DeepClone(&doc)->ToElement();
        root->InsertEndChild(copy);
        auto id = copy->FirstChildElement("window_name");
        if (!id)
        {
            id = doc.NewElement("window_name");
            copy->InsertEndChild(id);
        }
        id->SetText(name);
        copy->SetAttribute("x", src.XmlX + dx);
        copy->SetAttribute("y", src.XmlY + dy);
        CUIXml xml;
        CopyTextSafe(xml.m_xml_file_name, sizeof(xml.m_xml_file_name), src.XmlFile.c_str());
        xml.SetLocalRoot(root);
        bool ok = false;
        if (!strcmp(copy->Name(), "auto_static"))
        {
            auto item = new CUIStatic();
            child = item;
            ok = CUIXmlInit::InitStatic(xml, copy->Name(), index, item, false);
        }
        else if (!strcmp(copy->Name(), "auto_frameline"))
        {
            auto item = new CUIFrameLineWnd();
            child = item;
            ok = CUIXmlInit::InitFrameLine(xml, copy->Name(), index, item, false);
        }
        else
        {
            auto item = new CUIFrameWindow();
            child = item;
            ok = CUIXmlInit::InitFrameWindow(xml, copy->Name(), index, item, false);
        }
        xml.SetLocalRoot(nullptr);
        if (!ok)
        {
            xr_delete(child);
            return false;
        }
    }
    else
        root->DeleteChild(node);
    tinyxml2::XMLPrinter printer;
    doc.Print(&printer);
    edit.after = printer.CStr();
    tinyxml2::XMLDocument verify;
    if (verify.Parse(edit.after.c_str()) != tinyxml2::XML_SUCCESS ||
        !SaveTextureEdit(edit, duplicate ? "Duplicated widget. Backup" : "Deleted widget. Backup"))
    {
        if (child)
            xr_delete(child);
        return false;
    }
    if (child)
    {
        child->SetAutoDelete(true);
        parent->AttachChild(child);
        State().Selected = child;
    }
    else
    {
        ShiftSources(src);
        State().Selected = parent;
        parent->DetachChild(w);
    }
    State().RevealSelected = true;
    return true;
}
void DrawChildActions(CUIWindow *w)
{
    auto &s = State();
    if (!EditableChild(w))
        return;
    if (s.TemporaryChildren.count(w))
    {
        if (ImGui::Button(DevText("Delete temporary child")))
            s.PendingDetach = w;
        return;
    }
    auto it = s.Sources.find(w);
    if (it == s.Sources.end() || !it->second.XmlFile.size() || it->second.XmlNodePath.empty())
        return;
    if (!AutoTag(it->second.XmlPath.c_str()))
    {
        ImGui::TextDisabled("Structural edits require auto_static, auto_frameline or auto_framewindow.");
        return;
    }
    static TextureEdit preview;
    static char name[96]{};
    static float offset[2]{10, 10};
    static bool duplicate = false;
    bool add = ImGui::Button(DevText("Duplicate in XML..."));
    ImGui::SameLine();
    bool del = ImGui::Button(DevText("Delete from XML..."));
    if (add || del)
    {
        tinyxml2::XMLDocument doc;
        if (!LoadWidgetSource(w, preview, doc))
        {
            SetStatus("No matching editable source XML");
            return;
        }
        duplicate = add;
        xr_sprintf(name, "copy_%u", s.FrameCounter);
        ImGui::OpenPopup("Edit XML child");
    }
    if (ImGui::BeginPopupModal("Edit XML child", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextUnformatted(preview.description.c_str());
        ImGui::TextUnformatted(DevText("Changes every instance of this XML template. Backup next to source."));
        if (duplicate)
        {
            ImGui::TextUnformatted(DevText("Copies saved XML with all descendants."));
            ImGui::InputText(DevText("Unique name"), name, sizeof(name));
            ImGui::InputFloat2(DevText("Offset X / Y"), offset);
        }
        else
            ImGui::TextColored({1, 0.5f, 0.3f, 1}, DevText("Delete this element and its entire subtree?"));
        if (ImGui::Button(duplicate ? DevText("Duplicate and save") : DevText("Delete subtree and save")))
        {
            if (EditChild(w, preview, duplicate, name, offset[0], offset[1]))
                SetStatus(duplicate ? "Duplicate saved. Backup in History." : "Deleted and saved. Backup in History.");
            else
                SetStatus("Not saved: check name, locks and source changes.");
            preview = {};
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(DevText("Cancel")))
        {
            preview = {};
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}
