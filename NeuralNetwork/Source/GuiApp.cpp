#include <windows.h>
#include <d3d11.h>
#include <atomic>
#include <array>
#include <chrono>
#include <future>
#include <mutex>
#include <thread>
#include <algorithm>
#include <filesystem>
#include <sstream>
#include "AppController.h"
#include "GuiApp.h"
#include "imgui.h"
#include "backends/imgui_impl_win32.h"
#include "backends/imgui_impl_dx11.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")

static ID3D11Device* g_device = nullptr;
static ID3D11DeviceContext* g_context = nullptr;
static IDXGISwapChain* g_swapChain = nullptr;
static ID3D11RenderTargetView* g_renderTarget = nullptr;
static void CreateRenderTarget()
{
    ID3D11Texture2D* backBuffer = nullptr;
    g_swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
    if (backBuffer) { 
        g_device->CreateRenderTargetView(backBuffer, nullptr, &g_renderTarget); 
        backBuffer->Release();
    }
}

static void CleanupRenderTarget()
{
    if (g_renderTarget) { 
        g_renderTarget->Release();
        g_renderTarget = nullptr;
    }
}

static bool CreateDeviceD3D(HWND window)
{
    DXGI_SWAP_CHAIN_DESC desc{};
    desc.BufferCount = 2; desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BufferDesc.RefreshRate.Numerator = 60; desc.BufferDesc.RefreshRate.Denominator = 1;
    desc.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH; desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.OutputWindow = window; desc.SampleDesc.Count = 1; desc.Windowed = TRUE; desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    UINT flags = 0;
#ifdef _DEBUG
    flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif
    D3D_FEATURE_LEVEL level;
    const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };
    if (D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels, 2, D3D11_SDK_VERSION, &desc, &g_swapChain, &g_device, &level, &g_context) != S_OK)
        return false;
    CreateRenderTarget();
    return true;
}

static void CleanupDeviceD3D()
{
    CleanupRenderTarget();
    if (g_swapChain) { 
        g_swapChain->Release(); 
        g_swapChain = nullptr; 
    }
    if (g_context) {
        g_context->Release(); 
        g_context = nullptr; 
    }
    if (g_device) { 
        g_device->Release(); 
        g_device = nullptr;
    }
}

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);
static LRESULT WINAPI WndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (ImGui_ImplWin32_WndProcHandler(window, message, wParam, lParam)) 
        return true;
    switch (message)
    {
    case WM_SIZE:
        if (g_device && wParam != SIZE_MINIMIZED) {
            CleanupRenderTarget();
            g_swapChain->ResizeBuffers(0, (UINT)LOWORD(lParam), (UINT)HIWORD(lParam), DXGI_FORMAT_UNKNOWN, 0);
            CreateRenderTarget();
        }
        return 0;
    case WM_SYSCOMMAND:
        if ((wParam & 0xfff0) == SC_KEYMENU)
            return 0;
        break;
    case WM_DESTROY: PostQuitMessage(0); 
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

static bool DrawResultList(const char* label, std::vector<EntityEntry>& results, int& selection, int maxItems, float height = 0.0f)
{
    bool changed = false;
    ImGui::TextColored(ImVec4(.58f, .78f, .83f, 1.f), "%s", label);
    ImGui::BeginChild(label, ImVec2(0, height), false);
    size_t count = std::min(static_cast<size_t>(maxItems), results.size());
    for (size_t i = 0; i < count; ++i)
    {
        const auto& item = results[i];
        std::string row = item.displayName + "\n" + item.filePath.filename().string();
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12, 9));
        if (ImGui::Selectable(row.c_str(), selection == static_cast<int>(i))) { 
            selection = static_cast<int>(i);
            changed = true;
        }
        ImGui::PopStyleVar();
    }
    ImGui::EndChild();
    return changed;
}

