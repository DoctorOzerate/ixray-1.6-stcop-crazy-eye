// Remove direct bindings only; nested widgets and shared atlas files are untouched.
bool StripTexture(tinyxml2::XMLElement *node, bool line)
{
    bool found = false;
    for (const char *tag : {"texture", "svg"})
    {
        if (auto child = node->FirstChildElement(tag))
            if (child->NextSiblingElement(tag) || child->FirstChildElement())
                return false;
    }
    for (const char *tag : {"texture", "svg"})
        if (auto child = node->FirstChildElement(tag))
        {
            node->DeleteChild(child);
            found = true;
        }
    if (node->Attribute("svg"))
    {
        node->DeleteAttribute("svg");
        found = true;
    }
    if (found && line)
        node->SetAttribute("texture_removed", 1);
    return found;
}

struct TextureEdit
{
    std::string file, original, after, description;
};
tinyxml2::XMLElement *LoadWidgetSource(CUIWindow *w, TextureEdit &edit, tinyxml2::XMLDocument &doc)
{
    edit = {};
    auto it = State().Sources.find(w);
    if (it == State().Sources.end())
        return nullptr;
    const auto &src = it->second;
    if (!src.XmlFile.size() || src.XmlNodePath.empty())
        return nullptr;
    string_path path{};
    FS.update_path(path, _game_config_, src.XmlFile.c_str());
    auto fd = FS.exist(path);
    if (!fd || fd->vfs != u32(-1))
        return nullptr;
    edit.file = fd->wrap ? fd->wrap : fd->name;
    if (std::filesystem::path(edit.file).extension() != ".xml")
        return nullptr;
    std::ifstream in(edit.file, std::ios::binary);
    if (!in)
        return nullptr;
    edit.original.assign(std::istreambuf_iterator<char>(in), {});
    if (in.bad() || edit.original.find("#include") != std::string::npos)
        return nullptr;

    if (doc.Parse(edit.original.data(), edit.original.size()) != tinyxml2::XML_SUCCESS)
        return nullptr;
    auto node = FindXmlNodeByPath(doc, src.XmlNodePath);
    if (!XmlGeometryMatches(node, src))
        return nullptr;
    edit.description = edit.file + "\n" + src.XmlNodePath.c_str();
    return node;
}
bool PrepareTextureEdit(CUIWindow *w, TextureEdit &edit)
{
    tinyxml2::XMLDocument doc;
    auto node = LoadWidgetSource(w, edit, doc);
    if (!node)
        return false;
    auto &src = State().Sources.at(w);
    for (const char *tag : {"texture", "svg"})
        if (auto child = node->FirstChildElement(tag); child && child->GetText())
            edit.description += "\n" + std::string(tag) + " = " + child->GetText();
    if (auto svg = node->Attribute("svg"))
        edit.description += "\nsvg = " + std::string(svg);
    if (!StripTexture(node, dynamic_cast<CUIFrameLineWnd *>(w) != nullptr))
        return false;
    tinyxml2::XMLPrinter printer;
    doc.Print(&printer);
    edit.after = printer.CStr();
    tinyxml2::XMLDocument verify;
    if (verify.Parse(edit.after.data(), edit.after.size()) != tinyxml2::XML_SUCCESS)
        return false;
    auto clean = FindXmlNodeByPath(verify, src.XmlNodePath);
    return XmlGeometryMatches(clean, src) && !clean->FirstChildElement("texture") && !clean->FirstChildElement("svg") &&
           !clean->Attribute("svg");
}
bool SaveTextureEdit(const TextureEdit &edit, const char *note = "Removed texture from XML. Backup")
{
#ifdef _WIN32
    static unsigned serial=0;
    auto suffix =
        std::string(".uidbg.") + std::to_string(GetCurrentProcessId()) + "." + std::to_string(GetTickCount64())+"."+std::to_string(++serial);
    auto backup = edit.file + suffix + ".bak", tmp = edit.file + suffix + ".tmp";
    if (!CopyFileA(edit.file.c_str(), backup.c_str(), TRUE))
        return false;
    std::ifstream saved(backup, std::ios::binary);
    std::string bytes(std::istreambuf_iterator<char>(saved), {});
    if (bytes != edit.original)
        return false;
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    out.write(edit.after.data(), edit.after.size());
    out.close();
    if (!out || !MoveFileExA(tmp.c_str(), edit.file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    {
        DeleteFileA(tmp.c_str());
        return false;
    }
    RecordHistoryNote(note, backup.c_str());
    return true;
#else
    return false;
#endif
}
void DrawTextureRemoval(CUIWindow *w)
{
    auto st = dynamic_cast<CUIStatic *>(w);
    auto frame = dynamic_cast<CUIFrameWindow *>(w);
    auto line = dynamic_cast<CUIFrameLineWnd *>(w);
    if (!st && !frame && !line)
        return;
    auto detach = [&]() {
        if (st)
            st->RemoveTextureBinding();
        else if (frame)
            frame->RemoveTextureBinding();
        else
            line->RemoveTextureBinding();
        auto &s = State();
        s.HiddenTextures.erase(w);
        if (s.PinnedColorWindow == w)
            s.PinnedColorWindow = nullptr;
    };
    if (ImGui::Button(DevText("Remove texture now")))
    {
        detach();
        SetStatus("Texture detached from instance. Reload UI to restore XML.");
    }
    ImGui::SetItemTooltip("Release this widget's shader and SVG binding. Shared texture files stay intact.");
    if (dynamic_cast<CUI3tButton *>(w))
        return;
    static TextureEdit preview;
    ImGui::SameLine();
    if (ImGui::Button(DevText("Remove from XML...")))
    {
        if (PrepareTextureEdit(w, preview))
            ImGui::OpenPopup("Remove texture binding");
        else
            SetStatus("No editable direct binding: check XML source, includes, duplicate nodes or packed file.");
    }
    if (ImGui::BeginPopupModal("Remove texture binding", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextUnformatted(preview.description.c_str());
        ImGui::TextUnformatted("Rewrites this source XML for all instances. Formatting may change.\nBackup: adjacent "
                               ".uidbg.*.bak. Reload UI to refresh other instances.");
        if (ImGui::Button(DevText("Remove and save XML")))
        {
            TextureEdit check;
            if (PrepareTextureEdit(w, check) && check.file == preview.file && check.original == preview.original &&
                check.after == preview.after && SaveTextureEdit(check))
            {
                detach();
                SetStatus("Texture removed. Backup path in History.");
            }
            else
                SetStatus("Source changed or write failed. Texture not removed.");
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
