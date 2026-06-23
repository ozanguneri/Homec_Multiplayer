// =====================================================================================
//  DrawEditorUI.inl
//  Polished Dear ImGui front-end for Homec.TerrainEditor.
//  Included once from main.cpp (single-translation-unit). Owns nothing but UI state.
// =====================================================================================

#include <functional>

// ---- Deferred-action queue ----------------------------------------------------
// Any Win32 modal call (MessageBoxA, GetOpen/SaveFileNameA, SHBrowseForFolderA,
// our ShowSettingsDialog that uses EnableWindow) pumps the Win32 message loop
// internally. If invoked from inside an ImGui button handler -- i.e. between
// ImGui::NewFrame() and ImGui::Render() -- those pumped messages cause WM_PAINT
// to re-fire on the canvas, re-entering ImGui_ImplDX11_NewFrame() while a frame
// is already in flight. This triggers an assertion in debug builds and a silent
// crash in release. The Save button is what the user hit first.
//
// The safe pattern: in the button handler, push a callable onto this queue,
// and drain the queue AFTER ImGui::Render() returns (see the canvas WM_PAINT
// handler in main.cpp).
static std::vector<std::function<void()>> s_DeferredActions;
static void DeferAction(std::function<void()> fn) { s_DeferredActions.push_back(std::move(fn)); }
void RunDeferredEditorActions()
{
    if (s_DeferredActions.empty()) return;
    // Swap first so actions that themselves enqueue new actions don't loop here.
    std::vector<std::function<void()>> todo;
    todo.swap(s_DeferredActions);
    for (auto& f : todo) { if (f) f(); }
}

// ---- UI-only persistent state (not saved to settings.txt) ----
static char  s_MapName[128]  = "HomeTown";
static int   s_MapW          = 512;
static int   s_MapH          = 512;
static int   s_MapPresetSel  = 2;          // 0=custom, 1=256, 2=512, 3=1024, 4=2048, 5=4096
static std::vector<std::string> s_MapList;
static int   s_MapListSel    = 0;
static char  s_ExportDirBuf[260] = "";
static char  s_SplatPathBuf[260] = "";
static int   s_TexLibSel     = 0;
static bool  s_StyleApplied  = false;
static bool  s_FirstFrame    = true;
static bool  s_ShowAbout     = false;

// ----------------------------------------------------------------------------
//  Theme: dark slate background, blue accent, rounded controls.
// ----------------------------------------------------------------------------
static void ApplyEditorStyle()
{
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding    = 6.0f;
    s.ChildRounding     = 4.0f;
    s.FrameRounding     = 4.0f;
    s.PopupRounding     = 4.0f;
    s.GrabRounding      = 4.0f;
    s.TabRounding       = 4.0f;
    s.ScrollbarRounding = 6.0f;
    s.WindowPadding     = ImVec2(10, 10);
    s.FramePadding      = ImVec2(8, 4);
    s.ItemSpacing       = ImVec2(8, 6);
    s.ItemInnerSpacing  = ImVec2(6, 4);
    s.IndentSpacing     = 18.0f;
    s.ScrollbarSize     = 14.0f;
    s.GrabMinSize       = 12.0f;
    s.WindowBorderSize  = 1.0f;
    s.FrameBorderSize   = 0.0f;

    ImVec4* c = s.Colors;
    const ImVec4 bg     = ImVec4(0.10f, 0.11f, 0.13f, 1.00f);
    const ImVec4 panel  = ImVec4(0.13f, 0.14f, 0.17f, 1.00f);
    const ImVec4 panelH = ImVec4(0.17f, 0.19f, 0.22f, 1.00f);
    const ImVec4 panelA = ImVec4(0.21f, 0.23f, 0.27f, 1.00f);
    const ImVec4 text   = ImVec4(0.86f, 0.88f, 0.91f, 1.00f);
    const ImVec4 textD  = ImVec4(0.55f, 0.58f, 0.63f, 1.00f);
    const ImVec4 border = ImVec4(0.22f, 0.24f, 0.28f, 0.85f);
    const ImVec4 accent = ImVec4(0.23f, 0.45f, 0.85f, 1.00f);
    const ImVec4 accentH= ImVec4(0.32f, 0.55f, 0.95f, 1.00f);
    const ImVec4 accentA= ImVec4(0.18f, 0.38f, 0.78f, 1.00f);

    c[ImGuiCol_Text]                 = text;
    c[ImGuiCol_TextDisabled]         = textD;
    c[ImGuiCol_WindowBg]             = bg;
    c[ImGuiCol_ChildBg]              = bg;
    c[ImGuiCol_PopupBg]              = ImVec4(0.11f, 0.12f, 0.15f, 0.98f);
    c[ImGuiCol_Border]               = border;
    c[ImGuiCol_BorderShadow]         = ImVec4(0,0,0,0);
    c[ImGuiCol_FrameBg]              = panel;
    c[ImGuiCol_FrameBgHovered]       = panelH;
    c[ImGuiCol_FrameBgActive]        = panelA;
    c[ImGuiCol_TitleBg]              = ImVec4(0.08f, 0.09f, 0.11f, 1.00f);
    c[ImGuiCol_TitleBgActive]        = ImVec4(0.10f, 0.12f, 0.15f, 1.00f);
    c[ImGuiCol_TitleBgCollapsed]     = ImVec4(0.08f, 0.09f, 0.11f, 0.85f);
    c[ImGuiCol_MenuBarBg]            = ImVec4(0.12f, 0.13f, 0.15f, 1.00f);
    c[ImGuiCol_ScrollbarBg]          = ImVec4(0.08f, 0.09f, 0.11f, 1.00f);
    c[ImGuiCol_ScrollbarGrab]        = panelA;
    c[ImGuiCol_ScrollbarGrabHovered] = panelH;
    c[ImGuiCol_ScrollbarGrabActive]  = accent;
    c[ImGuiCol_CheckMark]            = accentH;
    c[ImGuiCol_SliderGrab]           = accent;
    c[ImGuiCol_SliderGrabActive]     = accentH;
    c[ImGuiCol_Button]               = panel;
    c[ImGuiCol_ButtonHovered]        = panelH;
    c[ImGuiCol_ButtonActive]         = accentA;
    c[ImGuiCol_Header]               = panelH;
    c[ImGuiCol_HeaderHovered]        = panelA;
    c[ImGuiCol_HeaderActive]         = accentA;
    c[ImGuiCol_Separator]            = border;
    c[ImGuiCol_SeparatorHovered]     = accent;
    c[ImGuiCol_SeparatorActive]      = accentH;
    c[ImGuiCol_ResizeGrip]           = ImVec4(0,0,0,0);
    c[ImGuiCol_ResizeGripHovered]    = accent;
    c[ImGuiCol_ResizeGripActive]     = accentH;
    c[ImGuiCol_Tab]                  = panel;
    c[ImGuiCol_TabHovered]           = accentH;
    c[ImGuiCol_TabActive]            = accentA;
    c[ImGuiCol_PlotLines]            = accentH;
    c[ImGuiCol_PlotLinesHovered]     = accent;
    c[ImGuiCol_PlotHistogram]        = accentH;
    c[ImGuiCol_PlotHistogramHovered] = accent;
    c[ImGuiCol_TextSelectedBg]       = ImVec4(accent.x, accent.y, accent.z, 0.45f);
}