static void SetModernStyle()
{
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowPadding = ImVec2(24, 20);
    style.FramePadding = ImVec2(13, 10);
    style.CellPadding = ImVec2(10, 8);
    style.ItemSpacing = ImVec2(11, 11);
    style.ItemInnerSpacing = ImVec2(8, 6);
    style.WindowRounding = 16.0f;
    style.ChildRounding = 14.0f;
    style.FrameRounding = 10.0f;
    style.PopupRounding = 10.0f;
    style.ScrollbarRounding = 10.0f;
    style.GrabRounding = 8.0f;
    style.WindowBorderSize = 0.0f;
    style.ChildBorderSize = 1.0f;
    style.FrameBorderSize = 0.0f;

    ImVec4* c = style.Colors;
    c[ImGuiCol_Text] = ImVec4(.88f, .92f, .97f, 1.00f);
    c[ImGuiCol_TextDisabled] = ImVec4(.48f, .55f, .65f, 1.00f);
    c[ImGuiCol_WindowBg] = ImVec4(.035f, .047f, .070f, 1.00f);
    c[ImGuiCol_ChildBg] = ImVec4(.060f, .075f, .105f, 1.00f);
    c[ImGuiCol_PopupBg] = ImVec4(.055f, .070f, .100f, .98f);
    c[ImGuiCol_Border] = ImVec4(.16f, .20f, .27f, .70f);
    c[ImGuiCol_FrameBg] = ImVec4(.075f, .095f, .130f, 1.00f);
    c[ImGuiCol_FrameBgHovered] = ImVec4(.09f, .19f, .22f, 1.00f);
    c[ImGuiCol_FrameBgActive] = ImVec4(.10f, .25f, .28f, 1.00f);
    c[ImGuiCol_TitleBg] = ImVec4(.035f, .047f, .070f, 1.00f);
    c[ImGuiCol_Button] = ImVec4(.08f, .28f, .31f, 1.00f);
    c[ImGuiCol_ButtonHovered] = ImVec4(.10f, .39f, .42f, 1.00f);
    c[ImGuiCol_ButtonActive] = ImVec4(.08f, .48f, .51f, 1.00f);
    c[ImGuiCol_Header] = ImVec4(.08f, .22f, .25f, 1.00f);
    c[ImGuiCol_HeaderHovered] = ImVec4(.10f, .31f, .34f, 1.00f);
    c[ImGuiCol_HeaderActive] = ImVec4(.10f, .39f, .42f, 1.00f);
    c[ImGuiCol_Separator] = ImVec4(.16f, .20f, .27f, .80f);
    c[ImGuiCol_TableHeaderBg] = ImVec4(.095f, .13f, .18f, 1.00f);
    c[ImGuiCol_TableBorderStrong] = ImVec4(.17f, .23f, .30f, .85f);
    c[ImGuiCol_TableBorderLight] = ImVec4(.12f, .17f, .23f, .70f);
    c[ImGuiCol_TableRowBg] = ImVec4(.055f, .071f, .096f, 1.00f);
    c[ImGuiCol_TableRowBgAlt] = ImVec4(.068f, .087f, .116f, 1.00f);
    c[ImGuiCol_CheckMark] = ImVec4(.31f, .88f, .79f, 1.00f);
    c[ImGuiCol_SliderGrab] = ImVec4(.20f, .72f, .68f, 1.00f);
    c[ImGuiCol_SliderGrabActive] = ImVec4(.31f, .88f, .79f, 1.00f);

    char windowsDir[MAX_PATH]{};
    const UINT windowsDirLength = GetWindowsDirectoryA(windowsDir, MAX_PATH);
    if (windowsDirLength > 0 && windowsDirLength < MAX_PATH)
    {
        const std::filesystem::path uiFont = std::filesystem::path(windowsDir) / "Fonts" / "segoeui.ttf";
        if (std::filesystem::exists(uiFont))
            ImGui::GetIO().Fonts->AddFontFromFileTTF(uiFont.string().c_str(), 17.0f, nullptr, ImGui::GetIO().Fonts->GetGlyphRangesDefault());
    }
}

struct ChatTurn
{
    std::string query;
    std::string response;
    struct ReportLine
    {
        enum class Kind { Heading, VsRow, PortVsRow, PortRow, Metric, Plain } kind = Kind::Plain;
        std::string text;
        std::string label;
        std::string value;
        std::array<std::string, 8> fields{};
        size_t fieldCount = 0;
        bool componentTable = false;
        bool componentVsTable = false;
        bool metricVsTable = false;
    };
    std::vector<ReportLine> preparedReport;
};

using CachedReportLine = ChatTurn::ReportLine;

