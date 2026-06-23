// =====================================================================================
//  DrawEditorUI.inl
//  Polished Dear ImGui front-end for Homec.TerrainEditor.
//  Included once from main.cpp (single-translation-unit). Owns nothing but UI state.
// =====================================================================================

#include <functional>
#include <filesystem>
#include <nlohmann/json.hpp>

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
static char  s_MapName[128]  = "OakHollow";
static int   s_MapW          = 512;
static int   s_MapH          = 512;
static int   s_MapPresetSel  = 2;          // 0=custom, 1=256, 2=512, 3=1024, 4=2048, 5=4096
static bool  s_NewMapIslandGenerator = true;
static int   s_IslandPresetSel       = 0;  // 0=random, 1=lagoon, 2=rocky, 3=atoll, 4=twin cove
static int   s_IslandSeed            = 0;  // 0 means timer-random

// Heightmap (vertex) resolution is decoupled from world size so big maps can
// keep a tight cell size and avoid the blocky raise look. Default index 2 ->
// 2049 (1 m cell on a 2 km map).
static const int s_MapResOptions[]   = { 513, 1025, 2049, 4097 };
static const int s_MapResOptionCount = (int)(sizeof(s_MapResOptions) / sizeof(s_MapResOptions[0]));
static int       s_MapResSel         = 2;
static std::vector<std::string> s_MapList;
static int   s_MapListSel    = 0;
static char  s_ExportDirBuf[260] = "";
static char  s_SplatPathBuf[260] = "";
static int   s_TexLibSel     = 0;
static bool  s_StyleApplied  = false;
static bool  s_FirstFrame    = true;
static bool  s_ShowAbout     = false;

static void OpenNewMapModal();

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