// ----------------------------------------------------------------------------
//  Map list helpers
// ----------------------------------------------------------------------------
static void ImGui_RefreshMapListUI()
{
    g_Gen.RefreshMapList();
    s_MapList = g_Gen.GetAvailableMaps();
    if (s_MapListSel >= (int)s_MapList.size()) s_MapListSel = 0;
}

static void ImGui_DoNewMap(int W, int H)
{
    std::string n = s_MapName[0] ? s_MapName : "untitled";
    g_Gen.NewMap(n, W, H, 1.f, 2.0f);
    g_Undo.clear();
    g_GR.UploadFullHeightmap(g_Gen.GetCurrentMap());
    g_GrassW = W; g_GrassH = H;
    g_GrassMask.assign((size_t)W * H * kSplatCount * 4, 0);
    GrassDirtyClear();
    g_SplatLocked = false;
    g_ExternalSplatPath.clear();
    g_GR.EnsureSplat(W, H);
    g_GR.UploadFullSplat();
    ResetCamera();
    char msg[96]; sprintf_s(msg, "Map created %dx%d", W, H);
    SetStatus(msg);
    InvalidateRect(g_hCanvas, nullptr, FALSE);
}

static void ImGui_DoLoadSelected()
{
    if (s_MapListSel < 0 || s_MapListSel >= (int)s_MapList.size()) return;
    const std::string& name = s_MapList[s_MapListSel];
    if (g_Gen.LoadMap(name)) {
        g_Undo.clear();
        auto& m = g_Gen.GetCurrentMap();
        g_GR.UploadFullHeightmap(m);
        g_GrassW = m.Width; g_GrassH = m.Height;
        g_GrassMask.assign((size_t)g_GrassW * g_GrassH * kSplatCount * 4, 0);
        GrassDirtyClear();
        g_SplatLocked = false;
        g_ExternalSplatPath.clear();
        g_GR.EnsureSplat(g_GrassW, g_GrassH);
        g_GR.UploadFullSplat();
        strcpy_s(s_MapName, sizeof(s_MapName), name.c_str());
        s_MapW = m.Width; s_MapH = m.Height;
        ResetCamera();
        SetStatus("Loaded");
        InvalidateRect(g_hCanvas, nullptr, FALSE);
    } else {
        SetStatus(g_Gen.GetLastError().c_str());
    }
}