static std::vector<CachedReportLine> PrepareReport(const std::string& report)
{
    std::vector<CachedReportLine> prepared;
    std::istringstream input(report);
    std::string line;
    while (std::getline(input, line))
    {
        std::string content = TextUtils::trimStr(line);
        if (content.empty())
            continue;
        CachedReportLine entry;
        if (content.rfind("===", 0) == 0)
        {
            entry.kind = CachedReportLine::Kind::Heading;
            entry.text = content.substr(3);
            if (entry.text.size() >= 3 && entry.text.compare(entry.text.size() - 3, 3, "===") == 0)
                entry.text.erase(entry.text.size() - 3);
            entry.text = TextUtils::trimStr(entry.text);
            entry.componentVsTable = entry.text.find("COMPARAISON DES COMPOSANTS") != std::string::npos;
            entry.componentTable = !entry.componentVsTable && entry.text.find("COMPOSANTS ET EMPLACEMENTS") != std::string::npos;
            entry.metricVsTable = !entry.componentVsTable && !entry.componentTable && entry.text.find("COMPARAISON DES ") != std::string::npos;
        }
        else
        {
            const char* prefixes[] = { "@VSROW|", "@PORTVS|", "@PORT|" };
            CachedReportLine::Kind kinds[] = { CachedReportLine::Kind::VsRow, CachedReportLine::Kind::PortVsRow, CachedReportLine::Kind::PortRow };
            bool parsedTableRow = false;
            for (size_t p = 0; p < 3 && !parsedTableRow; ++p)
            {
                if (content.rfind(prefixes[p], 0) != 0)
                    continue;
                entry.kind = kinds[p];
                size_t start = 0;
                while (start <= content.size() && entry.fieldCount < entry.fields.size())
                {
                    const size_t end = content.find('|', start);
                    entry.fields[entry.fieldCount++] = content.substr(start, end == std::string::npos ? end : end - start);
                    if (end == std::string::npos)
                        break;
                    start = end + 1;
                }
                parsedTableRow = true;
            }
            if (!parsedTableRow)
            {
                size_t delimiter = content.find(" : ");
                size_t separatorLength = 3;
                if (delimiter == std::string::npos) {
                    delimiter = content.find(':');
                    separatorLength = 1;
                }
                if (delimiter == std::string::npos)
                {
                    entry.kind = CachedReportLine::Kind::Plain;
                    entry.text = std::move(content);
                }
                else
                {
                    entry.kind = CachedReportLine::Kind::Metric;
                    entry.label = TextUtils::trimStr(content.substr(0, delimiter));
                    while (!entry.label.empty() && (entry.label.front() == '-' || entry.label.front() == '['))
                        entry.label.erase(entry.label.begin());
                    entry.label = TextUtils::trimStr(entry.label);
                    entry.value = TextUtils::trimStr(content.substr(delimiter + separatorLength));
                }
            }
        }
        prepared.push_back(std::move(entry));
    }
    return prepared;
}

struct SearchTaskResult
{
    SearchSession session;
    bool found = true;
};

static void StartSearchTask(std::future<SearchTaskResult>& task, AppState& state, std::string prompt)
{
    task = std::async(std::launch::async, [&state, prompt = std::move(prompt)]() mutable {
        SearchTaskResult result;
        result.found = RunSearch(result.session, state, prompt.c_str());
        if (!result.found)
            result.session.report = "Je n'ai pas trouve de resultat pertinent. Essaie avec un nom de vaisseau, d'arme ou le nom interne de l'objet.";
        return result;
    });
}

static void StartReportTask(std::future<SearchTaskResult>& task, AppState& state, SearchSession snapshot)
{
    task = std::async(std::launch::async, [&state, snapshot = std::move(snapshot)]() mutable {
        UpdateReport(snapshot, state);
        SearchTaskResult result;
        result.session = std::move(snapshot);
        return result;
    });
}

static bool DrawCandidatePicker(const char* label, std::vector<EntityEntry>& results, int& selection)
{
    bool changed = false;
    ImGui::TextColored(ImVec4(.40f, .78f, .82f, 1.f), "%s", label);
    for (size_t i = 0; i < std::min<size_t>(4, results.size()); ++i)
    {
        ImGui::PushID(static_cast<int>(i));
        ImGui::SameLine();
        if (ImGui::SmallButton((results[i].displayName + (selection == static_cast<int>(i) ? "  *" : "")).c_str()))
        {
            selection = static_cast<int>(i);
            changed = true;
        }
        ImGui::PopID();
    }
    return changed;
}

