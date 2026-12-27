struct NewWidget
{
    int kind = 0;
    float rect[4] = {8, 8, 180, 32};
    char name[64] = "new_widget", label[180] = "Label", filter[96]{};
    xr_string texture;
    const char *tag() const
    {
        return kind == 2 ? "auto_frameline" : kind == 3 ? "auto_framewindow" : "auto_static";
    }
    void append(tinyxml2::XMLElement *parent) const
    {
        auto doc = parent->GetDocument();
        auto child = doc->NewElement(tag());
        parent->InsertEndChild(child);
        const char *fields[] = {"x", "y", "width", "height"};
        for (int i = 0; i < 4; i++)
            child->SetAttribute(fields[i], rect[i]);
        auto add = [&](const char *tag, const char *value) {
            auto e = doc->NewElement(tag);
            e->SetText(value);
            child->InsertEndChild(e);
            return e;
        };
        add("window_name", name);
        if (kind == 1)
        {
            auto text = Platform::UTF8_to_CP1251(xr_string(label));
            auto e = add("text", text.c_str());
            e->SetAttribute("font", "ui_font_arial_14");
            e->SetAttribute("align", "l");
            e->SetAttribute("vert_align", "c");
        }
        else if (!texture.empty())
        {
            child->SetAttribute("stretch", 1);
            add("texture", texture.c_str());
        }
    }
};
bool CreateWidget(CUIWindow *parent, const NewWidget &spec, bool persist)
{
    tinyxml2::XMLDocument doc;
    TextureEdit edit;
    auto root = doc.NewElement("preview");
    doc.InsertEndChild(root);
    std::string file;
    if (persist)
    {
        doc.Clear();
        root = LoadWidgetSource(parent, edit, doc);
        if (!root)
        {
            SetStatus("Need a matching loose XML source without includes.");
            return false;
        }
        file = State().Sources.at(parent).XmlFile.c_str();
    }
    int index = 0;
    for (auto e = root->FirstChildElement(); e; e = e->NextSiblingElement())
    {
        if (!strcmp(e->Name(), spec.tag()))
            ++index;
        auto name = e->FirstChildElement("window_name");
        if (name && name->GetText() && !strcmp(name->GetText(), spec.name))
        {
            SetStatus("Duplicate name in source");
            return false;
        }
    }
    for (auto w : parent->GetChildWndList())
        if (w && w->WindowName().size() && !strcmp(w->WindowName().c_str(), spec.name))
        {
            SetStatus("Duplicate child name");
            return false;
        }
    spec.append(root);
    CUIXml xml;
    CopyTextSafe(xml.m_xml_file_name, sizeof(xml.m_xml_file_name), file.c_str());
    xml.SetLocalRoot(root);
    CUIWindow *child = nullptr;
    bool ok = false;
    if (spec.kind == 2)
    {
        auto w = new CUIFrameLineWnd();
        child = w;
        ok = CUIXmlInit::InitFrameLine(xml, spec.tag(), index, w, false);
    }
    else if (spec.kind == 3)
    {
        auto w = new CUIFrameWindow();
        child = w;
        ok = CUIXmlInit::InitFrameWindow(xml, spec.tag(), index, w, false);
    }
    else
    {
        auto w = new CUIStatic();
        child = w;
        ok = CUIXmlInit::InitStatic(xml, spec.tag(), index, w, false);
        if (!spec.texture.empty() && spec.kind == 0)
            ok = ok && w->GetShader()->inited();
    }
    xml.SetLocalRoot(nullptr);
    if (!ok)
    {
        xr_delete(child);
        SetStatus("Widget initialization failed");
        return false;
    }
    if (persist)
    {
        tinyxml2::XMLPrinter printer;
        doc.Print(&printer);
        edit.after = printer.CStr();
        tinyxml2::XMLDocument verify;
        if (verify.Parse(edit.after.c_str()) != tinyxml2::XML_SUCCESS ||
            !SaveTextureEdit(edit, "Added child widget. Backup"))
        {
            xr_delete(child);
            SetStatus("Could not save XML. No child attached.");
            return false;
        }
    }
    if(!persist)State().TemporaryChildren.insert(child);
    child->SetAutoDelete(true);
    parent->AttachChild(child);
    State().Selected = child;
    State().RevealSelected = true;
    SetStatus(persist ? "Created and saved. See History for backup." : "Created in memory only. Reload UI to discard.");
    return true;
}
void DrawNewWidget(CUIWindow *parent)
{
    if (!ImGui::CollapsingHeader(DevText("Create child element")))
        return;
    static NewWidget spec;
    ImGui::PushID("createChild");
    const char *kinds[] = {DevText("Static / image"), DevText("Text label"), DevText("Frame line"), DevText("Frame window")};
    if (ImGui::Combo(DevText("Type"), &spec.kind, kinds, 4))
    {
        spec.texture.clear();
        spec.filter[0] = 0;
    }
    ImGui::InputText(DevText("Child name"), spec.name, sizeof(spec.name));
    ImGui::InputFloat2(DevText("Local X / Y"), spec.rect);
    ImGui::InputFloat2(DevText("Width / height"), spec.rect + 2);
    if (spec.kind == 1)
        ImGui::InputText(DevText("Text / string ID"), spec.label, sizeof(spec.label));
    else
    {
        if (ImGui::BeginCombo(DevText("Texture"), spec.texture.empty() ? "Choose..." : spec.texture.c_str()))
        {
            ImGui::InputText(DevText("Filter"), spec.filter, sizeof(spec.filter));
            if (spec.kind == 0 && ImGui::Selectable("(empty)"))
                spec.texture.clear();
            auto type = spec.kind == 0   ? ETextureTarget::Static
                        : spec.kind == 2 ? ETextureTarget::FrameLine
                                         : ETextureTarget::FrameWindow;
            for (auto &n : GetTexturePickerNames(type))
                if (n.size() && DebuggerSearch::Contains(n.c_str(), spec.filter) && ImGui::Selectable(n.c_str()))
                    spec.texture = n.c_str();
            ImGui::EndCombo();
        }
    }
    bool ready = spec.name[0] && spec.rect[2] > 0 && spec.rect[3] > 0 && (spec.kind < 2 || !spec.texture.empty()) &&
                 (spec.kind != 1 || spec.label[0]);
    for (auto c : std::string(spec.name))
        if (!isalnum((unsigned char)c) && c != '_' && c != '-')
            ready = false;
    if (!ready)
        ImGui::TextDisabled("Use a unique ASCII name, positive size and required text or texture.");
    ImGui::BeginDisabled(!ready);
    if (ImGui::Button(DevText("Create in memory")))
        CreateWidget(parent, spec, false);
    ImGui::SameLine();
    if (ImGui::Button(DevText("Create in XML...")))
        ImGui::OpenPopup("Save child");
    if (ImGui::BeginPopupModal("Save child", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        auto it = State().Sources.find(parent);
        if (it != State().Sources.end() && it->second.XmlFile.size())
        {
            ImGui::Text("Add %s to %s\n%s", spec.name, it->second.XmlFile.c_str(), it->second.XmlNodePath.c_str());
            ImGui::TextUnformatted(DevText("Rewrites source XML for all instances. Adjacent .bak backup."));
            if (ImGui::Button(DevText("Create and save")))
            {
                CreateWidget(parent, spec, true);
                ImGui::CloseCurrentPopup();
            }
        }
        else
            ImGui::TextDisabled("This parent has no source XML.");
        if (ImGui::Button(DevText("Cancel")))
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::EndDisabled();
    ImGui::PopID();
}