static void ImGui_DoSaveMap()
{
    if (!g_Gen.HasMap()) { SetStatus("No map to save"); return; }
    if (s_MapName[0]) {
        auto& mm = g_Gen.GetCurrentMapMutable();
        if (mm.Name != s_MapName) mm.Name = s_MapName;
    }
    // NOTE: never call MessageBoxA from here. This function is invoked from an
    // ImGui button handler, i.e. between ImGui::NewFrame() and ImGui::Render().
    // MessageBox pumps the Win32 message loop, which re-fires WM_PAINT on the
    // canvas and re-enters ImGui_ImplDX11_NewFrame() while a frame is already
    // in flight -> assertion / silent crash. Save always overwrites instead.
    bool ok = g_Gen.SaveMap(true);
    if (ok) {
        ImGui_RefreshMapListUI();
        char st[160]; sprintf_s(st, "Saved: %s", g_Gen.GetCurrentMap().Name.c_str());
        SetStatus(st);
    } else {
        std::string err = g_Gen.GetLastError();
        if (err.empty()) err = "(unknown error - check Maps directory permissions)";
        char st[320]; sprintf_s(st, "Save FAILED: %s", err.c_str());
        SetStatus(st);
    }
}

// ----------------------------------------------------------------------------
//  Small helpers for the brush button grid
// ----------------------------------------------------------------------------
static const char* s_BrushNames[] = {
    "Raise", "Lower", "Smooth", "Lake", "Mountain", "River", "Road",
    "Plateau", "PlateauLift", "Flatten", "Noise"
};

static bool BrushTileButton(const char* label, BrushKind kind, float w)
{
    bool active = (g_Brush == kind);
    if (active) {
        ImGui::PushStyleColor(ImGuiCol_Button,        ImVec4(0.23f, 0.45f, 0.85f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.32f, 0.55f, 0.95f, 1.00f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,  ImVec4(0.18f, 0.38f, 0.78f, 1.00f));
    }
    bool clicked = ImGui::Button(label, ImVec2(w, 28));
    if (active) ImGui::PopStyleColor(3);
    if (clicked) {
        char st[64]; sprintf_s(st, "Brush: %s", BrushKindName(kind));
        SetActiveBrush(kind, st);
    }
    return clicked;
}

static void Tooltip(const char* t)
{
    if (ImGui::IsItemHovered()) {
        ImGui::BeginTooltip();
        ImGui::TextUnformatted(t);
        ImGui::EndTooltip();
    }
}

// Compute slope (degrees) at pixel (sx,sy) using central differences.
static float SampleSlopeDeg(int sx, int sy)
{
    if (!g_Gen.HasMap()) return 0.f;
    auto& m = g_Gen.GetCurrentMap();
    sx = std::clamp(sx, 1, m.Width  - 2);
    sy = std::clamp(sy, 1, m.Height - 2);
    float cs = std::max(1e-4f, m.CellSize);
    float hL = m.Heightmap[(size_t)sy * m.Width + (sx-1)];
    float hR = m.Heightmap[(size_t)sy * m.Width + (sx+1)];
    float hD = m.Heightmap[(size_t)(sy-1) * m.Width + sx];
    float hU = m.Heightmap[(size_t)(sy+1) * m.Width + sx];
    float dx = (hR - hL) / (2.f * cs);
    float dy = (hU - hD) / (2.f * cs);
    float ny = 1.f / std::sqrt(1.f + dx*dx + dy*dy);
    float deg = std::acos(std::clamp(ny, -1.f, 1.f)) * 57.2957795f;
    return deg;
}

// ----------------------------------------------------------------------------
//  Top toolbar
// ----------------------------------------------------------------------------
static float DrawTopToolbar()
{
    ImGuiIO& io = ImGui::GetIO();
    const float toolbarH = 42.0f;

    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(io.DisplaySize.x, toolbarH), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10, 6));

    ImGui::Begin("##TopToolbar", nullptr,
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);

    auto tb = [](const char* lbl, bool enabled = true) -> bool {
        if (!enabled) ImGui::BeginDisabled();
        bool r = ImGui::Button(lbl, ImVec2(0, 28));
        if (!enabled) ImGui::EndDisabled();
        return r;
    };

    if (tb("New"))         { ImGui_DoNewMap(s_MapW, s_MapH); }
    ImGui::SameLine();
    if (tb("Open"))        { ImGui_RefreshMapListUI(); ImGui_DoLoadSelected(); }
    ImGui::SameLine();
    if (tb("Save"))        { ImGui_DoSaveMap(); }
    ImGui::SameLine(); ImGui::TextDisabled(" | "); ImGui::SameLine();
    if (tb("Undo", !g_Undo.empty())) { DoUndo(); }
    ImGui::SameLine();
    if (tb("Redo", false)) {} // reserved
    ImGui::SameLine(); ImGui::TextDisabled(" | "); ImGui::SameLine();
    if (tb("Smooth All"))  { DoSmoothAll(); }
    ImGui::SameLine();
    if (tb("Fill Grass"))  { DoFillGrass(); }
    ImGui::SameLine();
    if (tb("Reset Camera")){ ResetCamera(); }

    // Right-aligned: Settings, About
    float winW = ImGui::GetWindowWidth();
    float rightW = 170.f;
    ImGui::SameLine(winW - rightW);
    if (tb("Settings"))    { DeferAction([]{ ShowSettingsDialog(); }); }
    ImGui::SameLine();
    if (tb("About"))       { s_ShowAbout = true; }

    ImGui::End();
    ImGui::PopStyleVar(3);
    return toolbarH;
}