static void DrawUserBubble(const std::string& message)
{
    float bubbleWidth = std::min(620.0f, ImGui::GetContentRegionAvail().x * .82f);
    float x = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - bubbleWidth;
    ImGui::SetCursorPosX(x);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(.09f, .22f, .25f, 1.f));
    ImGui::BeginChild("user-message", ImVec2(bubbleWidth, 0), true, ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::TextColored(ImVec4(.55f, .88f, .82f, 1.f), "PILOTE  /  REQUETE");
    ImGui::Spacing();
    ImGui::TextWrapped("%s", message.c_str());
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::Spacing();
}

static void DrawReport(const std::vector<CachedReportLine>& lines)
{
    bool tableOpen = false;
    bool componentTable = false;
    bool componentVsTable = false;
    bool metricVsTable = false;
    auto endTable = [&]() {
        if (tableOpen) { 
            ImGui::EndTable();
            tableOpen = false;
        }
        componentTable = false; componentVsTable = false; metricVsTable = false;
    };
    auto beginMetricVsTable = [&]() {
        metricVsTable = true;
        tableOpen = ImGui::BeginTable("comparison-metrics", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp);
        if (tableOpen)
        {
            ImGui::TableSetupColumn("Mesure", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Cible #1", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Cible #2", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Ecart / resultat", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableHeadersRow();
        }
    };

    for (const CachedReportLine& line : lines)
    {
        if (line.kind == CachedReportLine::Kind::Heading)
        {
            endTable();
            componentTable = line.componentTable;
            componentVsTable = line.componentVsTable;
            metricVsTable = line.metricVsTable;
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(.90f, .65f, .30f, 1.f), "%s", line.text.c_str());
            ImGui::Separator();
            if (componentTable || componentVsTable || metricVsTable)
            {
                const int columns = componentTable || componentVsTable ? 5 : 4;
                tableOpen = ImGui::BeginTable("comparison-table", columns, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp);
                if (tableOpen)
                {
                    if (metricVsTable)
                    {
                        ImGui::TableSetupColumn("Mesure", ImGuiTableColumnFlags_WidthStretch);
                        ImGui::TableSetupColumn("Cible #1", ImGuiTableColumnFlags_WidthStretch);
                        ImGui::TableSetupColumn("Cible #2", ImGuiTableColumnFlags_WidthStretch);
                        ImGui::TableSetupColumn("Ecart / resultat", ImGuiTableColumnFlags_WidthStretch);
                    }
                    else if (componentVsTable)
                    {
                        ImGui::TableSetupColumn("Categorie", ImGuiTableColumnFlags_WidthFixed, 125.0f);
                        ImGui::TableSetupColumn("Emplacement", ImGuiTableColumnFlags_WidthFixed, 145.0f);
                        ImGui::TableSetupColumn("Cible #1", ImGuiTableColumnFlags_WidthStretch);
                        ImGui::TableSetupColumn("Cible #2", ImGuiTableColumnFlags_WidthStretch);
                        ImGui::TableSetupColumn("Difference", ImGuiTableColumnFlags_WidthFixed, 150.0f);
                    }
                    else
                    {
                        ImGui::TableSetupColumn("Categorie", ImGuiTableColumnFlags_WidthFixed, 145.0f);
                        ImGui::TableSetupColumn("Emplacement", ImGuiTableColumnFlags_WidthStretch);
                        ImGui::TableSetupColumn("Taille acceptee", ImGuiTableColumnFlags_WidthFixed, 105.0f);
                        ImGui::TableSetupColumn("Montage de serie", ImGuiTableColumnFlags_WidthStretch);
                        ImGui::TableSetupColumn("Types / restrictions", ImGuiTableColumnFlags_WidthStretch);
                    }
                    ImGui::TableHeadersRow();
                }
            }
            continue;
        }

        if (line.kind == CachedReportLine::Kind::VsRow)
        {
            if (!tableOpen)
                beginMetricVsTable();
            if (!tableOpen || !metricVsTable || line.fieldCount < 5)
                continue;
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0); 
            ImGui::TextWrapped("%s", line.fields[1].c_str());
            ImGui::TableSetColumnIndex(1);
            ImGui::TextWrapped("%s", line.fields[2].c_str());
            ImGui::TableSetColumnIndex(2); 
            ImGui::TextWrapped("%s", line.fields[3].c_str());
            ImGui::TableSetColumnIndex(3);
            const bool equal = line.fields[4] == "Egalite";
            ImGui::TextColored(equal ? ImVec4(.50f, .78f, .65f, 1.f) : ImVec4(.95f, .72f, .38f, 1.f), "%s", line.fields[4].c_str());
            continue;
        }
        if (line.kind == CachedReportLine::Kind::PortVsRow && componentVsTable && tableOpen && line.fieldCount >= 6)
        {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextColored(ImVec4(.43f, .82f, .76f, 1.f), "%s", line.fields[1].c_str());
            ImGui::TableSetColumnIndex(1); 
            ImGui::TextWrapped("%s", line.fields[2].c_str());
            ImGui::TableSetColumnIndex(2);
            ImGui::TextWrapped("%s", line.fields[3].c_str());
            ImGui::TableSetColumnIndex(3);
            ImGui::TextWrapped("%s", line.fields[4].c_str());
            ImGui::TableSetColumnIndex(4);
            const bool changed = line.fields[5] != "Identique";
            ImGui::TextColored(changed ? ImVec4(.95f, .60f, .35f, 1.f) : ImVec4(.50f, .78f, .65f, 1.f), "%s", line.fields[5].c_str());
            continue;
        }
        if (line.kind == CachedReportLine::Kind::PortRow && componentTable && tableOpen && line.fieldCount >= 8)
        {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextColored(ImVec4(.43f, .82f, .76f, 1.f), "%s", line.fields[1].c_str());
            ImGui::TableSetColumnIndex(1);
            ImGui::TextWrapped("%s", line.fields[2].empty() ? line.fields[3].c_str() : line.fields[2].c_str());
            if (!line.fields[2].empty() && line.fields[2] != line.fields[3]) 
                ImGui::TextDisabled("%s", line.fields[3].c_str());
            ImGui::TableSetColumnIndex(2);
            ImGui::TextColored(ImVec4(.94f, .72f, .38f, 1.f), "%s", line.fields[4].c_str());
            ImGui::TableSetColumnIndex(3);
            if (line.fields[5].find("Aucun equipement de serie") == 0)
                ImGui::TextDisabled("%s", line.fields[5].c_str());
            else 
                ImGui::TextWrapped("%s", line.fields[5].c_str());
            ImGui::TableSetColumnIndex(4);
            if (line.fields[7].empty()) 
                ImGui::TextWrapped("%s", line.fields[6].empty() ? "—" : line.fields[6].c_str());
            else if (line.fields[6].empty()) 
                ImGui::TextWrapped("Tags : %s", line.fields[7].c_str());
            else 
                ImGui::TextWrapped("%s\nTags : %s", line.fields[6].c_str(), line.fields[7].c_str());
            continue;
        }
        if (line.kind == CachedReportLine::Kind::Metric)
        {
            if (!tableOpen)
            {
                tableOpen = ImGui::BeginTable("report-metrics", 2,
                    ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp);
                if (tableOpen)
                {
                    ImGui::TableSetupColumn("Mesure", ImGuiTableColumnFlags_WidthFixed, 235.0f);
                    ImGui::TableSetupColumn("Valeur", ImGuiTableColumnFlags_WidthStretch);
                }
            }
            if (tableOpen)
            {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextColored(ImVec4(.62f, .72f, .82f, 1.f), "%s", line.label.c_str());
                ImGui::TableSetColumnIndex(1);
                ImGui::TextWrapped("%s", line.value.c_str());
                continue;
            }
        }
        endTable();
        ImGui::TextWrapped("%s", line.text.c_str());
    }
    endTable();
}
static void DrawAssistantTurn(AppState& state, SearchSession& session, ChatTurn& turn, bool active,
    bool& taskPending, std::future<SearchTaskResult>& task)
{
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(.065f, .082f, .112f, 1.f));
    ImGui::BeginChild("assistant-message", ImVec2(std::min(1040.0f, ImGui::GetContentRegionAvail().x), 0), true, ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::TextColored(ImVec4(.90f, .65f, .30f, 1.f), "ATLAS");
    ImGui::SameLine(); ImGui::TextDisabled("FICHE DE DONNEES");
    ImGui::Separator();
    if (active && !taskPending && session.comparison)
    {
        bool changed = DrawCandidatePicker("CIBLE A", session.leftResults, session.selectedLeft);
        changed |= DrawCandidatePicker("CIBLE B", session.rightResults, session.selectedRight);
        if (changed) { 
            StartReportTask(task, state, session);
            taskPending = true; 
        }
        if (!session.leftResults.empty() && !session.rightResults.empty())
        {
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(.35f, .84f, .80f, 1.f), "%s", session.leftResults[session.selectedLeft].displayName.c_str());
            ImGui::SameLine(); ImGui::TextDisabled("VS"); ImGui::SameLine();
            ImGui::TextColored(ImVec4(.35f, .84f, .80f, 1.f), "%s", session.rightResults[session.selectedRight].displayName.c_str());
        }
    }
    else if (active && !taskPending && !session.leftResults.empty())
    {
        if (DrawCandidatePicker("RESULTATS", session.leftResults, session.selectedLeft))
        {
            StartReportTask(task, state, session);
            taskPending = true;
        }
        ImGui::Spacing();
        ImGui::TextColored(ImVec4(.35f, .84f, .80f, 1.f), "%s", session.leftResults[session.selectedLeft].displayName.c_str());
    }
    ImGui::Spacing();
    if (active && taskPending)
        ImGui::TextDisabled("Calcul en cours...");
    else
        DrawReport(turn.preparedReport);
    if (active && !taskPending && !session.leftResults.empty())
    {
        ImGui::Separator();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(.10f, .40f, .34f, 1.f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(.12f, .52f, .42f, 1.f));
        if (ImGui::SmallButton("Utile  +"))
            TrainFeedback(session, state, true);
        ImGui::PopStyleColor(2);
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(.36f, .17f, .20f, 1.f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(.50f, .21f, .25f, 1.f));
        if (ImGui::SmallButton("A corriger  -")) 
            TrainFeedback(session, state, false);
        ImGui::PopStyleColor(2);
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::Spacing(); ImGui::Spacing();
}