// World size (in metres) -> heightmap (vertex) grid is driven by s_MapResSel.
// Cell size is computed so that worldSize == (gridN - 1) * cellSize.
static void ImGui_DoNewMap(int worldW, int worldH)
{
    std::string n = s_MapName[0] ? s_MapName : "untitled";

    int resIdx = (s_MapResSel < 0) ? 0 : (s_MapResSel >= s_MapResOptionCount ? s_MapResOptionCount - 1 : s_MapResSel);
    int gridN  = s_MapResOptions[resIdx];
    int W      = gridN;
    int H      = gridN;
    float csX  = (float)worldW / std::max(1, gridN - 1);
    float csZ  = (float)worldH / std::max(1, gridN - 1);
    float cell = (csX + csZ) * 0.5f;

    g_Gen.NewMap(n, W, H, cell, 2.0f);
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
    char msg[160];
    sprintf_s(msg, "Map created %dm x %dm  |  grid %dx%d  |  cell %.2f m",
              worldW, worldH, W, H, cell);
    SetStatus(msg);
    if (cell > 2.0f) {
        OutputDebugStringA(("[TerrainEditor] Warning: Cell size is high (" +
            std::to_string(cell) + " m). Terrain sculpting may look blocky."
            " Use higher heightmap resolution.\n").c_str());
    }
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

// ----------------------------------------------------------------------------
//  Import: bring a map from outside the editor's Maps folder into the editor.
//
//  Two formats supported via the same picker:
//    1. *.map        - native TerrainGenerator JSON (just copied in).
//    2. *.json       - Renderer-style map.json (Homec.Renderer/assets/Maps/<X>/map.json).
//                       The referenced heightmap PNG is decoded (8/16-bit gray,
//                       mirroring Homec.Renderer/Terrain.cpp::ReadHeightmapPixels)
//                       and converted into a fresh .map file:
//                          Width  / Height  = PNG size
//                          CellSize         = terrain.worldScale (default 1)
//                          BaseHeight       = 0
//                          Heightmap[i]     = (pixel/maxVal) * terrain.heightScale
//                       This way the in-editor terrain matches what the
//                       Renderer is rendering at runtime.
//
//  All Win32 modal calls go through DeferAction (see top-of-file rationale).
// ----------------------------------------------------------------------------

// Read a grayscale PNG into a normalized [0..1] float array. Honours 16-bit
// gray when present (matches Renderer's heightmap decoder so we don't lose
// vertical resolution on imported terrain).
static bool LoadHeightmapPngToFloats(const std::wstring& path,
                                     std::vector<float>& out, int& outW, int& outH)
{
    ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr,
        CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) return false;

    ComPtr<IWICBitmapDecoder> dec;
    if (FAILED(wic->CreateDecoderFromFilename(path.c_str(), nullptr,
        GENERIC_READ, WICDecodeMetadataCacheOnLoad, &dec))) return false;
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(dec->GetFrame(0, &frame))) return false;

    UINT w = 0, h = 0; frame->GetSize(&w, &h);
    outW = (int)w; outH = (int)h;

    WICPixelFormatGUID nativeFmt{};
    frame->GetPixelFormat(&nativeFmt);
    const bool wantsHigh =
        nativeFmt == GUID_WICPixelFormat16bppGray  ||
        nativeFmt == GUID_WICPixelFormat48bppRGB   ||
        nativeFmt == GUID_WICPixelFormat64bppRGBA;

    ComPtr<IWICFormatConverter> conv;
    if (FAILED(wic->CreateFormatConverter(&conv))) return false;
    GUID dstFmt = wantsHigh ? GUID_WICPixelFormat16bppGray : GUID_WICPixelFormat8bppGray;
    if (FAILED(conv->Initialize(frame.Get(), dstFmt,
        WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) return false;

    out.resize((size_t)w * h);
    if (wantsHigh) {
        std::vector<uint16_t> px((size_t)w * h);
        UINT stride = w * sizeof(uint16_t);
        if (FAILED(conv->CopyPixels(nullptr, stride,
            (UINT)(px.size() * sizeof(uint16_t)),
            reinterpret_cast<BYTE*>(px.data())))) return false;
        const float inv = 1.0f / 65535.0f;
        for (size_t i = 0; i < px.size(); ++i) out[i] = px[i] * inv;
    } else {
        std::vector<BYTE> px((size_t)w * h);
        if (FAILED(conv->CopyPixels(nullptr, w, (UINT)px.size(), px.data()))) return false;
        const float inv = 1.0f / 255.0f;
        for (size_t i = 0; i < px.size(); ++i) out[i] = px[i] * inv;
    }
    return true;
}

// Read an arbitrary 8-bit grayscale PNG into a byte buffer (used for splatmap
// + water/walk masks). Always converts to 8bpp gray; 16bpp inputs are scaled
// down because splat weights are stored as bytes anyway.
static bool LoadGrayPngToBytes(const std::wstring& path,
                               std::vector<uint8_t>& out, int& outW, int& outH)
{
    ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr,
        CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) return false;
    ComPtr<IWICBitmapDecoder> dec;
    if (FAILED(wic->CreateDecoderFromFilename(path.c_str(), nullptr,
        GENERIC_READ, WICDecodeMetadataCacheOnLoad, &dec))) return false;
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(dec->GetFrame(0, &frame))) return false;
    UINT w = 0, h = 0; frame->GetSize(&w, &h);
    outW = (int)w; outH = (int)h;
    ComPtr<IWICFormatConverter> conv;
    if (FAILED(wic->CreateFormatConverter(&conv))) return false;
    if (FAILED(conv->Initialize(frame.Get(), GUID_WICPixelFormat8bppGray,
        WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) return false;
    out.assign((size_t)w * h, 0);
    return SUCCEEDED(conv->CopyPixels(nullptr, w, (UINT)out.size(), out.data()));
}

// Convert a Renderer-style map.json (+ its heightmap PNG) into a native .map
// file in the editor's Maps directory. Returns the new map's stem on success.
//
// Round-trip exactness with ExportMapPack:
//   ExportMapPack writes
//     heightScale = (maxH - minH)
//     position.y  = minH
//     PNG pixel   = (h - minH) / heightScale   in [0..1]
//   so the inverse is
//     h = pixel * heightScale + position.y
//   We MUST add position.y here or the imported terrain sits at sea level
//   regardless of how high the original was (this was the "not 1:1" bug).
static bool ConvertRendererMapJson(const std::filesystem::path& jsonPath,
                                   std::string& outStem,
                                   std::string& outErr)
{
    namespace fs = std::filesystem;
    try {
        std::ifstream f(jsonPath);
        if (!f.is_open()) { outErr = "Cannot open " + jsonPath.string(); return false; }
        nlohmann::json j; f >> j;

        // Sensible name fallback: use the parent folder name (HomeTown, OakHollow...)
        // because Renderer maps live one-per-folder.
        std::string name = j.value("name", std::string{});
        if (name.empty()) name = jsonPath.parent_path().filename().string();
        if (name.empty()) name = jsonPath.stem().string();

        if (!j.contains("terrain") || !j["terrain"].is_object()) {
            outErr = "map.json has no 'terrain' object"; return false;
        }
        const auto& tj = j["terrain"];
        std::string heightmapRel = tj.value("heightmap", std::string{});
        if (heightmapRel.empty()) {
            outErr = "terrain.heightmap missing in map.json"; return false;
        }
        const float heightScale = tj.value("heightScale", 1.0f);
        const float worldScale  = tj.value("worldScale", 1.0f);
        // position.y -> base height offset (added back to every sample so the
        // re-imported terrain matches what the Renderer rendered at runtime).
        float posY = 0.0f;
        if (tj.contains("position") && tj["position"].is_array() && tj["position"].size() >= 3) {
            posY = tj["position"][1].get<float>();
        }
        // waterLevel rolls back into the editor so the lake shader matches.
        float waterLevel = tj.value("waterLevel", g_WaterLevel);

        // Rastertek tut. 31 water tuning round-trip. ExportMapPack yazdiysa
        // editor globals'a okuyalim ki "tune-then-test" workflow'u kaybolma-
        // sin. Eski map.json'larda key'ler yoksa default kalir.
        {
            std::string qs = tj.value("waterRTTQuality", std::string{});
            if      (qs == "Low")    g_WaterRTTQualitySel = 0;
            else if (qs == "High")   g_WaterRTTQualitySel = 2;
            else if (qs == "Medium") g_WaterRTTQualitySel = 1;
            // bilinmeyen / yok -> mevcut g_WaterRTTQualitySel korunur

            float s = tj.value("waterReflRefrScale", g_WaterReflRefrScale);
            float l = tj.value("waterReflLerp",      g_WaterReflLerp);
            g_WaterReflRefrScale = std::clamp(s, 0.0f, 1.0f);
            g_WaterReflLerp      = std::clamp(l, 0.0f, 1.0f);
        }

        fs::path heightPath = jsonPath.parent_path() / heightmapRel;
        if (!fs::exists(heightPath)) {
            outErr = "Heightmap PNG not found: " + heightPath.string(); return false;
        }

        std::vector<float> norm;
        int w = 0, h = 0;
        if (!LoadHeightmapPngToFloats(heightPath.wstring(), norm, w, h)) {
            outErr = "Failed to decode heightmap PNG"; return false;
        }
        if (w <= 1 || h <= 1) { outErr = "Heightmap is too small"; return false; }

        // Build a TerrainMap. BaseHeight = posY so any later "reset to base"
        // ops produce the same flat ground the original map was authored at.
        const float cell = (worldScale > 0.f) ? worldScale : 1.0f;
        g_Gen.NewMap(name, w, h, cell, posY);
        auto& m = g_Gen.GetCurrentMapMutable();
        if ((int)m.Heightmap.size() != w * h) m.Heightmap.assign((size_t)w * h, 0.0f);
        // Inverse of the export normalisation. Add posY back so absolute world Y
        // matches the original (1:1 round-trip with ExportMapPack).
        for (size_t i = 0; i < norm.size(); ++i) m.Heightmap[i] = norm[i] * heightScale + posY;
        g_Gen.MarkRegionDirty(0, 0, w - 1, h - 1);
        g_Gen.MarkUnsaved();

        // Apply waterLevel from the JSON so e.g. lakes line up with the
        // exported watermask and the in-editor water shader sits at the same Y.
        g_WaterLevel = waterLevel;

        // Persist immediately so it shows up in the Open list and survives a
        // restart without forcing the user to remember to hit Save.
        if (!g_Gen.SaveMap(true)) {
            outErr = "Imported in memory but save failed: " + g_Gen.GetLastError();
            return false;
        }

        outStem = name;
        return true;
    } catch (const std::exception& e) {
        outErr = std::string("Import failed: ") + e.what();
        return false;
    }
}

// Optional second pass: pull splatmap.png back into the editor's splat mirror
// so painted layers survive an export -> import round-trip. The Renderer's
// splatmap is single-channel grayscale (max of layers 1..9 collapsed), so we
// drop it into editor layer 1 -- this preserves "where" something was painted
// even though we can't recover which of layers 1..9 it originally was.
static void ImportRendererSplatmapIfPresent(const std::filesystem::path& jsonPath)
{
    namespace fs = std::filesystem;
    try {
        std::ifstream f(jsonPath);
        if (!f.is_open()) return;
        nlohmann::json j; f >> j;
        if (!j.contains("terrain") || !j["terrain"].is_object()) return;
        const auto& tj = j["terrain"];
        std::string splatRel = tj.value("splatmap", std::string{});
        if (splatRel.empty()) return;
        fs::path splatPath = jsonPath.parent_path() / splatRel;
        if (!fs::exists(splatPath)) return;

        std::vector<uint8_t> gray;
        int sw = 0, sh = 0;
        if (!LoadGrayPngToBytes(splatPath.wstring(), gray, sw, sh)) return;
        if (g_GrassMask.empty() || sw != g_GrassW || sh != g_GrassH) return;

        // Layer 1 lives in splat block 0, channel 1 (G). Layer 0 (base) gets
        // the inverse so weights still sum to ~1 in the unpainted areas.
        const size_t pixels = (size_t)sw * sh;
        for (size_t i = 0; i < pixels; ++i) {
            uint8_t v = gray[i];
            g_GrassMask[i * 4 + 0] = (uint8_t)(255 - v); // layer 0
            g_GrassMask[i * 4 + 1] = v;                  // layer 1
            g_GrassMask[i * 4 + 2] = 0;                  // layer 2
            g_GrassMask[i * 4 + 3] = 0;                  // layer 3
        }
        GrassDirtyAdd(0, 0, sw, sh);
        g_GR.UploadFullSplat();
    } catch (...) {
        // Silent: splatmap import is best-effort; heights are the must-have.
    }
}

// Refresh editor render-side state after a successful import-and-load. Mirrors
// the post-load bookkeeping in ImGui_DoLoadSelected so callers don't have to
// duplicate it.
static void RefreshAfterImport(const std::string& stem)
{
    auto& m = g_Gen.GetCurrentMap();
    g_Undo.clear();
    g_GR.UploadFullHeightmap(m);
    g_GrassW = m.Width; g_GrassH = m.Height;
    g_GrassMask.assign((size_t)g_GrassW * g_GrassH * kSplatCount * 4, 0);
    GrassDirtyClear();
    g_SplatLocked = false;
    g_ExternalSplatPath.clear();
    g_GR.EnsureSplat(g_GrassW, g_GrassH);
    g_GR.UploadFullSplat();
    strcpy_s(s_MapName, sizeof(s_MapName), stem.c_str());
    s_MapW = m.Width; s_MapH = m.Height;
    ResetCamera();
    InvalidateRect(g_hCanvas, nullptr, FALSE);
}

static void ImGui_DoImportMap()
{
    DeferAction([]{
        char file[MAX_PATH] = "";
        OPENFILENAMEA ofn{ sizeof(ofn) };
        ofn.hwndOwner   = g_hMain;
        // Default filter shows Renderer map.json first since that's the main
        // use-case (importing the bundled assets/Maps/<X>/map.json).
        ofn.lpstrFilter =
            "Renderer map (map.json)\0*.json\0"
            "Homec map (*.map)\0*.map\0"
            "All files\0*.*\0";
        ofn.lpstrFile   = file;
        ofn.nMaxFile    = MAX_PATH;
        ofn.Flags       = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
        ofn.lpstrTitle  = "Import Map (.json from Renderer or .map)";
        if (!GetOpenFileNameA(&ofn)) return;

        namespace fs = std::filesystem;
        try {
            fs::path src(file);
            const std::string& mapsDir = g_Gen.GetMapsDirectory();
            if (mapsDir.empty()) { SetStatus("Maps directory not configured"); return; }
            fs::create_directories(mapsDir);

            const std::string ext = src.extension().string();
            std::string lowerExt; lowerExt.reserve(ext.size());
            for (char c : ext) lowerExt.push_back((char)::tolower((unsigned char)c));

            std::string stem;

            if (lowerExt == ".json") {
                // Renderer map.json -> convert via PNG + heightScale + posY.
                std::string err;
                if (!ConvertRendererMapJson(src, stem, err)) {
                    SetStatus(err.c_str());
                    return;
                }
                ImGui_RefreshMapListUI();
                for (int i = 0; i < (int)s_MapList.size(); ++i)
                    if (s_MapList[i] == stem) { s_MapListSel = i; break; }
                RefreshAfterImport(stem);
                // Best-effort: roll the Renderer's grayscale splatmap back
                // into editor layer 1 so painted areas survive the round-trip.
                ImportRendererSplatmapIfPresent(src);
                char st[320]; sprintf_s(st, "Imported (1:1) Renderer map: %s  (heightScale + posY + waterLevel + splat)", stem.c_str());
                SetStatus(st);
                return;
            }

            // Native .map -> simple file copy.
            fs::path dst = fs::path(mapsDir) / src.filename();
            std::error_code ec;
            const bool sameFile = fs::exists(dst) && fs::equivalent(src, dst, ec);
            if (!sameFile) {
                if (fs::exists(dst)) {
                    int r = MessageBoxA(g_hMain,
                        ("A map named '" + src.stem().string() +
                         "' already exists in the Maps folder.\n\nOverwrite?").c_str(),
                        "Import Map", MB_YESNO | MB_ICONQUESTION);
                    if (r != IDYES) { SetStatus("Import cancelled"); return; }
                }
                fs::copy_file(src, dst, fs::copy_options::overwrite_existing);
            }

            ImGui_RefreshMapListUI();
            stem = src.stem().string();
            for (int i = 0; i < (int)s_MapList.size(); ++i)
                if (s_MapList[i] == stem) { s_MapListSel = i; break; }
            ImGui_DoLoadSelected();
            char st[320]; sprintf_s(st, "Imported: %s", stem.c_str());
            SetStatus(st);
        } catch (const std::exception& e) {
            char st[320]; sprintf_s(st, "Import failed: %s", e.what());
            SetStatus(st);
        }
    });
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

    if (tb("New"))         { OpenNewMapModal(); }
    ImGui::SameLine();
    if (tb("Open"))        { ImGui_RefreshMapListUI(); ImGui_DoLoadSelected(); }
    ImGui::SameLine();
    if (tb("Save"))        { ImGui_DoSaveMap(); }
    ImGui::SameLine();
    if (tb("Import"))      { ImGui_DoImportMap(); }
    if (ImGui::IsItemHovered()) {
        ImGui::BeginTooltip();
        ImGui::TextUnformatted("Import a map into the editor's Maps folder");
        ImGui::TextDisabled("- *.map  : native TerrainGenerator file (just copied in)");
        ImGui::TextDisabled("- map.json : Renderer map (e.g. Homec.Renderer\\assets\\Maps\\<X>\\map.json)");
        ImGui::TextDisabled("            heightmap PNG is decoded + scaled by heightScale,");
        ImGui::TextDisabled("            then saved as an editable .map");
        ImGui::EndTooltip();
    }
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
    ImGui::SameLine(); ImGui::TextDisabled(" | "); ImGui::SameLine();
    // ---- Spawn point ---------------------------------------------------
    // Toggleable: turns "Set Spawn" green while armed so the user knows the
    // next terrain LMB will plant the pin instead of running the active brush.
    // CanvasProc::WM_LBUTTONDOWN consumes the click when g_SetSpawnMode is on
    // and updates g_SpawnSX/SZ/GroundY + g_HasSpawnPoint, which ExportMapPack
    // then writes into map.json's spawnPoint / Player position.
    {
        const bool armed = g_SetSpawnMode;
        if (armed) ImGui::PushStyleColor(ImGuiCol_Button,        ImVec4(0.20f, 0.55f, 0.20f, 1.0f));
        if (armed) ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.25f, 0.65f, 0.25f, 1.0f));
        if (armed) ImGui::PushStyleColor(ImGuiCol_ButtonActive,  ImVec4(0.15f, 0.45f, 0.15f, 1.0f));
        if (tb(armed ? "Click terrain..." : "Set Spawn", g_Gen.HasMap())) {
            g_SetSpawnMode = !g_SetSpawnMode;
            SetStatus(g_SetSpawnMode
                ? "Set Spawn: click on terrain to place the player spawn flag"
                : "Set Spawn cancelled");
        }
        if (armed) ImGui::PopStyleColor(3);
        if (ImGui::IsItemHovered()) {
            ImGui::BeginTooltip();
            ImGui::TextUnformatted("Set Player Spawn Point");
            ImGui::TextDisabled("Click here, then click anywhere on the terrain.");
            ImGui::TextDisabled("A flag is placed and the spawn snaps onto the surface");
            ImGui::TextDisabled("(Y = terrain height + 1 m, no falling from the sky).");
            ImGui::TextDisabled("Saved into map.json on next 'Map Folder' export.");
            ImGui::EndTooltip();
        }
        if (g_HasSpawnPoint) {
            ImGui::SameLine();
            if (tb("Clear Spawn")) {
                g_HasSpawnPoint = false;
                g_SetSpawnMode  = false;
                SetStatus("Spawn cleared (export will fall back to map centre)");
            }
        }
    }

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