// ----------------------------------------------------------------------------
//  Bottom status bar
// ----------------------------------------------------------------------------
static float DrawStatusBar()
{
    ImGuiIO& io = ImGui::GetIO();
    const float h = 26.0f;
    ImGui::SetNextWindowPos(ImVec2(0, io.DisplaySize.y - h), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(io.DisplaySize.x, h), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10, 4));

    ImGui::Begin("##StatusBar", nullptr,
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);

    if (g_Gen.HasMap()) {
        auto& m = g_Gen.GetCurrentMap();
        int cs = std::max(1, g_Gen.GetChunkSize());
        ImGui::Text("Map: %s", m.Name.c_str());
        ImGui::SameLine(); ImGui::TextDisabled("|"); ImGui::SameLine();
        ImGui::Text("Size: %d x %d", m.Width, m.Height);
        ImGui::SameLine(); ImGui::TextDisabled("|"); ImGui::SameLine();
        ImGui::Text("Vertices: %d", m.Width * m.Height);
        ImGui::SameLine(); ImGui::TextDisabled("|"); ImGui::SameLine();
        ImGui::Text("Chunks: %d x %d", (m.Width + cs - 1)/cs, (m.Height + cs - 1)/cs);
    } else {
        ImGui::TextDisabled("No map loaded - choose a preset and click New");
    }

    // Right-aligned brush + FPS
    char right[160];
    sprintf_s(right, "Brush: %s   |   Size: %d   |   Strength: %.2f   |   FPS: %.0f",
        BrushKindName(g_Brush), g_BrushSize, g_BrushStrength, io.Framerate);
    float tw = ImGui::CalcTextSize(right).x;
    ImGui::SameLine(ImGui::GetWindowWidth() - tw - 12);
    ImGui::TextUnformatted(right);

    ImGui::End();
    ImGui::PopStyleVar(3);
    return h;
}

// ----------------------------------------------------------------------------
//  Brush info overlay (top-right)
// ----------------------------------------------------------------------------
static void DrawBrushInfoOverlay(float topY, float rightX)
{
    const float w = 250.f;
    ImGui::SetNextWindowPos(ImVec2(rightX - w - 12, topY + 12), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(w, 0), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10, 8));
    ImGui::Begin("Brush Info", nullptr,
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoFocusOnAppearing);

    if (g_PickValid && g_Gen.HasMap()) {
        auto& m = g_Gen.GetCurrentMap();
        int sx = std::clamp((int)g_PickX, 0, m.Width  - 1);
        int sy = std::clamp((int)g_PickY, 0, m.Height - 1);
        float h = m.Sample(sx, sy);
        float slope = SampleSlopeDeg(sx, sy);

        ImGui::Text("Position");  ImGui::SameLine(90); ImGui::Text("X: %.1f  Y: %.1f", g_PickX, g_PickY);
        ImGui::Text("Height");    ImGui::SameLine(90); ImGui::Text("%.2f", h);
        ImGui::Text("Slope");     ImGui::SameLine(90); ImGui::Text("%.1f deg", slope);
        ImGui::Text("Layer");     ImGui::SameLine(90); ImGui::Text("%d", g_ActiveLayer);
        ImGui::Text("Texture");   ImGui::SameLine(90);
        ImGui::TextUnformatted(g_LayerHasTex[g_ActiveLayer] ? g_LayerFile[g_ActiveLayer].c_str() : "<empty>");
    } else {
        ImGui::TextDisabled("Hover terrain to inspect");
    }

    ImGui::End();
    ImGui::PopStyleVar();
}