static void DrawInterface(AppState& state, SearchSession& session, std::vector<ChatTurn>& history, std::array<char, 512>& query, bool& scrollToBottom, std::future<SearchTaskResult>& task, bool& taskPending)
{
    if (taskPending && task.valid() && task.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready)
    {
        try
        {
            SearchTaskResult result = task.get();
            session = std::move(result.session);
            if (!history.empty())
            {
                ChatTurn& turn = history.back();
                turn.response = session.report;
                turn.preparedReport = PrepareReport(turn.response);
            }
        }
        catch (const std::exception& error)
        {
            session.report = std::string("Erreur pendant la recherche : ") + error.what();
            if (!history.empty())
            {
                history.back().response = session.report;
                history.back().preparedReport = PrepareReport(session.report);
            }
        }
        taskPending = false;
        scrollToBottom = true;
    }

    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
    ImGui::Begin("Star Citizen Data Analyzer", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings);

    ImGui::TextColored(ImVec4(.31f, .88f, .79f, 1.f), "SC"); ImGui::SameLine();
    ImGui::Text("STAR CITIZEN"); ImGui::SameLine();
    ImGui::TextDisabled("SHIP DATA COMPANION");
    ImGui::SameLine(ImGui::GetWindowWidth() - 230.0f);
    if (state.ready)
        ImGui::TextColored(ImVec4(.40f, .84f, .69f, 1.f), "%s DONNEES", std::to_string(state.catalog.entries.size()).c_str());
    else
        ImGui::TextColored(ImVec4(.96f, .68f, .32f, 1.f), "SYNCHRONISATION");
    ImGui::Separator();

    if (!state.ready)
    {
        std::lock_guard<std::mutex> lock(state.statusMutex);
        ImGui::Spacing();
        ImGui::TextColored(ImVec4(.90f, .65f, .30f, 1.f), "INITIALISATION DU TERMINAL");
        ImGui::TextWrapped("%s", state.failed ? state.error.c_str() : state.status.c_str());
        ImGui::TextDisabled("La premiere extraction peut prendre quelques minutes.");
        ImGui::End(); return;
    }

    if (!taskPending && ImGui::Button("Nouvelle conversation"))
    {
        history.clear(); session = SearchSession{}; query.fill(0); scrollToBottom = true;
    }
    ImGui::SameLine();
    ImGui::TextDisabled("Pose une question sur un vaisseau, une arme ou un equipement.");

    float composerHeight = 86.0f;
    ImGui::BeginChild("conversation", ImVec2(0, -composerHeight), false);
    if (history.empty())
    {
        ImGui::Spacing(); ImGui::Spacing();
        ImGui::TextColored(ImVec4(.90f, .65f, .30f, 1.f), "Que veux-tu savoir ?");
        ImGui::Spacing();
        ImGui::TextWrapped("Interroge les donnees de Star Citizen en langage naturel, puis explore la fiche detaillee. Exemples :");
        ImGui::BulletText("Statistiques de l'Arrow");
        ImGui::BulletText("Armes compatibles avec le Gladius");
        ImGui::BulletText("Arrow vs Gladius");
    }
    for (size_t i = 0; i < history.size(); ++i)
    {
        ImGui::PushID(static_cast<int>(i));
        DrawUserBubble(history[i].query);
        DrawAssistantTurn(state, session, history[i], i + 1 == history.size(), taskPending, task);
        ImGui::PopID();
    }
    if (scrollToBottom && ImGui::GetScrollMaxY() > 0.0f)
    {
        ImGui::SetScrollHereY(1.0f);
        scrollToBottom = false;
    }
    ImGui::EndChild();

    ImGui::Separator();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(14, 13));
    ImGui::SetNextItemWidth(-145);
    bool send = ImGui::InputTextWithHint("##chat-composer", taskPending ? "Recherche en cours..." : "Ecris ta demande...  ex. : Arrow vs Gladius",
        query.data(), query.size(), ImGuiInputTextFlags_EnterReturnsTrue | (taskPending ? ImGuiInputTextFlags_ReadOnly : ImGuiInputTextFlags_None));
    ImGui::PopStyleVar();
    ImGui::SameLine();
    send = (!taskPending && ImGui::Button("Envoyer  >", ImVec2(135, 0))) || send;
    send = send && !taskPending;
    if (send)
    {
        std::string prompt = TextUtils::trimStr(query.data());
        if (!prompt.empty())
        {
            ChatTurn turn;
            turn.query = prompt;
            history.push_back(std::move(turn));
            StartSearchTask(task, state, std::move(prompt));
            taskPending = true;
            query.fill(0);
            scrollToBottom = true;
        }
    }
    ImGui::End();
}
int RunGuiApp(HINSTANCE instance, int showCmd)
{
    WNDCLASSEXW wc{ sizeof(wc), CS_CLASSDC, WndProc, 0, 0, instance, nullptr, nullptr, nullptr, nullptr, L"SCDataAnalyzer", nullptr };
    RegisterClassExW(&wc);
    HWND window = CreateWindowW(wc.lpszClassName, L"Star Citizen Data Analyzer", WS_OVERLAPPEDWINDOW, 100, 100, 1180, 820, nullptr, nullptr, wc.hInstance, nullptr);
    if (!CreateDeviceD3D(window)) {
        CleanupDeviceD3D();
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return 1;
    }
    ShowWindow(window, showCmd);
    UpdateWindow(window);
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    SetModernStyle();
    ImGui_ImplWin32_Init(window);
    ImGui_ImplDX11_Init(g_device, g_context);

    AppState state;
    std::thread loader([&state]() { InitializeApp(state); });

    SearchSession session;
    std::vector<ChatTurn> history;
    std::array<char, 512> query{};
    std::future<SearchTaskResult> task;
    bool taskPending = false;
    bool scrollToBottom = false;
    bool running = true;
    while (running)
    {
        MSG message;
        while (PeekMessage(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessage(&message);
            if (message.message == WM_QUIT)
                running = false;
        }
        if (!running) 
            break;
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        DrawInterface(state, session, history, query, scrollToBottom, task, taskPending);
        ImGui::Render();
        const float clear[4] = { .035f, .045f, .065f, 1.0f };
        g_context->OMSetRenderTargets(1, &g_renderTarget, nullptr);
        g_context->ClearRenderTargetView(g_renderTarget, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        g_swapChain->Present(1, 0);
    }
    if (loader.joinable())
        loader.join();
    if (task.valid())
    {
        try { task.wait();
        (void)task.get();
        }
        catch (...) { }
    }
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    CleanupDeviceD3D();
    DestroyWindow(window);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    return 0;
}