// Modal flags / scratch state for the "New Map" wizard. Inputs only live in
// the modal; once the map is created, name + world size + heightmap
// resolution are locked (the panel shows them as read-only summary).
static bool s_OpenNewMapModal = false;
static bool s_OpenLoadModal   = false;

static void OpenNewMapModal()
{
    // Seed with sensible defaults each time so the user always gets a clean
    // form: 2048 m world + 2049 grid (~1 m cell). Map name is preserved
    // (so the user's last typed name persists between attempts).
    if (s_MapName[0] == 0 || strcmp(s_MapName, "OakHollow") == 0 || strcmp(s_MapName, "untitled") == 0)
        strcpy_s(s_MapName, sizeof(s_MapName), "CoopIsland");
    s_MapPresetSel = 4; // 2048
    s_MapW = 2048;
    s_MapH = 2048;
    s_MapResSel    = 2; // 2049
    s_NewMapIslandGenerator = true;
    s_OpenNewMapModal = true;
}

static void DrawNewMapModal()
{
    if (s_OpenNewMapModal) {
        ImGui::OpenPopup("New Map##newmapmodal");
        s_OpenNewMapModal = false;
    }

    // Centered, fixed size; Escape cancels.
    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(440, 0), ImGuiCond_Appearing);

    if (!ImGui::BeginPopupModal("New Map##newmapmodal", nullptr,
        ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
        return;

    ImGui::TextDisabled("Map name, world size and heightmap resolution are");
    ImGui::TextDisabled("LOCKED after creation. Choose carefully.");
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::PushItemWidth(-1);
    ImGui::TextDisabled("Map Name");
    ImGui::InputText("##newmapname", s_MapName, IM_ARRAYSIZE(s_MapName));

    ImGui::TextDisabled("World Size Preset");
    const char* presets[] = { "Custom", "256 x 256 m", "512 x 512 m",
                              "1024 x 1024 m", "2048 x 2048 m", "4096 x 4096 m" };
    if (ImGui::Combo("##newpreset", &s_MapPresetSel, presets, IM_ARRAYSIZE(presets))) {
        int sizes[] = { 0, 256, 512, 1024, 2048, 4096 };
        if (s_MapPresetSel > 0) {
            s_MapW = s_MapH = sizes[s_MapPresetSel];
        }
    }

    ImGui::TextDisabled("Heightmap Resolution");
    const char* resPresets[] = {
        "513 x 513",
        "1025 x 1025",
        "2049 x 2049  (default)",
        "4097 x 4097",
    };
    ImGui::Combo("##newhmres", &s_MapResSel, resPresets, IM_ARRAYSIZE(resPresets));

    ImGui::TextDisabled("Width  (world metres)");
    if (ImGui::SliderInt("##neww", &s_MapW, 64, 4096)) s_MapPresetSel = 0;
    ImGui::TextDisabled("Height (world metres)");
    if (ImGui::SliderInt("##newh", &s_MapH, 64, 4096)) s_MapPresetSel = 0;

    ImGui::Spacing();
    ImGui::Checkbox("Co-op Survival Island", &s_NewMapIslandGenerator);
    if (s_NewMapIslandGenerator) {
        const char* islandPresets[] = { "Random", "Lagoon", "Rocky", "Atoll", "Twin Cove" };
        ImGui::TextDisabled("Island Preset");
        ImGui::Combo("##islandpreset", &s_IslandPresetSel, islandPresets, IM_ARRAYSIZE(islandPresets));
        ImGui::TextDisabled("Seed (0 = timer random)");
        ImGui::InputInt("##islandseed", &s_IslandSeed);
        if (s_IslandSeed < 0) s_IslandSeed = 0;
        if (ImGui::Button("Random Seed", ImVec2(120, 24))) {
            s_IslandSeed = (int)(IslandMakeSeedFromTick() & 0x7FFFFFFF);
        }
        ImGui::SameLine();
        if (ImGui::Button("Timer Random", ImVec2(120, 24))) {
            s_IslandSeed = 0;
        }
    }
    ImGui::PopItemWidth();

    {
        int gridN  = s_MapResOptions[std::clamp(s_MapResSel, 0, s_MapResOptionCount - 1)];
        float csX  = (float)s_MapW / std::max(1, gridN - 1);
        float csZ  = (float)s_MapH / std::max(1, gridN - 1);
        if (csX > 2.f || csZ > 2.f) {
            ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.25f, 1.0f),
                "Cell %.2f x %.2f m   WARNING: high cell size, sculpting may look blocky", csX, csZ);
            ImGui::TextDisabled("-> use higher Heightmap Resolution");
        } else {
            ImGui::Text("Cell %.2f x %.2f m   (grid %d x %d)", csX, csZ, gridN, gridN);
        }
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    bool nameOk = (s_MapName[0] != 0);
    if (!nameOk) ImGui::BeginDisabled();
    if (ImGui::Button("Create", ImVec2(140, 28))) {
        if (s_NewMapIslandGenerator) {
            int gridN = s_MapResOptions[std::clamp(s_MapResSel, 0, s_MapResOptionCount - 1)];
            uint32_t seed = (s_IslandSeed > 0) ? (uint32_t)s_IslandSeed : 0u;
            CreateSurvivalIslandMap(s_MapName[0] ? s_MapName : "CoopIsland", s_MapW, s_MapH, gridN, seed, s_IslandPresetSel);
        } else {
            ImGui_DoNewMap(s_MapW, s_MapH);
        }
        ImGui::CloseCurrentPopup();
    }
    if (!nameOk) ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(120, 28)) ||
        ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
}