// ----------------------------------------------------------------------------
//  Minimap overlay (top-right, above brush info)
// ----------------------------------------------------------------------------
static void DrawMinimap(float topY, float rightX)
{
    if (!g_ShowMinimap || !g_Gen.HasMap()) return;
    const float w = 200.f;
    const float h = 200.f;
    ImGui::SetNextWindowPos(ImVec2(rightX - w - 12, topY + 12), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("##Minimap", nullptr,
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p0 = ImGui::GetWindowPos();
    ImVec2 p1 = ImVec2(p0.x + w, p0.y + h);
    dl->AddRectFilled(p0, p1, IM_COL32(28, 32, 38, 230), 6.f);
    dl->AddRect(p0, p1, IM_COL32(60, 100, 180, 220), 6.f, 0, 1.5f);

    auto& m = g_Gen.GetCurrentMap();
    // Camera target marker
    float u = std::clamp(g_Cam.STarget.x / (m.Width  * m.CellSize), 0.f, 1.f);
    float v = std::clamp(g_Cam.STarget.z / (m.Height * m.CellSize), 0.f, 1.f);
    ImVec2 cp(p0.x + u * w, p0.y + v * h);
    dl->AddCircleFilled(cp, 4.f, IM_COL32(80, 160, 255, 255));
    dl->AddCircle(cp, 7.f, IM_COL32(80, 160, 255, 180), 0, 1.5f);

    // Brush pick marker
    if (g_PickValid) {
        float pu = std::clamp(g_PickX / (float)m.Width,  0.f, 1.f);
        float pv = std::clamp(g_PickY / (float)m.Height, 0.f, 1.f);
        ImVec2 bp(p0.x + pu * w, p0.y + pv * h);
        dl->AddCircle(bp, 5.f, IM_COL32(255, 220, 60, 230), 0, 1.5f);
    }

    // Title
    dl->AddText(ImVec2(p0.x + 8, p0.y + 6), IM_COL32(200, 210, 220, 220), "MINIMAP");

    ImGui::End();
    ImGui::PopStyleVar();
}

// ----------------------------------------------------------------------------
//  Left panel: collapsible sections matching the mockup.
// ----------------------------------------------------------------------------
static void Section_Map()
{
    if (!ImGui::CollapsingHeader("MAP", ImGuiTreeNodeFlags_DefaultOpen)) return;

    ImGui::PushItemWidth(-1);
    ImGui::TextDisabled("Map Name");
    ImGui::InputText("##mapname", s_MapName, IM_ARRAYSIZE(s_MapName));

    ImGui::TextDisabled("Preset");
    const char* presets[] = { "Custom", "256 x 256", "512 x 512", "1024 x 1024", "2048 x 2048", "4096 x 4096" };
    if (ImGui::Combo("##preset", &s_MapPresetSel, presets, IM_ARRAYSIZE(presets))) {
        int sizes[] = { 0, 256, 512, 1024, 2048, 4096 };
        if (s_MapPresetSel > 0) {
            s_MapW = s_MapH = sizes[s_MapPresetSel];
        }
    }

    ImGui::TextDisabled("Width");
    if (ImGui::SliderInt("##w", &s_MapW, 64, 4096)) s_MapPresetSel = 0;
    ImGui::TextDisabled("Height");
    if (ImGui::SliderInt("##h", &s_MapH, 64, 4096)) s_MapPresetSel = 0;
    ImGui::PopItemWidth();

    ImGui::Spacing();
    ImGui::TextDisabled("Saved Maps  (click to load)");
    ImGui::PushItemWidth(-1);
    const char* preview = s_MapList.empty()
        ? "<no saved maps - click Refresh>"
        : ((s_MapListSel >= 0 && s_MapListSel < (int)s_MapList.size())
            ? s_MapList[s_MapListSel].c_str() : "<select>");
    if (ImGui::BeginCombo("##maps", preview)) {
        if (s_MapList.empty()) {
            ImGui::TextDisabled("(empty - press Refresh)");
        } else {
            for (int i = 0; i < (int)s_MapList.size(); ++i) {
                bool sel = (i == s_MapListSel);
                if (ImGui::Selectable(s_MapList[i].c_str(), sel)) {
                    s_MapListSel = i;
                    ImGui_DoLoadSelected();   // auto-load on click
                }
                if (sel) ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    ImGui::PopItemWidth();

    ImGui::Spacing();
    float bw = (ImGui::GetContentRegionAvail().x - 8 * 3) / 4.0f;
    if (ImGui::Button("Create", ImVec2(bw, 24))) ImGui_DoNewMap(s_MapW, s_MapH); ImGui::SameLine();
    if (ImGui::Button("Save",   ImVec2(bw, 24))) ImGui_DoSaveMap();              ImGui::SameLine();
    if (ImGui::Button("Load",   ImVec2(bw, 24))) ImGui_DoLoadSelected();         ImGui::SameLine();
    if (ImGui::Button("Refresh",ImVec2(bw, 24))) ImGui_RefreshMapListUI();

    ImGui::Spacing();
    float ew = (ImGui::GetContentRegionAvail().x - 8 * 3) / 4.0f;
    if (ImGui::Button("Export R16",   ImVec2(ew, 24))) DeferAction([]{ ExportR16(); });          ImGui::SameLine();
    if (ImGui::Button("Export Pack",  ImVec2(ew, 24))) DeferAction([]{ ExportMapPack(); });      ImGui::SameLine();
    if (ImGui::Button("Export Normal",ImVec2(ew, 24))) DeferAction([]{ ExportNormalsNRM(); });   ImGui::SameLine();
    if (ImGui::Button("Export Slope", ImVec2(ew, 24))) DeferAction([]{ ExportSlopeR8File(); });

    ImGui::Spacing();
    if (ImGui::Button("Load Splat...", ImVec2(-1, 24))) DeferAction([]{ DoLoadSplatDialog(); });
    if (g_SplatLocked && !g_ExternalSplatPath.empty()) {
        ImGui::TextDisabled("Splat: %s", g_ExternalSplatPath.c_str());
    }
}

static void Section_Brush()
{
    if (!ImGui::CollapsingHeader("BRUSH", ImGuiTreeNodeFlags_DefaultOpen)) return;

    ImGui::TextUnformatted("Active:"); ImGui::SameLine();
    ImGui::TextColored(ImVec4(0.32f, 0.78f, 0.45f, 1.0f), "%s", BrushKindName(g_Brush));

    float avail = ImGui::GetContentRegionAvail().x;
    float bw = (avail - 6 * 3) / 4.0f;

    BrushTileButton("Raise",       BrushKind::Raise,       bw); ImGui::SameLine();
    BrushTileButton("Lower",       BrushKind::Lower,       bw); ImGui::SameLine();
    BrushTileButton("Smooth",      BrushKind::Smooth,      bw); ImGui::SameLine();
    BrushTileButton("Lake",        BrushKind::Lake,        bw);

    BrushTileButton("Mountain",    BrushKind::Mountain,    bw); ImGui::SameLine();
    BrushTileButton("River",       BrushKind::River,       bw); ImGui::SameLine();
    BrushTileButton("Road",        BrushKind::Road,        bw); ImGui::SameLine();
    BrushTileButton("Plateau",     BrushKind::Plateau,     bw);

    BrushTileButton("Lift",        BrushKind::PlateauLift, bw); ImGui::SameLine();
    BrushTileButton("Flatten",     BrushKind::Flatten,     bw); ImGui::SameLine();
    BrushTileButton("Noise",       BrushKind::Noise,       bw); ImGui::SameLine();
    BrushTileButton("Erode",       BrushKind::Erode,       bw);

    BrushTileButton("Terrace",     BrushKind::Terrace,     bw); ImGui::SameLine();
    BrushTileButton("Ridge",       BrushKind::Ridge,       bw); ImGui::SameLine();
    ImGui::Dummy(ImVec2(bw, 28));                                ImGui::SameLine();
    ImGui::Dummy(ImVec2(bw, 28));

    ImGui::Spacing();
    ImGui::PushItemWidth(-1);
    const char* shapes[] = { "Circle", "Square", "Diamond", "Ellipse", "Trapezoid" };
    int shp = (int)g_BrushShape;
    ImGui::TextDisabled("Shape");
    if (ImGui::Combo("##shape", &shp, shapes, IM_ARRAYSIZE(shapes))) g_BrushShape = (BrushShape)shp;

    ImGui::TextDisabled("Size");
    ImGui::SliderInt("##size", &g_BrushSize, 1, 128);
    ImGui::TextDisabled("Strength");
    ImGui::SliderFloat("##str", &g_BrushStrength, 0.f, 1.f, "%.2f");
    ImGui::TextDisabled("Target Height");
    ImGui::SliderFloat("##tgt", &g_BrushTarget, -10.f, 10.f, "%.2f");
    ImGui::PopItemWidth();

    if (ImGui::Button("Pick Target (ALT+Click)", ImVec2(-1, 22))) {
        SetStatus("ALT+Click on terrain to pick target height");
    }
}

static void Section_ToolOptions()
{
    if (!ImGui::CollapsingHeader("TOOL OPTIONS", ImGuiTreeNodeFlags_DefaultOpen)) return;

    ImGui::PushItemWidth(-1);
    ImGui::TextDisabled("Falloff");
    ImGui::SliderFloat("##fall", &g_ToolParams.Falloff, 0.f, 1.f, "%.2f");

    if (g_Brush == BrushKind::Noise || g_Brush == BrushKind::Mountain) {
        ImGui::TextDisabled("Noise Amplitude");
        ImGui::SliderFloat("##noiseA", &g_ToolParams.NoiseAmplitude, 0.f, 4.f, "%.2f");
        ImGui::TextDisabled("Noise Frequency");
        ImGui::SliderFloat("##noiseF", &g_ToolParams.NoiseFrequency, 0.005f, 1.f, "%.3f");
    }
    if (g_Brush == BrushKind::Mountain) {
        ImGui::TextDisabled("Mountain Peak Strength");
        ImGui::SliderFloat("##mpk", &g_ToolParams.MountainPeakStrength, 0.1f, 5.f, "%.2f");
        ImGui::TextDisabled("Mountain Falloff Curve");
        ImGui::SliderFloat("##mfc", &g_ToolParams.MountainFalloffCurve, 0.5f, 4.f, "%.2f");
    }
    if (g_Brush == BrushKind::Plateau || g_Brush == BrushKind::PlateauLift) {
        ImGui::TextDisabled("Plateau Edge Softness");
        ImGui::SliderFloat("##pes", &g_ToolParams.PlateauEdgeSoftness, 0.f, 1.f, "%.2f");
    }
    if (g_Brush == BrushKind::Road) {
        ImGui::TextDisabled("Road Width");
        ImGui::SliderFloat("##rw", &g_ToolParams.RoadWidth, 0.1f, 4.f, "%.2f");
        ImGui::TextDisabled("Road Edge Softness");
        ImGui::SliderFloat("##res", &g_ToolParams.RoadEdgeSoftness, 0.f, 1.f, "%.2f");
    }
    if (g_Brush == BrushKind::River) {
        ImGui::TextDisabled("River Width");
        ImGui::SliderFloat("##riw", &g_ToolParams.RiverWidth, 0.1f, 4.f, "%.2f");
        ImGui::TextDisabled("River Depth");
        ImGui::SliderFloat("##rid", &g_ToolParams.RiverDepth, 0.05f, 4.f, "%.2f");
        ImGui::TextDisabled("River Bank Softness");
        ImGui::SliderFloat("##rib", &g_ToolParams.RiverBankSoftness, 0.f, 1.f, "%.2f");
    }
    if (g_Brush == BrushKind::Lake) {
        ImGui::TextDisabled("Lake Radius");
        ImGui::SliderFloat("##lr", &g_ToolParams.LakeRadius, 0.1f, 4.f, "%.2f");
        ImGui::TextDisabled("Lake Depth");
        ImGui::SliderFloat("##ld", &g_ToolParams.LakeDepth, 0.05f, 4.f, "%.2f");
        ImGui::TextDisabled("Lake Basin Softness");
        ImGui::SliderFloat("##lb", &g_ToolParams.LakeBasinSoftness, 0.f, 1.f, "%.2f");
    }
    if (g_Brush == BrushKind::Erode) {
        ImGui::TextDisabled("Iterations");
        ImGui::SliderInt  ("##eit", &g_ToolParams.ErodeIterations, 1, 32);
        ImGui::TextDisabled("Talus Angle  (steep -> moves)");
        ImGui::SliderFloat("##eta", &g_ToolParams.TalusAngle, 0.05f, 1.f, "%.2f");
        ImGui::TextDisabled("Erosion Rate");
        ImGui::SliderFloat("##erate", &g_ToolParams.ErodeRate, 0.f, 1.f, "%.2f");
    }
    if (g_Brush == BrushKind::Terrace) {
        ImGui::TextDisabled("Step Height (world units)");
        ImGui::SliderFloat("##tstep", &g_ToolParams.TerraceStep, 0.05f, 16.f, "%.2f");
        ImGui::TextDisabled("Cliff Sharpness  (0=ramp, 1=cliff)");
        ImGui::SliderFloat("##tsharp", &g_ToolParams.TerraceSharpness, 0.f, 1.f, "%.2f");
    }
    if (g_Brush == BrushKind::Ridge) {
        ImGui::TextDisabled("Crest Height");
        ImGui::SliderFloat("##rh", &g_ToolParams.RidgeHeight, 0.1f, 4.f, "%.2f");
        ImGui::TextDisabled("Crest Width");
        ImGui::SliderFloat("##rw", &g_ToolParams.RidgeWidth, 0.1f, 4.f, "%.2f");
        ImGui::TextDisabled("Roughness  (ridged-noise mix)");
        ImGui::SliderFloat("##rr", &g_ToolParams.RidgeRoughness, 0.f, 1.f, "%.2f");
    }
    ImGui::PopItemWidth();
}

static void Section_View()
{
    if (!ImGui::CollapsingHeader("VIEW", ImGuiTreeNodeFlags_DefaultOpen)) return;

    ImGui::Checkbox("Wireframe (F2)",        &g_Wireframe);
    ImGui::Checkbox("Show Minimap",          &g_ShowMinimap);
    ImGui::Checkbox("Tessellation LOD (F3)", &g_Tessellation);
    ImGui::Checkbox("Chunk Grid Overlay",    &g_ChunkGrid);
    ImGui::Checkbox("Auto-smooth strokes",   &g_AutoSmoothStrokes);
    Tooltip("On mouse-up, runs one gentle smoothing pass over just the\n"
            "stroke's footprint. Removes the per-dab spikes that show up\n"
            "as 'protrusions' in-game without softening the silhouette.");

    ImGui::PushItemWidth(-1);
    ImGui::TextDisabled("Debug Mode");
    ImGui::Combo("##dbg", &g_DebugMode, "Off\0Height Bands\0Slope Shading\0");

    ImGui::TextDisabled("Player Scale");
    ImGui::SliderFloat("##pscl", &g_PlayerScale, 0.001f, 0.1f, "%.4f");
    ImGui::TextDisabled("Water Level");
    ImGui::SliderFloat("##wl", &g_WaterLevel, -10.f, 10.f, "%.2f");
    ImGui::PopItemWidth();

    ImGui::Spacing();
    float bw = (ImGui::GetContentRegionAvail().x - 8 * 2) / 3.0f;
    if (ImGui::Button("Reset Camera", ImVec2(bw, 24))) ResetCamera(); ImGui::SameLine();
    if (ImGui::Button("Smooth All",   ImVec2(bw, 24))) DoSmoothAll(); ImGui::SameLine();
    if (ImGui::Button("Fill Grass",   ImVec2(bw, 24))) DoFillGrass();
}

static void Section_TerrainTexture()
{
    if (!ImGui::CollapsingHeader("TERRAIN TEXTURE", ImGuiTreeNodeFlags_DefaultOpen)) return;

    if (g_SplatLocked) {
        ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.20f, 1.0f),
            "External splat loaded. Splat editing locked.");
    }

    ImGui::PushItemWidth(-1);
    ImGui::TextDisabled("Active Layer");
    ImGui::SliderInt("##actlyr", &g_ActiveLayer, 0, kMaxLayers - 1);

    ImGui::TextDisabled("Texture Library");
    if (s_TexLibSel >= (int)g_TexNames.size()) s_TexLibSel = 0;
    const char* preview = g_TexNames.empty() ? "<no textures found>"
                          : g_TexNames[s_TexLibSel].c_str();
    if (ImGui::BeginCombo("##texlib", preview)) {
        for (int i = 0; i < (int)g_TexNames.size(); ++i) {
            bool sel = (i == s_TexLibSel);
            if (ImGui::Selectable(g_TexNames[i].c_str(), sel)) {
                s_TexLibSel = i;
                g_SelectedTexName = g_TexNames[i];
            }
            if (sel) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    ImGui::PopItemWidth();

    float bw = (ImGui::GetContentRegionAvail().x - 8) / 2.0f;
    if (ImGui::Button("Refresh", ImVec2(bw, 22))) ScanTextures();
    ImGui::SameLine();
    if (ImGui::Button("Assign to Layer", ImVec2(bw, 22))) {
        if (g_SelectedTexName.empty() && !g_TexNames.empty())
            g_SelectedTexName = g_TexNames[s_TexLibSel];
        DoAssignLayer(g_ActiveLayer, g_SelectedTexName);
    }

    ImGui::PushItemWidth(-1);
    ImGui::TextDisabled("Tile (world units / repeat)");
    ImGui::SliderFloat("##tile", &g_LayerTile[g_ActiveLayer], 0.5f, 256.f, "%.1f");
    ImGui::PopItemWidth();

    ImGui::Spacing();
    ImGui::TextDisabled("Current Layer File:");
    ImGui::TextWrapped("%s", g_LayerHasTex[g_ActiveLayer]
        ? g_LayerFile[g_ActiveLayer].c_str() : "<empty>");
}

static void Section_Actions()
{
    if (!ImGui::CollapsingHeader("ACTIONS", ImGuiTreeNodeFlags_DefaultOpen)) return;

    float bw = (ImGui::GetContentRegionAvail().x - 8) / 2.0f;
    if (ImGui::Button("Undo (Ctrl+Z)", ImVec2(bw, 24))) DoUndo();
    ImGui::SameLine();
    ImGui::Checkbox("Autosave 60s", &g_AutosaveEnabled);

    if (ImGui::Button("Save Settings", ImVec2(bw, 24))) SaveSettings();
    ImGui::SameLine();
    if (ImGui::Button("Open Settings", ImVec2(bw, 24))) DeferAction([]{ ShowSettingsDialog(); });

    if (s_ExportDirBuf[0] == 0 && !g_ExportDir.empty())
        strcpy_s(s_ExportDirBuf, sizeof(s_ExportDirBuf), g_ExportDir.c_str());

    ImGui::PushItemWidth(-1);
    ImGui::TextDisabled("Export Folder");
    if (ImGui::InputText("##exp", s_ExportDirBuf, IM_ARRAYSIZE(s_ExportDirBuf),
                         ImGuiInputTextFlags_EnterReturnsTrue)) {
        g_ExportDir = s_ExportDirBuf;
        SaveSettings();
    }
    ImGui::PopItemWidth();

    if (ImGui::Button("Apply Export Folder", ImVec2(-1, 22))) {
        g_ExportDir = s_ExportDirBuf;
        SaveSettings();
        SetStatus("Export folder updated");
    }
}

// ----------------------------------------------------------------------------
//  About modal
// ----------------------------------------------------------------------------
static void DrawAboutModal()
{
    if (s_ShowAbout) {
        ImGui::OpenPopup("About##abt");
        s_ShowAbout = false;
    }
    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("About##abt", nullptr,
        ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::TextColored(ImVec4(0.32f, 0.55f, 0.95f, 1.f), "Homec Terrain Editor");
        ImGui::Separator();
        ImGui::Text("GPU-accelerated D3D11 terrain editor");
        ImGui::Text("with Dear ImGui front-end.");
        ImGui::Spacing();
        ImGui::TextDisabled("Hotkeys: Q/W/E raise/lower/smooth, R lake, T mountain,");
        ImGui::TextDisabled("Y river, U road, P/L plateau/lift, F flatten, N noise.");
        ImGui::TextDisabled("F2 wireframe, F3 tessellation, F4/F5 debug views.");
        ImGui::TextDisabled("Ctrl+Z undo. ALT+Click pick target height.");
        ImGui::Spacing();
        if (ImGui::Button("Close", ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

// ----------------------------------------------------------------------------
//  Top-level UI entry
// ----------------------------------------------------------------------------
void DrawEditorUI()
{
    if (!s_StyleApplied) {
        ApplyEditorStyle();
        s_StyleApplied = true;
    }
    if (s_FirstFrame) {
        ImGui_RefreshMapListUI();
        s_FirstFrame = false;
    }

    ImGuiIO& io = ImGui::GetIO();

    float toolbarH = DrawTopToolbar();
    float statusH  = DrawStatusBar();

    // ---- Left panel ----
    const float panelW = 340.f;
    float panelY = toolbarH;
    float panelH = io.DisplaySize.y - toolbarH - statusH;

    ImGui::SetNextWindowPos(ImVec2(0, panelY), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(panelW, panelH), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);

    ImGui::Begin("##LeftPanel", nullptr,
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);

    Section_Map();
    Section_Brush();
    Section_ToolOptions();
    Section_View();
    Section_TerrainTexture();
    Section_Actions();

    ImGui::End();
    ImGui::PopStyleVar();

    // ---- Overlays anchored to the right edge of the canvas area ----
    float rightX = io.DisplaySize.x;
    DrawMinimap(panelY, rightX);
    // Brush info goes BELOW the minimap when minimap is visible.
    float biTop = panelY + (g_ShowMinimap && g_Gen.HasMap() ? 220.f : 0.f);
    DrawBrushInfoOverlay(biTop, rightX);

    DrawAboutModal();
}
