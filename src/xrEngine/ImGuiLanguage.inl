#include "ImGuiLanguage.h"
#include "XR_IOConsole.h"
#include "string_table.h"
#include <fstream>
#include <string_view>
#include <unordered_map>

namespace
{
bool editorRussian = false;
bool editorLanguageLoaded = false;
bool languageWriteFailed = false;
void SaveEditorLanguage(bool ru)
{
    editorRussian = ru;
    string_path file{};
    FS.update_path(file, "$app_data_root$", "imgui_language.txt");
    std::ofstream out(file);
    out << (ru ? "ru" : "en");
    out.close();
    languageWriteFailed = !out;
}
void DrawEditorLanguage()
{
    if (!editorLanguageLoaded)
    {
        string_path file{};
        FS.update_path(file, "$app_data_root$", "imgui_language.txt");
        std::ifstream in(file);
        std::string lang;
        if (in >> lang)
            editorRussian = lang == "ru";
        editorLanguageLoaded = true;
    }
    const char *ru = reinterpret_cast<const char *>(u8"Русский");
    char title[128]{};
#ifdef IXR_WINDOWS
    const auto hwnd = static_cast<HWND>(ImGui::GetMainViewport()->PlatformHandleRaw);
    const auto thread = hwnd ? GetWindowThreadProcessId(hwnd, nullptr) : GetCurrentThreadId();
    auto activate = [&](HKL layout) {
        if (thread == GetCurrentThreadId())
            ActivateKeyboardLayout(layout, 0);
        else if (hwnd)
            PostMessageW(hwnd, WM_INPUTLANGCHANGEREQUEST, 0, reinterpret_cast<LPARAM>(layout));
    };
    if (ImGui::GetIO().WantTextInput && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Space))
    {
        HKL installed[64]{};
        int n = GetKeyboardLayoutList(64, installed);
        for (int i = 0; i < n; ++i)
            if (installed[i] == GetKeyboardLayout(thread))
            {
                activate(installed[(i + 1) % n]);
                break;
            }
    }
    const auto current = GetKeyboardLayout(thread);
    if (Core.ParamsData.test(ECoreParams::autotest))
    {
        static bool logged = false;
        if (!logged)
        {
            Msg("~ [language-test] ru %d translated %d layouts %d", int(editorRussian),
                int(strcmp(DevText("Teleports"), "Teleports") != 0), GetKeyboardLayoutList(0, nullptr));
            logged = true;
        }
    }
    char iso[12]{};
    GetLocaleInfoA(MAKELCID(LOWORD(reinterpret_cast<ULONG_PTR>(current)), SORT_DEFAULT), LOCALE_SISO639LANGNAME, iso,
                   sizeof(iso));
    for (auto &c : iso)
        if (c >= 'a' && c <= 'z')
            c -= 32;
    xr_sprintf(title, "%s [%s]###editor_language", reinterpret_cast<const char *>(u8"Language / Язык"), iso);
#else
    xr_strcpy(title, reinterpret_cast<const char *>(u8"Language / Язык"));
#endif
    if (!ImGui::BeginMenu(title))
        return;
    ImGui::SeparatorText("ImGui");
    if (ImGui::MenuItem("English", nullptr, !editorRussian))
        SaveEditorLanguage(false);
    if (ImGui::MenuItem(ru, nullptr, editorRussian))
        SaveEditorLanguage(true);
    if (languageWriteFailed)
        ImGui::TextDisabled(DevText("Cannot save preference"));
#ifdef IXR_WINDOWS
    ImGui::SeparatorText(DevText("Keyboard layout"));
    ImGui::TextDisabled("Ctrl + Space");
    int count = GetKeyboardLayoutList(0, nullptr);
    std::vector<HKL> layouts(count > 0 ? count : 0);
    if (count > 0)
        count = GetKeyboardLayoutList(count, layouts.data());
    for (int i = 0; i < count; ++i)
    {
        wchar_t wide[128]{};
        char label[512]{};
        auto id = LOWORD(reinterpret_cast<ULONG_PTR>(layouts[i]));
        GetLocaleInfoW(MAKELCID(id, SORT_DEFAULT), LOCALE_SLOCALIZEDDISPLAYNAME, wide, 128);
        WideCharToMultiByte(CP_UTF8, 0, wide, -1, label, sizeof(label), nullptr, nullptr);
        ImGui::PushID(i);
        if (ImGui::MenuItem(label[0] ? label : "Keyboard", nullptr, layouts[i] == current))
            activate(layouts[i]);
        ImGui::PopID();
    }
#endif
    if (g_pStringTable && Console && ImGui::BeginMenu(DevText("Game language")))
    {
        auto active = CStringTable::LangName();
        ImGui::TextDisabled(DevText("Reloads game UI"));
        for (const auto &token : CStringTable::languages_token)
        {
            if (!token.name || !*token.name)
                continue;
            if (ImGui::MenuItem(token.name, nullptr, active == token.name) && active != token.name)
            {
                auto command = xr_string("language ") + token.name;
                Console->Execute(command.c_str());
                break;
            }
        }
        ImGui::EndMenu();
    }
    ImGui::EndMenu();
}
} // namespace
ENGINE_API const char *DevText(const char *english)
{
    if (!editorRussian)
        return english;
    static const std::unordered_map<std::string_view, const char *> labels = {
#include "ImGuiRussian.inl"
    };
    auto it = labels.find(english);
    return it == labels.end() ? english : it->second;
}