static void DrawLoadModal()
{
    if (s_OpenLoadModal) {
        ImGui_RefreshMapListUI();
        ImGui::OpenPopup("Load Map##loadmapmodal");
        s_OpenLoadModal = false;
    }

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(420, 0), ImGuiCond_Appearing);

    if (!ImGui::BeginPopupModal("Load Map##loadmapmodal", nullptr,
        ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
        return;

    ImGui::TextDisabled("Pick a saved map and click Load.");
    ImGui::Spacing();

    ImGui::PushItemWidth(-1);
    const char* preview = s_MapList.empty()
        ? "<no saved maps - click Refresh>"
        : ((s_MapListSel >= 0 && s_MapListSel < (int)s_MapList.size())
            ? s_MapList[s_MapListSel].c_str() : "<select>");
    if (ImGui::BeginCombo("##loadmaps", preview)) {
        if (s_MapList.empty()) {
            ImGui::TextDisabled("(empty - press Refresh)");
        } else {
            for (int i = 0; i < (int)s_MapList.size(); ++i) {
                bool sel = (i == s_MapListSel);
                if (ImGui::Selectable(s_MapList[i].c_str(), sel)) s_MapListSel = i;
                if (sel) ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    ImGui::PopItemWidth();

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    bool canLoad = !s_MapList.empty() &&
                   s_MapListSel >= 0 &&
                   s_MapListSel < (int)s_MapList.size();
    if (!canLoad) ImGui::BeginDisabled();
    if (ImGui::Button("Load", ImVec2(140, 28))) {
        ImGui_DoLoadSelected();
        ImGui::CloseCurrentPopup();
    }
    if (!canLoad) ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Refresh", ImVec2(100, 28))) ImGui_RefreshMapListUI();
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(100, 28)) ||
        ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
}

static void Section_Map()
{
    if (!ImGui::CollapsingHeader("MAP", ImGuiTreeNodeFlags_DefaultOpen)) {
        DrawNewMapModal();
        DrawLoadModal();
        return;
    }

    const bool hasMap = g_Gen.HasMap();

    // --- No map loaded: top-level "New" / "Load Existing" choice. ---------
    if (!hasMap) {
        ImGui::TextDisabled("No map loaded. Choose one to start:");
        ImGui::Spacing();
        float bw = (ImGui::GetContentRegionAvail().x - 8) / 2.0f;
        if (ImGui::Button("New Map...",     ImVec2(bw, 32))) OpenNewMapModal();
        ImGui::SameLine();
        if (ImGui::Button("Load Existing...",ImVec2(bw, 32))) s_OpenLoadModal = true;

        DrawNewMapModal();
        DrawLoadModal();
        return;
    }

    // --- Map loaded: show LOCKED summary + actions. -----------------------
    auto& m = g_Gen.GetCurrentMap();
    float worldW = m.Width  * m.CellSize;
    float worldH = m.Height * m.CellSize;

    ImGui::TextDisabled("Map (locked)");
    ImGui::Text("Name : %s", m.Name.c_str());
    ImGui::Text("World: %.0f m x %.0f m", worldW, worldH);
    ImGui::Text("Grid : %d x %d   (cell %.2f m)", m.Width, m.Height, m.CellSize);
    if (m.CellSize > 2.0f) {
        ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.25f, 1.0f),
            "WARNING: high cell size, sculpting may look blocky");
    }

    ImGui::Spacing();
    float bw = (ImGui::GetContentRegionAvail().x - 8 * 2) / 3.0f;
    if (ImGui::Button("Save",   ImVec2(bw, 24))) ImGui_DoSaveMap();      ImGui::SameLine();
    if (ImGui::Button("Unload", ImVec2(bw, 24))) {
        g_Gen.Unload();
        g_Undo.clear();
        g_GrassMask.clear();
        g_GrassW = g_GrassH = 0;
        GrassDirtyClear();
        g_SplatLocked = false;
        g_ExternalSplatPath.clear();
        SetStatus("Map unloaded");
        InvalidateRect(g_hCanvas, nullptr, FALSE);
    }
    ImGui::SameLine();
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

    // Modals must always be drawn so they can finish rendering on the frame
    // when a transition happens (e.g. Cancel pressed while map exists).
    DrawNewMapModal();
    DrawLoadModal();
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

// ----------------------------------------------------------------------------
//  Water Settings: Rastertek tut. 31 reflection/refraction tuning.
//
//  IMPORTANT: editor preview shows only the terrain shader's blue tint below
//  g_WaterLevel; there is no real reflective surface here. These sliders are
//  authoring controls — values are persisted to settings.txt and serialized
//  into map.json on Export Pack. The engine reads them at map-load and
//  forwards to:
//     DX11Renderer::SetWaterRTTQuality(...)
//     LakeComponent::Params().RefRefrParams.x / .y
//  so changes are visible in-engine without a rebuild ("tune-then-test").
// ----------------------------------------------------------------------------
static void Section_WaterSettings()
{
    if (!ImGui::CollapsingHeader("WATER SETTINGS", ImGuiTreeNodeFlags_DefaultOpen)) return;

    ImGui::TextDisabled("Authoring only. Live preview is in-engine.");
    ImGui::Spacing();

    ImGui::PushItemWidth(-1);

    // ---- RTT Quality combo (Low / Medium / High) ----
    ImGui::TextDisabled("RTT Quality  (reflection/refraction texture size)");
    const char* qOptions[] = {
        "Low     (downscale 4)",
        "Medium  (downscale 2)  - default",
        "High    (downscale 1)"
    };
    int prevQ = g_WaterRTTQualitySel;
    if (ImGui::Combo("##wrttq", &g_WaterRTTQualitySel, qOptions, IM_ARRAYSIZE(qOptions))) {
        // No-op detection: avoid spamming map.json dirty bit on accidental same-value selects.
        if (g_WaterRTTQualitySel != prevQ) {
            const char* names[] = { "Low", "Medium", "High" };
            char st[96]; sprintf_s(st, "Water RTT quality: %s (saved to map.json on Export Pack)",
                                  names[g_WaterRTTQualitySel]);
            SetStatus(st);
        }
    }
    Tooltip("Engine apply: DX11Renderer::SetWaterRTTQuality(WaterRTTQuality::*)\n"
            "Low = 1/4 backbuffer  -> lowest VRAM/fillrate, mild softness\n"
            "Medium = 1/2          -> default; distorted water hides downscale\n"
            "High = 1/1            -> showcase / 4K");

    // ---- RefRefrParams.x: reflect/refract scale (UV distortion strength) ----
    ImGui::TextDisabled("Reflect/Refract Scale  (normal-map UV distortion)");
    ImGui::SliderFloat("##wrrs", &g_WaterReflRefrScale, 0.0f, 1.0f, "%.3f");
    Tooltip("Engine apply: LakeComponent::Params().RefRefrParams.x\n"
            "Practical range ~0.005..0.05; default 0.01.\n"
            "Higher = more wavy distortion of the reflection/refraction sample.");
    // Snap helpers: 0.01 step buttons for fine-tuning the useful sub-range.
    ImGui::PushID("wrrs-snap");
    if (ImGui::SmallButton("0.005")) g_WaterReflRefrScale = 0.005f; ImGui::SameLine();
    if (ImGui::SmallButton("0.010")) g_WaterReflRefrScale = 0.010f; ImGui::SameLine();
    if (ImGui::SmallButton("0.020")) g_WaterReflRefrScale = 0.020f; ImGui::SameLine();
    if (ImGui::SmallButton("0.050")) g_WaterReflRefrScale = 0.050f;
    ImGui::PopID();

    // ---- RefRefrParams.y: reflection lerp factor ----
    ImGui::TextDisabled("Reflection Lerp Factor  (refraction weight)");
    ImGui::SliderFloat("##wrlf", &g_WaterReflLerp, 0.0f, 1.0f, "%.2f");
    Tooltip("Engine apply: LakeComponent::Params().RefRefrParams.y\n"
            "lerp(reflection, refraction, factor):\n"
            "  0.0 = pure reflection (mirror lake)\n"
            "  0.6 = default (Rastertek tut. 31)\n"
            "  1.0 = pure refraction (transparent)");

    ImGui::PopItemWidth();

    ImGui::Spacing();
    if (ImGui::Button("Reset Water Defaults", ImVec2(-1, 22))) {
        g_WaterRTTQualitySel = 1;
        g_WaterReflRefrScale = 0.01f;
        g_WaterReflLerp      = 0.60f;
        SetStatus("Water settings reset to defaults (Medium / 0.01 / 0.60)");
    }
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
//  Spawn point overlay (3D flag marker projected from world to screen)
// ----------------------------------------------------------------------------
// Project a world-space point through the last frame's ViewProj into pixel
// coordinates. Returns false when the point is behind the camera so callers
// don't draw a "ghost" pin behind their back.
static bool ProjectWorldToScreen(float wx, float wy, float wz, float& sx, float& sy)
{
    using namespace DirectX;
    XMMATRIX vp = XMLoadFloat4x4(&g_LastVPRaw);
    XMVECTOR wpos = XMVectorSet(wx, wy, wz, 1.f);
    XMVECTOR clip = XMVector4Transform(wpos, vp);
    float w4 = XMVectorGetW(clip);
    if (w4 <= 1e-4f) return false;            // behind near plane
    float ndcX = XMVectorGetX(clip) / w4;
    float ndcY = XMVectorGetY(clip) / w4;
    sx = (ndcX * 0.5f + 0.5f) * (float)g_CanvasW;
    sy = (1.0f - (ndcY * 0.5f + 0.5f)) * (float)g_CanvasH;
    return true;
}

// Draw the placed spawn pin as a screen-space flag using ImGui DrawList so it
// stays crisp at any zoom and never gets occluded by terrain. Pin position is
// re-projected each frame from g_SpawnSX/SZ + g_SpawnGroundY, so panning,
// rotating or zooming the camera all update the marker live.
static void DrawSpawnOverlay()
{
    if (!g_HasSpawnPoint || !g_Gen.HasMap()) return;
    auto& m = g_Gen.GetCurrentMap();

    // Editor mesh starts at world (0,0,0); see VSTerrain in main.cpp.
    float wx = (float)g_SpawnSX * m.CellSize;
    float wz = (float)g_SpawnSZ * m.CellSize;
    float wyGround = g_SpawnGroundY;
    float wyTop    = wyGround + std::max(4.f, m.CellSize * 4.f);  // pole height

    float sxBase = 0, syBase = 0, sxTop = 0, syTop = 0;
    if (!ProjectWorldToScreen(wx, wyGround, wz, sxBase, syBase)) return;
    if (!ProjectWorldToScreen(wx, wyTop,    wz, sxTop,  syTop))  return;

    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    const ImU32 colPole  = IM_COL32(40, 40, 40, 230);
    const ImU32 colFlag  = IM_COL32(220, 50, 50, 240);
    const ImU32 colEdge  = IM_COL32(255, 255, 255, 230);

    // Pole (terrain -> top of flag)
    dl->AddLine(ImVec2(sxBase, syBase), ImVec2(sxTop, syTop), colPole, 3.0f);

    // Triangular flag attached to the top of the pole, pointing right.
    float poleLen = std::max(8.f, std::sqrt((sxBase - sxTop)*(sxBase - sxTop) +
                                            (syBase - syTop)*(syBase - syTop)));
    float flagW = poleLen * 0.55f;
    float flagH = poleLen * 0.32f;
    ImVec2 a(sxTop, syTop);
    ImVec2 b(sxTop + flagW, syTop + flagH * 0.5f);
    ImVec2 c(sxTop, syTop + flagH);
    dl->AddTriangleFilled(a, b, c, colFlag);
    dl->AddTriangle(a, b, c, colEdge, 1.5f);

    // Ground ring around the spawn (so the user can tell exactly which cell).
    dl->AddCircle(ImVec2(sxBase, syBase), 8.0f, IM_COL32(255, 255, 0, 230), 24, 2.0f);
    dl->AddCircleFilled(ImVec2(sxBase, syBase), 3.0f, IM_COL32(255, 255, 0, 255));

    // "SPAWN" label just above the flag.
    char lbl[64];
    sprintf_s(lbl, "SPAWN  Y=%.1f", wyGround);
    ImVec2 ts = ImGui::CalcTextSize(lbl);
    ImVec2 lp(sxTop - ts.x * 0.5f, syTop - ts.y - 4.f);
    dl->AddRectFilled(ImVec2(lp.x - 4, lp.y - 2),
                      ImVec2(lp.x + ts.x + 4, lp.y + ts.y + 2),
                      IM_COL32(0, 0, 0, 160), 3.f);
    dl->AddText(lp, IM_COL32(255, 255, 255, 255), lbl);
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
    Section_WaterSettings();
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

    // 3D-anchored spawn flag: drawn on top of everything so the user can see it
    // through panels/HUD when scrubbing the camera around to position the pin.
    DrawSpawnOverlay();

    DrawAboutModal();
}
