// =====================================================================================
//  Homec.TerrainEditor - GPU accelerated (D3D11) terrain editor
//  Single-file build. Links D3D11 via #pragma comment so the .vcxproj is unchanged.
// =====================================================================================
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>

#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_2.h>
#include <DirectXMath.h>
#include <wrl/client.h>
#include <wincodec.h>
#include <objbase.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

#include <Homec/TerrainGenerator/HomecTerrainGenerator.h>
#include <Homec/TerrainGenerator/TerrainBrushTools.h>

#include "imgui.h"
#include "backends/imgui_impl_win32.h"
#include "backends/imgui_impl_dx11.h"

// True only after ImGui context + Win32/DX11 backends are fully initialized.
// Win32 window creation dispatches messages (WM_NCCREATE/WM_CREATE/WM_SIZE)
// to our WndProcs synchronously, BEFORE we get a chance to call
// ImGui::CreateContext(), so every ImGui_* call must be gated on this flag.
static bool g_ImGuiReady = false;
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")

using Microsoft::WRL::ComPtr;
using namespace DirectX;
namespace TG = Homec::TerrainGenerator;

// -------------------------------------------------------------------------------------
//  Hybrid-GPU hints: NVIDIA Optimus + AMD Enduro look for these symbols at process
//  startup and, when present and non-zero, promote the executable to the discrete
//  adapter instead of the integrated iGPU. Editor needs the dGPU for tessellation +
//  splat sampling at interactive frame rates.
// -------------------------------------------------------------------------------------
extern "C" {
    __declspec(dllexport) DWORD NvOptimusEnablement                = 1;
    __declspec(dllexport) int   AmdPowerXpressRequestHighPerformance = 1;
}

// -------------------------------------------------------------------------------------
//  IDs
// -------------------------------------------------------------------------------------
enum : int {
    ID_CANVAS = 1000,

    // Map group
    ID_MAP_NEW = 1100, ID_MAP_SAVE, ID_MAP_LOAD, ID_MAP_LIST, ID_MAP_NAME,
    ID_MAP_W_SLIDER, ID_MAP_W_EDIT, ID_MAP_H_SLIDER, ID_MAP_H_EDIT,
    ID_MAP_EXPORT_R16, ID_MAP_PRESET, ID_MAP_EXPORT_PACK,
    ID_MAP_EXPORT_NRM, ID_MAP_EXPORT_SLOPE, ID_MAP_LOAD_SPLAT,
    ID_MAP_RES_PRESET, ID_MAP_RANDOM_ISLAND,

    // Brush group
    ID_BRUSH_RAISE = 1200, ID_BRUSH_LOWER, ID_BRUSH_SMOOTH, ID_BRUSH_LAKE,
    ID_BRUSH_MOUNTAIN, ID_BRUSH_RIVER, ID_BRUSH_ROAD, ID_BRUSH_GRASS, ID_BRUSH_GRASS_ERASE,
    ID_BRUSH_PLATEAU,
    ID_BRUSH_PLATEAU_LIFT,
    ID_BRUSH_FLATTEN, ID_BRUSH_NOISE,
    ID_BRUSH_SHAPE_COMBO,
    ID_BRUSH_SIZE_SLIDER, ID_BRUSH_SIZE_EDIT,
    ID_BRUSH_STRENGTH_SLIDER, ID_BRUSH_STRENGTH_EDIT,
    ID_BRUSH_TARGET_SLIDER, ID_BRUSH_TARGET_EDIT,
    ID_BRUSH_PICK_TARGET,
    ID_BRUSH_ACTIVE_LABEL,
    ID_BRUSH_OPT_EDIT_A, ID_BRUSH_OPT_EDIT_B, ID_BRUSH_OPT_EDIT_C, ID_BRUSH_OPT_EDIT_D,

    // Tools
    ID_TOOL_WIRE = 1300, ID_TOOL_RESET_CAM, ID_TOOL_SHOW_MINIMAP, ID_TOOL_TESS,
    ID_TOOL_PLAYER_SCALE_EDIT,
    ID_TOOL_TEX_COMBO, ID_TOOL_TEX_REFRESH,
    ID_TOOL_TEX_SLOT_COMBO, ID_TOOL_TEX_ASSIGN, ID_TOOL_TEX_TILE_EDIT,
    ID_TOOL_FILL_GRASS,
    ID_TOOL_DEBUG_HEIGHT, ID_TOOL_DEBUG_SLOPE, ID_TOOL_SMOOTH_ALL,
    ID_TOOL_CHUNK_GRID,

    // Actions
    ID_ACT_UNDO = 1400, ID_ACT_AUTOSAVE_TOGGLE,

    // Settings
    ID_SET_OPEN = 1500, ID_SET_EXPORT_BROWSE, ID_SET_EXPORT_EDIT,

    // Collapsible group toggles (16 slots reserved: 1600..1615)
    ID_GROUP_TOGGLE_BASE = 1600,
    ID_GROUP_TOGGLE_LAST = 1615,

    // Settings dialog controls (used inside modal)
    IDC_SD_EXPORT_EDIT = 2000, IDC_SD_EXPORT_BROWSE,
    IDC_SD_PLAYER_SCALE, IDC_SD_AUTOSAVE, IDC_SD_TESS, IDC_SD_WIRE,
    IDC_SD_WATER_LEVEL,
    IDC_SD_LAYER0, IDC_SD_LAYER1, IDC_SD_LAYER2, IDC_SD_LAYER3,
    IDC_SD_TILE0, IDC_SD_TILE1, IDC_SD_TILE2, IDC_SD_TILE3,
    IDC_SD_OK, IDC_SD_CANCEL,

    // Timer
    IDT_FRAME = 1, IDT_AUTOSAVE = 2,
};

// -------------------------------------------------------------------------------------
//  Globals
// -------------------------------------------------------------------------------------
static HINSTANCE g_hInst = nullptr;
static HWND g_hMain = nullptr;
static HWND g_hCanvas = nullptr;
static HWND g_hPanel = nullptr;
// Container HWND that holds every panel control. Sized to g_PanelContentH; we
// scroll the panel by simply moving this single window up/down -- the OS moves
// all of its children atomically, eliminating any per-child paint race.
static HWND g_hPanelContent = nullptr;
static HWND g_hStatus = nullptr;
static int  g_PanelScrollY  = 0;
static int  g_PanelContentH = 1300; // set at end of BuildPanel
void UpdatePanelScrollInfo();

// Stores original (scroll=0) rect of every panel child so UpdatePanelLayout
// can reposition them absolutely instead of applying cumulative deltas.
//
// `offscreenHidden` tracks whether the viewport-cull pass in UpdatePanelLayout
// hid this control because it scrolled off-screen. Only controls hidden by the
// cull are eligible to be SW_SHOW'd by the cull when they scroll back into view.
// Controls hidden by external logic (e.g. RefreshToolOptionsUI hides unused
// brush-option rows, RelayoutGroups hides collapsed groups) keep their hidden
// state and are NOT re-shown by the scroll layout.
struct PanelChild
{
    HWND hw = nullptr;
    int ox = 0;
    int oy = 0;
    int ow = 0;
    int oh = 0;

    // Sadece scroll yüzünden biz gizlediysek true olacak.
    // Böylece başka fonksiyonlar tarafından gizlenen kontroller yanlışlıkla geri açılmaz.
    bool offscreenHidden = false;
};
static std::vector<PanelChild> g_PanelChildren;

// Collapsible group support. Each PanelGroup wraps one BS_GROUPBOX created via
// MakeGroup() plus a small toggle button at the top-right corner. When collapsed,
// the box shrinks to header height and its children are hidden; subsequent groups
// shift up so the panel never has overlapping text after a wheel scroll.
struct PanelGroup {
    HWND box     = nullptr;
    HWND toggle  = nullptr;
    int  origY   = 0;          // y at build time (reference for child offsets)
    int  expandedH = 0;        // groupbox height when expanded
    static constexpr int collapsedH = 20;
    bool expanded = true;
    std::vector<size_t> childIdx;   // indices into g_PanelChildren (group's content)
    std::vector<int>    childOffY;  // each child's original Y offset from origY
};
static std::vector<PanelGroup> g_PanelGroups;
//void RelayoutGroups();

// Panel controls
static HWND g_hMapList, g_hMapName, g_hMapWSlider, g_hMapWEdit, g_hMapHSlider, g_hMapHEdit;
static HWND g_hMapPreset, g_hBtnNew;
// Heightmap resolution (vertex grid) is now decoupled from world size so the
// user can keep cell size ~= 1 m even on big maps. Default 2049 = 2048 m / 2048
// cells, i.e. exactly 1 m per vertex on a 2 km map.
static HWND g_hMapResPreset = nullptr;
static HWND g_hMapCellInfo  = nullptr;
static const int  kMapResOptions[]   = { 513, 1025, 2049, 4097 };
static const int  kMapResOptionCount = (int)(sizeof(kMapResOptions) / sizeof(kMapResOptions[0]));
static int         g_MapResSel        = 2; // 2 -> 2049 (default for 2048 m map)
static HWND g_hBrushSizeSlider, g_hBrushSizeEdit;
static HWND g_hBrushStrSlider, g_hBrushStrEdit;
static HWND g_hBrushTgtSlider, g_hBrushTgtEdit;
static HWND g_hShapeCombo;
static HWND g_hWireChk, g_hMinimapChk, g_hAutosaveChk, g_hTessChk;
static HWND g_hPlayerScaleEdit;
static HWND g_hTexCombo;
void UpdatePanelLayout();
static bool g_SizeChosen = false; // user must pick a size before Create

// Editor state
static TG::HomecTerrainGenerator g_Gen;
static std::string g_MapsDir;

// Persistent settings
static std::string g_ExportDir;
static std::string g_SettingsPath;
static HWND        g_hExportDirEdit = nullptr;

enum class BrushKind { Raise, Lower, Smooth, Lake, Mountain, River, Road, Plateau, PlateauLift, Flatten, Noise, Erode, Terrace, Ridge };
static BrushKind g_Brush = BrushKind::Raise;

// Brush footprint shape. Affects every height-modifying brush via a per-pixel mask.
enum class BrushShape { Circle, Square, Diamond, Ellipse, Trapezoid };
static BrushShape g_BrushShape = BrushShape::Circle;

// Terrain splat (CPU-side, mirrored on GPU as kSplatCount RGBA8 textures).
// 3 splats x 4 channels = 12 weights total, 10 layers active. Layout for pixel (x,y),
// layer L: g_GrassMask[ (L/4) * (W*H*4) + (y*W + x)*4 + (L%4) ]. The contiguous
// per-splat sub-block makes each splat upload trivial (just offset the base pointer).
static std::vector<uint8_t> g_GrassMask;
static int                  g_GrassW = 0, g_GrassH = 0;
static RECT                 g_GrassDirty{ INT32_MAX, INT32_MAX, 0, 0 };
// When true, an external RGBA splatmap was loaded via LoadSplatFromFile().
// Splat-editing entry points (Fill Grass, layer texture assignment) are blocked
// so the in-editor splat mirror cannot diverge from the external authoring tool.
// Geometry / heightmap editing is unaffected.
static bool                 g_SplatLocked = false;
static std::string          g_ExternalSplatPath;
static inline void GrassDirtyAdd(int x0, int y0, int x1, int y1) {
    g_GrassDirty.left   = std::min(g_GrassDirty.left,   (LONG)x0);
    g_GrassDirty.top    = std::min(g_GrassDirty.top,    (LONG)y0);
    g_GrassDirty.right  = std::max(g_GrassDirty.right,  (LONG)x1);
    g_GrassDirty.bottom = std::max(g_GrassDirty.bottom, (LONG)y1);
}
static inline bool GrassHasDirty() { return g_GrassDirty.right > g_GrassDirty.left && g_GrassDirty.bottom > g_GrassDirty.top; }
static inline void GrassDirtyClear() { g_GrassDirty = { INT32_MAX, INT32_MAX, 0, 0 }; }
static int   g_BrushSize = 24;
static float g_BrushStrength = 0.6f;
static float g_BrushTarget = 0.0f;
static bool  g_AltPickLake = false;

static bool  g_Wireframe = false;
static bool  g_ShowMinimap = true;
static bool  g_AutosaveEnabled = true;
static bool  g_Tessellation = true;
static float g_PlayerScale = 0.02f; // hunter.fbx ~175 units tall; 0.02 verir ~3.5m gorsel boy (HomeTown ile uyumlu, kamera mesafesinde rahat goruluyor)
static float g_WaterLevel  = 0.5f;  // world-Y; terrain pixels below this are water (rivers/lakes)

// ---- Rastertek tut. 31 reflection/refraction water tuning ----
// Editor su yuzeyini "real" reflection/refraction ile cizmiyor (terrain
// shader'i sadece h<g_WaterLevel altinda mavi tint uyguluyor); bu degerler
// authoring icin tutuluyor: settings.txt'de persist olur ve ExportMapPack
// ile map.json'a yazilir. Engine load sirasinda DX11Renderer::SetWaterRTT-
// Quality ve LakeComponent::Params().RefRefrParams uzerinden uygulanir,
// dolayisiyla "tune-then-test" workflow'u dogal calisir.
//
// 0=Low (downscale 4), 1=Medium (downscale 2), 2=High (downscale 1).
// Default Medium ile WaterRTTQuality::Medium birebir ortusur.
static int   g_WaterRTTQualitySel  = 1;
// Rastertek RefRefrParams.x: normal-map UV bozma gucu. Pratik aralik
// ~0.005..0.05; default 0.01 WaterShaderParams::Defaults ile esit.
static float g_WaterReflRefrScale  = 0.01f;
// Rastertek RefRefrParams.y: lerp(reflection, refraction, factor).
// 0.0 = pure reflection, 1.0 = pure refraction. Default 0.6 (Rastertek).
static float g_WaterReflLerp       = 0.60f;

// Debug view (0=off, 1=height bands, 2=slope shading) - F4 / F5 toggle.
static int   g_DebugMode = 0;
// Chunk-grid overlay drawn directly in the terrain pixel shader.
static bool  g_ChunkGrid = false;
// How many global smoothing iterations the "Smooth All" button runs in one click.
static int   g_SmoothAllIters = 4;

// ---- Spawn point placement --------------------------------------------------
// "Set Spawn" toolbar button enters a one-shot click mode: next LMB on terrain
// stores sample coords + ground Y. ExportMapPack uses these instead of the
// map-centre fallback. Cleared on New/Load so pins don't bleed into new maps.
static bool  g_SetSpawnMode  = false;
static bool  g_HasSpawnPoint = false;
static int   g_SpawnSX       = 0;
static int   g_SpawnSZ       = 0;
static float g_SpawnGroundY  = 0.f;

// Last ViewProj (non-transposed) written every Render() frame so DrawEditorUI.inl
// can project the spawn pin to screen space for the flag overlay.
static XMFLOAT4X4 g_LastVPRaw = {};

// Forward declarations so helpers added below can use the status bar / undo machinery
// even though their definitions live further down the file.
static void SetStatus(const char* s);
static void PushUndo();
static void DoUndo();
namespace Homec::TerrainGenerator { struct TerrainBrushParams; }
static Homec::TerrainGenerator::TerrainBrushParams BuildBrushParams();

// ---- Terrain texture library (Homec.TerrainEditor/Textures) ----
static std::string              g_TextureDir;
static std::vector<std::string> g_TexNames;
static std::string              g_SelectedTexName; // current pick in the File combo

// ---- 10 paint layers. Layer 0 = base. Each can hold one texture from the library. ----
// Stored on the GPU as 3 RGBA8 splat textures (kSplatCount * 4 = 12 channels, 10 used).
static constexpr int         kMaxLayers   = 10;
static constexpr int         kSplatCount  = (kMaxLayers + 3) / 4; // 3
static std::string           g_LayerFile[kMaxLayers];
static bool                  g_LayerHasTex[kMaxLayers] = {};
static std::vector<uint8_t>  g_LayerCpu[kMaxLayers];   // BGRA8 pixels for export bake
static int                   g_LayerCpuW[kMaxLayers]   = {};
static int                   g_LayerCpuH[kMaxLayers]   = {};
static float                 g_LayerTile[kMaxLayers]   = { 32.f, 32.f, 32.f, 32.f, 32.f, 32.f, 32.f, 32.f, 32.f, 32.f };
static int                   g_ActiveLayer = 0;        // brush paints into this layer
static HWND                  g_hTexSlotCombo = nullptr;
static HWND                  g_hTexTileEdit = nullptr;

// ---- River stroke continuity (so dragging carves a smooth channel) ----
static bool  g_LastApplyValid = false;
static float g_LastApplyX = 0.f, g_LastApplyY = 0.f;

// ---- Stroke auto-smoothing -------------------------------------------------
// Tracks the bounding rect of every dab applied between LBUTTONDOWN and
// LBUTTONUP. When the stroke ends we run one or two SmoothArea passes over
// just that rect, which knocks down the per-dab high-frequency spikes that
// produced visible protrusions in the exported map without softening
// surrounding terrain or the user's intent.
static bool g_AutoSmoothStrokes = true;
static int  g_StrokeMinX = INT32_MAX, g_StrokeMinY = INT32_MAX;
static int  g_StrokeMaxX = -1,        g_StrokeMaxY = -1;
static int  g_StrokeMaxRadius = 0;
static bool g_StrokeTouchedHeight = false;

static inline void StrokeBoundsReset()
{
    g_StrokeMinX = INT32_MAX; g_StrokeMinY = INT32_MAX;
    g_StrokeMaxX = -1;        g_StrokeMaxY = -1;
    g_StrokeMaxRadius = 0;
    g_StrokeTouchedHeight = false;
}
static inline void StrokeBoundsAdd(int cx, int cy, int radius)
{
    if (cx - radius < g_StrokeMinX) g_StrokeMinX = cx - radius;
    if (cy - radius < g_StrokeMinY) g_StrokeMinY = cy - radius;
    if (cx + radius > g_StrokeMaxX) g_StrokeMaxX = cx + radius;
    if (cy + radius > g_StrokeMaxY) g_StrokeMaxY = cy + radius;
    if (radius      > g_StrokeMaxRadius) g_StrokeMaxRadius = radius;
}
static void FinishStrokeAutoSmooth()
{
    if (!g_AutoSmoothStrokes || !g_StrokeTouchedHeight || !g_Gen.HasMap()) return;
    if (g_StrokeMaxX < g_StrokeMinX || g_StrokeMaxY < g_StrokeMinY) return;
    auto& m = g_Gen.GetCurrentMapMutable();
    int x0 = std::max(0, g_StrokeMinX);
    int y0 = std::max(0, g_StrokeMinY);
    int x1 = std::min(m.Width  - 1, g_StrokeMaxX);
    int y1 = std::min(m.Height - 1, g_StrokeMaxY);
    if (x1 <= x0 || y1 <= y0) return;
    int cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
    int r  = std::max((x1 - x0), (y1 - y0)) / 2 + 2;
    // One gentle, low-strength pass — knocks down 1-pixel spikes without
    // erasing the silhouette of mountains/lakes/etc.
    g_Gen.SmoothArea(cx, cy, r, 0.18f);
    StrokeBoundsReset();
}

// Per-tool parameters (everything the tool layer accepts beyond size/strength/target).
// Bound into TerrainBrushParams in BuildBrushParams() so the editor and the tool
// layer never disagree about what is being applied.
struct ToolParams {
    float Falloff              = 0.55f;
    float NoiseAmplitude       = 0.18f;
    float NoiseFrequency       = 0.06f;
    // Calmer defaults: 1.35/1.55 was too spiky and produced the in-game
    // protrusions the user complained about. 0.85/2.10 gives a rounder,
    // more naturally-eroded silhouette out of the box; users can still
    // crank both sliders for jagged peaks.
    float MountainPeakStrength = 0.85f;
    float MountainFalloffCurve = 2.10f;
    float PlateauEdgeSoftness  = 0.20f;
    float RoadWidth            = 1.00f;
    float RoadEdgeSoftness     = 0.40f;
    float RiverWidth           = 0.85f;
    float RiverDepth           = 0.55f;
    float RiverBankSoftness    = 0.40f;
    float LakeRadius           = 1.00f;
    float LakeDepth            = 0.40f;
    float LakeBasinSoftness    = 0.55f;
    // Erode (talus / thermal).
    int   ErodeIterations      = 6;
    float TalusAngle           = 0.35f;
    float ErodeRate            = 0.50f;
    // Terrace.
    float TerraceStep          = 1.00f;
    float TerraceSharpness     = 0.70f;
    // Ridge.
    float RidgeHeight          = 1.20f;
    float RidgeWidth           = 0.65f;
    float RidgeRoughness       = 0.30f;
};
static ToolParams g_ToolParams;

// Stroke preview polyline (sample-space points) for Road/River, accumulated
// while the LMB is held. Drawn as an extra line strip on top of the brush ring
// so the user sees the path before each carve commits.
static std::vector<DirectX::XMFLOAT2> g_StrokePreview;

// UI handles for the active-tool label and the 4 reusable Tool Option rows.
static HWND g_hActiveToolLabel = nullptr;
static HWND g_hOptLabel[4]     = {};
static HWND g_hOptEdit[4]      = {};
struct ToolOptBinding { const char* Label; float* Value; const char* Format; float Lo; float Hi; };
static ToolOptBinding g_OptBindings[4] = {};
static void RefreshToolOptionsUI();

// Camera
struct Camera {
    XMFLOAT3 Target{ 128.f, 0.f, 128.f };
    float    Yaw   = XM_PIDIV4;
    float    Pitch = XM_PIDIV4 * 0.6f;
    float    Distance = 350.f;
    // smoothed values
    XMFLOAT3 STarget = Target;
    float    SYaw = Yaw;
    float    SPitch = Pitch;
    float    SDistance = Distance;
} g_Cam;

// Mouse
static bool g_LMouse = false, g_RMouse = false, g_MMouse = false;
static POINT g_LastMouse{};
static int   g_CanvasW = 1, g_CanvasH = 1;

// Pick / brush ring
static bool   g_PickValid = false;
static float  g_PickX = 0.f, g_PickY = 0.f; // sample space (continuous)

// Undo
struct UndoSnap { std::vector<float> H; std::vector<uint8_t> Splat; int W=0, H_=0; };
static std::vector<UndoSnap> g_Undo;
static const size_t kUndoMax = 16;

// -------------------------------------------------------------------------------------
//  Persistent settings (key=value text file next to exe)
// -------------------------------------------------------------------------------------
static std::string SettingsFilePath()
{
    char exe[MAX_PATH]; GetModuleFileNameA(nullptr, exe, MAX_PATH);
    std::string p = exe;
    auto pos = p.find_last_of("\\/");
    if (pos != std::string::npos) p.resize(pos);
    return p + "\\settings.txt";
}

static void SaveSettings()
{
    std::ofstream f(g_SettingsPath);
    if (!f) return;
    f << "exportDir=" << g_ExportDir << "\n";
    f << "playerScale=" << g_PlayerScale << "\n";
    f << "waterLevel=" << g_WaterLevel << "\n";
    f << "waterRTTQuality="    << g_WaterRTTQualitySel  << "\n";
    f << "waterReflRefrScale=" << g_WaterReflRefrScale  << "\n";
    f << "waterReflLerp="      << g_WaterReflLerp       << "\n";
    f << "brushSize=" << g_BrushSize << "\n";
    f << "brushStrength=" << g_BrushStrength << "\n";
    f << "autosave=" << (g_AutosaveEnabled ? 1 : 0) << "\n";
    f << "tessellation=" << (g_Tessellation ? 1 : 0) << "\n";
    f << "wireframe=" << (g_Wireframe ? 1 : 0) << "\n";
    f << "activeLayer=" << g_ActiveLayer << "\n";
    f << "toolFalloff="        << g_ToolParams.Falloff              << "\n";
    f << "toolNoiseAmp="       << g_ToolParams.NoiseAmplitude       << "\n";
    f << "toolNoiseFreq="      << g_ToolParams.NoiseFrequency       << "\n";
    f << "toolMtnPeak="        << g_ToolParams.MountainPeakStrength << "\n";
    f << "toolMtnCurve="       << g_ToolParams.MountainFalloffCurve << "\n";
    f << "toolPlateauEdge="    << g_ToolParams.PlateauEdgeSoftness  << "\n";
    f << "toolRoadWidth="      << g_ToolParams.RoadWidth            << "\n";
    f << "toolRoadEdge="       << g_ToolParams.RoadEdgeSoftness     << "\n";
    f << "toolRiverWidth="     << g_ToolParams.RiverWidth           << "\n";
    f << "toolRiverDepth="     << g_ToolParams.RiverDepth           << "\n";
    f << "toolRiverBank="      << g_ToolParams.RiverBankSoftness    << "\n";
    f << "toolLakeRadius="     << g_ToolParams.LakeRadius           << "\n";
    f << "toolLakeDepth="      << g_ToolParams.LakeDepth            << "\n";
    f << "toolLakeBasin="      << g_ToolParams.LakeBasinSoftness    << "\n";
    for (int i = 0; i < kMaxLayers; ++i) {
        f << "layerFile" << i << "=" << g_LayerFile[i] << "\n";
        f << "layerTile" << i << "=" << g_LayerTile[i] << "\n";
    }
}

static void LoadSettings()
{
    std::ifstream f(g_SettingsPath);
    if (!f) return;
    std::string line;
    while (std::getline(f, line)) {
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = line.substr(0, eq);
        std::string val = line.substr(eq + 1);
        if (key == "exportDir")      g_ExportDir = val;
        else if (key == "playerScale")   { float v = (float)atof(val.c_str()); if (v > 1e-5f && v < 100.f) g_PlayerScale = v; }
        else if (key == "waterLevel")    g_WaterLevel = (float)atof(val.c_str());
        else if (key == "waterRTTQuality")    g_WaterRTTQualitySel = std::clamp(atoi(val.c_str()), 0, 2);
        else if (key == "waterReflRefrScale") g_WaterReflRefrScale = std::clamp((float)atof(val.c_str()), 0.0f, 1.0f);
        else if (key == "waterReflLerp")      g_WaterReflLerp      = std::clamp((float)atof(val.c_str()), 0.0f, 1.0f);
        else if (key == "brushSize")     g_BrushSize = std::clamp(atoi(val.c_str()), 1, 128);
        else if (key == "brushStrength") g_BrushStrength = std::clamp((float)atof(val.c_str()), 0.f, 1.f);
        else if (key == "autosave")      g_AutosaveEnabled = (val != "0");
        else if (key == "tessellation")  g_Tessellation = (val != "0");
        else if (key == "wireframe")     g_Wireframe = (val != "0");
        else if (key == "activeLayer")   g_ActiveLayer = std::clamp(atoi(val.c_str()), 0, kMaxLayers - 1);
        else if (key == "toolFalloff")     g_ToolParams.Falloff              = std::clamp((float)atof(val.c_str()), 0.f, 1.f);
        else if (key == "toolNoiseAmp")    g_ToolParams.NoiseAmplitude       = std::clamp((float)atof(val.c_str()), 0.f, 4.f);
        else if (key == "toolNoiseFreq")   g_ToolParams.NoiseFrequency       = std::clamp((float)atof(val.c_str()), 0.005f, 1.f);
        else if (key == "toolMtnPeak")     g_ToolParams.MountainPeakStrength = std::clamp((float)atof(val.c_str()), 0.1f, 5.f);
        else if (key == "toolMtnCurve")    g_ToolParams.MountainFalloffCurve = std::clamp((float)atof(val.c_str()), 0.5f, 4.f);
        else if (key == "toolPlateauEdge") g_ToolParams.PlateauEdgeSoftness  = std::clamp((float)atof(val.c_str()), 0.f, 1.f);
        else if (key == "toolRoadWidth")   g_ToolParams.RoadWidth            = std::clamp((float)atof(val.c_str()), 0.1f, 4.f);
        else if (key == "toolRoadEdge")    g_ToolParams.RoadEdgeSoftness     = std::clamp((float)atof(val.c_str()), 0.f, 1.f);
        else if (key == "toolRiverWidth")  g_ToolParams.RiverWidth           = std::clamp((float)atof(val.c_str()), 0.1f, 4.f);
        else if (key == "toolRiverDepth")  g_ToolParams.RiverDepth           = std::clamp((float)atof(val.c_str()), 0.05f, 4.f);
        else if (key == "toolRiverBank")   g_ToolParams.RiverBankSoftness    = std::clamp((float)atof(val.c_str()), 0.f, 1.f);
        else if (key == "toolLakeRadius")  g_ToolParams.LakeRadius           = std::clamp((float)atof(val.c_str()), 0.1f, 4.f);
        else if (key == "toolLakeDepth")   g_ToolParams.LakeDepth            = std::clamp((float)atof(val.c_str()), 0.05f, 4.f);
        else if (key == "toolLakeBasin")   g_ToolParams.LakeBasinSoftness    = std::clamp((float)atof(val.c_str()), 0.f, 1.f);
        else {
            for (int i = 0; i < kMaxLayers; ++i) {
                if (key == "layerFile" + std::to_string(i)) g_LayerFile[i] = val;
                else if (key == "layerTile" + std::to_string(i)) g_LayerTile[i] = std::clamp((float)atof(val.c_str()), 0.5f, 1024.f);
            }
        }
    }
    // Apply to UI controls
    if (g_hExportDirEdit) SetWindowTextA(g_hExportDirEdit, g_ExportDir.c_str());
    if (g_hPlayerScaleEdit) { char b[32]; sprintf_s(b, "%.4f", g_PlayerScale); SetWindowTextA(g_hPlayerScaleEdit, b); }
    if (g_hBrushSizeSlider) { SendMessageA(g_hBrushSizeSlider, TBM_SETPOS, TRUE, g_BrushSize); char b[16]; sprintf_s(b, "%d", g_BrushSize); SetWindowTextA(g_hBrushSizeEdit, b); }
    if (g_hBrushStrSlider)  { SendMessageA(g_hBrushStrSlider, TBM_SETPOS, TRUE, (int)(g_BrushStrength*100)); char b[16]; sprintf_s(b, "%.2f", g_BrushStrength); SetWindowTextA(g_hBrushStrEdit, b); }
    if (g_hAutosaveChk)  SendMessageA(g_hAutosaveChk, BM_SETCHECK, g_AutosaveEnabled ? BST_CHECKED : BST_UNCHECKED, 0);
    if (g_hTessChk)      SendMessageA(g_hTessChk, BM_SETCHECK, g_Tessellation ? BST_CHECKED : BST_UNCHECKED, 0);
    if (g_hWireChk)      SendMessageA(g_hWireChk, BM_SETCHECK, g_Wireframe ? BST_CHECKED : BST_UNCHECKED, 0);
    if (g_hTexSlotCombo) SendMessageA(g_hTexSlotCombo, CB_SETCURSEL, g_ActiveLayer, 0);
    if (g_hTexTileEdit)  { char b[16]; sprintf_s(b, "%g", g_LayerTile[g_ActiveLayer]); SetWindowTextA(g_hTexTileEdit, b); }
}

// =====================================================================================
//  D3D11 GPU renderer
// =====================================================================================
struct CBPerFrame {
    XMFLOAT4X4 ViewProj;
    XMFLOAT4   MapInfo;   // x=Width, y=Height, z=CellSize, w=heightScale(unused=1)
    XMFLOAT4   LightDir;  // xyz=dir, w=ambient
    XMFLOAT4   CamPos;    // xyz=cam, w=time
    XMFLOAT4   BrushInfo; // x=cx, y=cy, z=radius, w=enable
    XMFLOAT4   LayerHas[3];  // 12 floats, layers 0..9 has-tex flag (10..11 unused)
    XMFLOAT4   LayerTile[3]; // 12 floats, layers 0..9 tile factor   (10..11 unused)
    XMFLOAT4   WaterInfo; // x=waterLevel(Y), y=enable(0/1), zw=unused
    XMFLOAT4   DebugInfo; // x=mode (0/1/2), y=heightMin, z=heightRange, w=unused
};

struct GpuRenderer
{
    ComPtr<ID3D11Device>           Dev;
    ComPtr<ID3D11DeviceContext>    Ctx;
    ComPtr<IDXGISwapChain1>        Swap;
    ComPtr<ID3D11RenderTargetView> RTV;
    ComPtr<ID3D11Texture2D>        DepthTex;
    ComPtr<ID3D11DepthStencilView> DSV;

    ComPtr<ID3D11VertexShader>     VSTerrain;
    ComPtr<ID3D11VertexShader>     VSTerrainPass; // pass-through for tess path
    ComPtr<ID3D11HullShader>       HSTerrain;
    ComPtr<ID3D11DomainShader>     DSTerrain;
    ComPtr<ID3D11PixelShader>      PSTerrain;
    ComPtr<ID3D11VertexShader>     VSBrush;
    ComPtr<ID3D11PixelShader>      PSBrush;
    ComPtr<ID3D11VertexShader>     VSSkirt;
    ComPtr<ID3D11PixelShader>      PSSkirt;
    ComPtr<ID3D11InputLayout>      ILTerrain;
    ComPtr<ID3D11InputLayout>      ILBrush;
    ComPtr<ID3D11InputLayout>      ILSkirt;

    ComPtr<ID3D11Buffer>           VBGrid;   // UV verts
    ComPtr<ID3D11Buffer>           IBGrid;
    UINT                           IndexCount = 0;
    int                            GridN = 320; // grid resolution (verts per side) - bumped from 192 for smoother base mesh

    // Skirt: side walls around terrain perimeter (gives the map a soil-thickness look)
    ComPtr<ID3D11Buffer>           VBSkirt;
    ComPtr<ID3D11Buffer>           IBSkirt;
    UINT                           SkirtIndexCount = 0;

    ComPtr<ID3D11Buffer>           VBBrush;  // dynamic UV ring
    UINT                           BrushVerts = 0;       // outer ring vertex count
    UINT                           BrushVertsInner = 0;  // inner falloff ring vertex count
    UINT                           BrushVertsStroke = 0; // stroke preview polyline (Road/River)

    ComPtr<ID3D11Buffer>           CB;

    // Heightmap GPU texture (R32_FLOAT, sized to current map W x H)
    ComPtr<ID3D11Texture2D>        HTex;
    ComPtr<ID3D11ShaderResourceView> HSRV;
    int                            HW = 0, HH = 0;

    // Grass splat: kSplatCount RGBA8 textures (3 textures = 12 channels, 10 used).
    ComPtr<ID3D11Texture2D>          SplatTex[kSplatCount];
    ComPtr<ID3D11ShaderResourceView> SplatSRV[kSplatCount];
    int                            SW = 0, SH = 0;

    // 10 paint-layer textures (BGRA8). Bound at t4..t13. Empty slots use DummyWhiteSRV.
    ComPtr<ID3D11Texture2D>          LayerTex[kMaxLayers];
    ComPtr<ID3D11ShaderResourceView> LayerSRV[kMaxLayers];
    ComPtr<ID3D11Texture2D>          DummyWhite;
    ComPtr<ID3D11ShaderResourceView> DummyWhiteSRV;
    ComPtr<ID3D11SamplerState>       SampWrap;

    ComPtr<ID3D11SamplerState>     SampLin;
    ComPtr<ID3D11RasterizerState>  RSSolid;
    ComPtr<ID3D11RasterizerState>  RSWire;
    ComPtr<ID3D11DepthStencilState> DSS;
    ComPtr<ID3D11BlendState>       BSOpaque;

    bool Init(HWND hwnd);
    void OnResize(int w, int h);
    void EnsureHeightmap(int w, int h);
    void EnsureSplat(int w, int h);
    void UploadFullHeightmap(const TG::TerrainMap& m);
    void UploadDirtyChunks(TG::HomecTerrainGenerator& gen);
    void UploadFullSplat();
    void UploadSplatDirty();
    void Render(struct ImDrawData* drawData = nullptr);
    void BuildGrid();
    void UpdateBrushRing();
};
static GpuRenderer g_GR;

// -------------------------------------------------------------------------------------
//  HLSL
// -------------------------------------------------------------------------------------
static const char* g_HLSL = R"HLSL(
cbuffer Per : register(b0)
{
    float4x4 ViewProj;
    float4   MapInfo;     // x=W, y=H, z=CellSize, w=1
    float4   LightDir;    // xyz dir, w ambient
    float4   CamPos;      // xyz, w time
    float4   BrushInfo;   // x=cx (samples), y=cy, z=radius, w=enable
    float4   LayerHas[3]; // 12 floats, layers 0..9 has-tex flag (10..11 unused)
    float4   LayerTile[3];// 12 floats, layers 0..9 tile factor
    float4   WaterInfo;   // x=waterLevel, y=enable, zw=unused
    float4   DebugInfo;   // x=mode (0=off,1=height,2=slope), y=hMin, z=hRange
};

Texture2D<float>   Heightmap : register(t0);
Texture2D<float4>  Splat0    : register(t1);
Texture2D<float4>  Splat1    : register(t2);
Texture2D<float4>  Splat2    : register(t3);
Texture2D<float4>  LayerTex0 : register(t4);
Texture2D<float4>  LayerTex1 : register(t5);
Texture2D<float4>  LayerTex2 : register(t6);
Texture2D<float4>  LayerTex3 : register(t7);
Texture2D<float4>  LayerTex4 : register(t8);
Texture2D<float4>  LayerTex5 : register(t9);
Texture2D<float4>  LayerTex6 : register(t10);
Texture2D<float4>  LayerTex7 : register(t11);
Texture2D<float4>  LayerTex8 : register(t12);
Texture2D<float4>  LayerTex9 : register(t13);
SamplerState     SampLin    : register(s0);
SamplerState     SampWrap   : register(s1);

struct VSIn  { float2 uv : TEXCOORD0; };
struct VSOut {
    float4 pos    : SV_POSITION;
    float3 wpos   : TEXCOORD0;
    float3 nrm    : TEXCOORD1;
    float  h      : TEXCOORD2;
    float2 uv     : TEXCOORD3;
};

float SampleH(float2 uv) { return Heightmap.SampleLevel(SampLin, uv, 0); }

VSOut VSTerrain(VSIn i)
{
    VSOut o;
    float W = MapInfo.x, H = MapInfo.y, cs = MapInfo.z;
    float2 texel = float2(1.0/W, 1.0/H);
    float h  = SampleH(i.uv);
    float hl = SampleH(i.uv + float2(-texel.x, 0));
    float hr = SampleH(i.uv + float2( texel.x, 0));
    float hd = SampleH(i.uv + float2(0,  texel.y));
    float hu = SampleH(i.uv + float2(0, -texel.y));

    float3 wpos = float3(i.uv.x * (W-1) * cs, h, i.uv.y * (H-1) * cs);
    float3 n = normalize(float3((hl - hr), 2.0 * cs, (hu - hd)));

    o.pos  = mul(float4(wpos,1), ViewProj);
    o.wpos = wpos;
    o.nrm  = n;
    o.h    = h;
    o.uv   = i.uv;
    return o;
}

// -------- Tessellation path (VS pass-through -> HS -> DS -> PS) --------
struct VSCtrl { float2 uv : TEXCOORD0; };

VSCtrl VSTerrainPass(VSIn i)
{
    VSCtrl o; o.uv = i.uv; return o;
}

struct PatchTess
{
    float Edges[3]  : SV_TessFactor;
    float Inside    : SV_InsideTessFactor;
};

// Compute desired tess factor for a UV: high near camera + brush, low far away.
float TessFactorAt(float2 uv)
{
    float W = MapInfo.x, H = MapInfo.y, cs = MapInfo.z;
    float h = SampleH(uv);
    float3 wpos = float3(uv.x*(W-1)*cs, h, uv.y*(H-1)*cs);
    float d = distance(wpos, CamPos.xyz);

    // Camera LOD: t=1 near, 0 far.
    float nearDist = max(cs * 8.0, 10.0);
    float farDist  = max(cs * 400.0, 600.0);
    float t = saturate(1.0 - (d - nearDist) / (farDist - nearDist));
    float tess = lerp(1.0, 32.0, t * t);

    // Brush proximity boost: max 64 inside the brush.
    if (BrushInfo.w > 0.5)
    {
        float2 sxy = float2(uv.x*(W-1), uv.y*(H-1));
        float br = distance(sxy, BrushInfo.xy);
        float bt = saturate(1.0 - br / max(1.0, BrushInfo.z * 1.5));
        tess = max(tess, lerp(tess, 64.0, bt));
    }
    return tess;
}

PatchTess HSTerrainConst(InputPatch<VSCtrl,3> p, uint pid : SV_PrimitiveID)
{
    PatchTess o;
    float t0 = TessFactorAt((p[1].uv + p[2].uv) * 0.5);
    float t1 = TessFactorAt((p[2].uv + p[0].uv) * 0.5);
    float t2 = TessFactorAt((p[0].uv + p[1].uv) * 0.5);
    o.Edges[0] = t0;
    o.Edges[1] = t1;
    o.Edges[2] = t2;
    o.Inside   = (t0 + t1 + t2) / 3.0;
    return o;
}

[domain("tri")]
[partitioning("fractional_odd")]
[outputtopology("triangle_cw")]
[outputcontrolpoints(3)]
[patchconstantfunc("HSTerrainConst")]
[maxtessfactor(64.0)]
VSCtrl HSTerrain(InputPatch<VSCtrl,3> p, uint i : SV_OutputControlPointID)
{
    return p[i];
}

[domain("tri")]
VSOut DSTerrain(PatchTess pt, float3 bary : SV_DomainLocation, const OutputPatch<VSCtrl,3> p)
{
    VSOut o;
    float2 uv = p[0].uv * bary.x + p[1].uv * bary.y + p[2].uv * bary.z;
    float W = MapInfo.x, H = MapInfo.y, cs = MapInfo.z;
    float2 texel = float2(1.0/W, 1.0/H);
    float h  = SampleH(uv);
    float hl = SampleH(uv + float2(-texel.x, 0));
    float hr = SampleH(uv + float2( texel.x, 0));
    float hd = SampleH(uv + float2(0,  texel.y));
    float hu = SampleH(uv + float2(0, -texel.y));

    float3 wpos = float3(uv.x*(W-1)*cs, h, uv.y*(H-1)*cs);
    float3 n = normalize(float3((hl - hr), 2.0*cs, (hu - hd)));

    o.pos  = mul(float4(wpos,1), ViewProj);
    o.wpos = wpos;
    o.nrm  = n;
    o.h    = h;
    o.uv   = uv;
    return o;
}

float3 HeightBand(float h)
{
    // Island survival fallback bands for unpainted terrain.
    float3 cWater = float3(0.08, 0.28, 0.25);
    float3 cSand  = float3(0.74, 0.66, 0.43);
    float3 cGrass = float3(0.22, 0.48, 0.22);
    float3 cRock  = float3(0.38, 0.37, 0.33);

    float3 c = lerp(cWater, cSand,  smoothstep(0.0, 2.0, h));
    c        = lerp(c,      cGrass, smoothstep( 0.5, 4.0, h));
    c        = lerp(c,      cRock,  smoothstep( 8.0, 18.0, h));
    return c;
}
)HLSL"
R"HLSL(
float4 PSTerrain(VSOut i) : SV_Target
{
    float3 N = normalize(i.nrm);
    float3 L = normalize(-LightDir.xyz);
    float ndl = saturate(dot(N, L));

    // Slope shading: rocks on steep faces
    float slope = 1.0 - saturate(N.y);
    float3 hb   = HeightBand(i.h);
    hb = lerp(hb, float3(0.40,0.36,0.32), smoothstep(0.35, 0.7, slope));

    // 10-layer weighted blend (3 splat textures sampled, 12 weights, 10 used).
    // Where nothing is painted we simply show the height-band fallback colour.
    float4 ws0 = Splat0.SampleLevel(SampLin, i.uv, 0); // layers 0..3
    float4 ws1 = Splat1.SampleLevel(SampLin, i.uv, 0); // layers 4..7
    float4 ws2 = Splat2.SampleLevel(SampLin, i.uv, 0); // layers 8..9 (zw unused)
    float w[10] = { ws0.x, ws0.y, ws0.z, ws0.w,
                    ws1.x, ws1.y, ws1.z, ws1.w,
                    ws2.x, ws2.y };
    float wsum = w[0]+w[1]+w[2]+w[3]+w[4]+w[5]+w[6]+w[7]+w[8]+w[9];
    float3 base;
    if (wsum < 0.001)
    {
        base = hb;
    }
    else
    {
        float has[10] = { LayerHas[0].x, LayerHas[0].y, LayerHas[0].z, LayerHas[0].w,
                          LayerHas[1].x, LayerHas[1].y, LayerHas[1].z, LayerHas[1].w,
                          LayerHas[2].x, LayerHas[2].y };
        float tile[10]= { LayerTile[0].x, LayerTile[0].y, LayerTile[0].z, LayerTile[0].w,
                          LayerTile[1].x, LayerTile[1].y, LayerTile[1].z, LayerTile[1].w,
                          LayerTile[2].x, LayerTile[2].y };
        // World-space tiling: tile = world units per repeat.
        // Triplanar projection on steep faces kills the vertical-streak artifact
        // typical of top-down-only terrain shaders. Blend weights use N^4 so the
        // XZ (top) plane dominates on mostly-flat ground and the XY / YZ planes
        // only kick in where the surface is actually a cliff.
        float3 Na  = abs(N);
        float3 tpw = pow(max(Na, 0.00001), 4.0);
        tpw /= (tpw.x + tpw.y + tpw.z);
        float2 uvXZ = i.wpos.xz;
        float2 uvXY = i.wpos.xy;
        float2 uvYZ = i.wpos.yz;

        #define SAMPLE_LAYER(TEX, IDX) ( (has[IDX] > 0.5) \
            ? ( TEX.Sample(SampWrap, uvYZ / max(0.5, tile[IDX])).rgb * tpw.x \
              + TEX.Sample(SampWrap, uvXZ / max(0.5, tile[IDX])).rgb * tpw.y \
              + TEX.Sample(SampWrap, uvXY / max(0.5, tile[IDX])).rgb * tpw.z ) \
            : hb )

        float3 c0 = SAMPLE_LAYER(LayerTex0, 0);
        float3 c1 = SAMPLE_LAYER(LayerTex1, 1);
        float3 c2 = SAMPLE_LAYER(LayerTex2, 2);
        float3 c3 = SAMPLE_LAYER(LayerTex3, 3);
        float3 c4 = SAMPLE_LAYER(LayerTex4, 4);
        float3 c5 = SAMPLE_LAYER(LayerTex5, 5);
        float3 c6 = SAMPLE_LAYER(LayerTex6, 6);
        float3 c7 = SAMPLE_LAYER(LayerTex7, 7);
        float3 c8 = SAMPLE_LAYER(LayerTex8, 8);
        float3 c9 = SAMPLE_LAYER(LayerTex9, 9);
        #undef SAMPLE_LAYER

        // Height-blended splat: push small weights toward 0 and large weights
        // toward 1 so the transition region between painted layers becomes a
        // crisp ~1m band instead of a big smeary mix. Contrast ~= 4 gives a
        // clean AAA-style break without hard seams.
        float wh[10] = { w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8], w[9] };
        float whMax = max(max(max(max(wh[0], wh[1]), max(wh[2], wh[3])),
                              max(max(wh[4], wh[5]), max(wh[6], wh[7]))),
                          max(wh[8], wh[9]));
        float bias = whMax - 0.25;
        float whSum = 0;
        [unroll] for (int li = 0; li < 10; ++li) {
            wh[li] = max(wh[li] - bias, 0) * 4.0;
            whSum += wh[li];
        }
        if (whSum < 0.0001) { [unroll] for (int lj = 0; lj < 10; ++lj) wh[lj] = w[lj]; whSum = wsum; }
        float invH = 1.0 / whSum;
        base = (c0*wh[0] + c1*wh[1] + c2*wh[2] + c3*wh[3] + c4*wh[4]
              + c5*wh[5] + c6*wh[6] + c7*wh[7] + c8*wh[8] + c9*wh[9]) * invH;
    }

    // Detail macro noise: ~1/3 strength multiplicative grain at tile=8m world
    // scale. Breaks up the flat-looking mid-range and gives foreground pixels
    // extra texture without needing actual detail textures.
    {
        float2 dp = i.wpos.xz * 0.125;
        float dn = 0.5 + 0.5 * sin(dp.x * 6.28 + sin(dp.y * 4.91) * 1.3)
                               * sin(dp.y * 6.28 + sin(dp.x * 5.37) * 1.1);
        base *= lerp(0.88, 1.08, dn);
    }

    // NOTE: previous build forced snow on peaks + dark granite on cliffs +
    // green moss on flats. The user paints those layers themselves now, so
    // the auto-overrides have been removed. Where nothing is painted the
    // height-band fallback (HeightBand) still gives a sensible base colour.

    // Per-pixel hash kept for downstream effects (rim, fog dither, etc).
    float hxz = frac(sin(dot(i.wpos.xz, float2(12.9898, 78.233))) * 43758.5453);

    // Half-Lambert + gentle sky bounce for a softer island daylight response.
    float halfL   = saturate(dot(N, L) * 0.5 + 0.5);
    float sunTerm = halfL * halfL * 1.35;                       // punchier key
    float skyTerm = saturate(N.y * 0.5 + 0.5);
    float3 sunCol = float3(1.10, 1.00, 0.88);                   // warm sun
    float3 skyCol = float3(0.55, 0.68, 0.72);                   // hazy island sky
    float3 col = base * (LightDir.w * skyCol * 0.32 +
                         sunCol * sunTerm +
                         skyCol * skyTerm * 0.28);

    // Cheap screen-space AO: darken valleys (low altitude AND near-flat).
    float ao = 1.0 - 0.28 * (smoothstep(0.6, 1.0, N.y) *
                             smoothstep(4.0, 0.0, i.h));
    col *= ao;

    // Specular rim on wet shores / steep rock (very subtle).
    float3 Vc   = normalize(CamPos.xyz - i.wpos);
    float  rim  = pow(1.0 - saturate(dot(N, Vc)), 3.0);
    col += rim * float3(0.12, 0.14, 0.18) * (0.3 + 0.7 * slope);
)HLSL"
R"HLSL(
    // ---- Realistic lake rendering (PBR-flavoured) ----
    // Replaces the previous "fish + caustics + 12-step composite" pass with a
    // cleaner Schlick-fresnel + sky-gradient reflection + depth-tinted
    // refraction + sun-glitter pipeline. The result holds up at any camera
    // distance and reads as actual water rather than a tinted floor.
    if (WaterInfo.y > 0.5)
    {
        float wl    = WaterInfo.x;
        float below = wl - i.h;          // >0 underwater, <0 above
        if (below > -0.20)
        {
            float depth01 = saturate(below / 8.0);
            float t       = CamPos.w;
            float3 V      = normalize(CamPos.xyz - i.wpos);
            float3 Lw     = normalize(-LightDir.xyz);

            // ---- 1. Two-octave gerstner-ish wave normal ----------------
            float2 wp1 = i.wpos.xz * 0.18 + float2(t * 0.07, t * 0.05);
            float2 wp2 = i.wpos.xz * 0.43 + float2(-t * 0.11, t * 0.04);
            float dwx = sin(wp1.x * 1.7 + wp1.y * 0.9) * 0.9
                      + sin(wp2.x * 2.3 - wp2.y * 1.1) * 0.5;
            float dwz = cos(wp1.x * 1.7 + wp1.y * 0.9) * 0.7
                      - cos(wp2.x * 2.3 - wp2.y * 1.1) * 0.6;
            float nrmStr = lerp(0.020, 0.060, saturate(depth01 * 1.5));
            float3 Nw    = normalize(float3(-dwx * nrmStr, 1.0, -dwz * nrmStr));

            // ---- 2. Refracted lakebed (cheap, single-tap) --------------
            float2 refractOff = Nw.xz * 0.010 * saturate(depth01 * 2.5);
            float3 bedCol     = col * lerp(1.0, 0.85,
                                           saturate(length(refractOff) * 60.0));

            // ---- 3. Depth tint (Beer-Lambert-ish, twin-tone) -----------
            float3 shallowTint = float3(0.32, 0.62, 0.55); // turquoise
            float3 deepTint    = float3(0.04, 0.18, 0.22); // dark teal
            float  d1          = saturate(depth01 * 1.3);
            float3 waterTint   = lerp(shallowTint, deepTint, d1);
            // Beer's law: light absorbed exponentially with depth.
            float3 absorption  = exp(-float3(0.45, 0.18, 0.10) * (depth01 * 6.0));
            bedCol *= absorption;

            // ---- 4. Sky gradient reflection (procedural skybox) --------
            float3 skyZenith   = float3(0.30, 0.50, 0.78);
            float3 skyHorizon  = float3(0.72, 0.82, 0.92);
            // Reflected view direction's Y selects gradient row.
            float3 R           = reflect(-V, Nw);
            float  skyT        = saturate(R.y * 0.5 + 0.5);
            float3 skyCol      = lerp(skyHorizon, skyZenith, skyT);

            // ---- 5. Schlick fresnel (water F0 = 0.02) ------------------
            float NdotV = saturate(dot(Nw, V));
            float fres  = 0.02 + 0.98 * pow(1.0 - NdotV, 5.0);

            // ---- 6. Sun glitter: tight Blinn-Phong with stochastic mask -
            float3 Hh   = normalize(Lw + V);
            float  spec = pow(saturate(dot(Nw, Hh)), 220.0);
            float  glint = frac(sin(dot(i.wpos.xz * 1.7 + t * 0.5,
                                        float2(12.9898, 78.233))) * 43758.5453);
            spec *= 0.55 + 0.45 * glint;

            // ---- 7. Compose surface vs lakebed ------------------------
            // Underwater colour = lakebed shaded by absorption + ambient tint.
            float3 underwater = lerp(bedCol, waterTint * 1.10, saturate(d1 * 0.65));
            // Above-water reflection = sky.
            float3 surface    = lerp(underwater, skyCol, fres);
            surface          += spec * float3(1.10, 1.04, 0.92) * 1.4;

            // ---- 8. Foam at shoreline (depth-driven, animated) --------
            float foamBand = 1.0 - saturate(abs(below - 0.06) / 0.45);
            float foamN    = 0.5 + 0.5 * sin(wp1.x * 5.0 + wp1.y * 4.0 + t * 1.8);
            float foam     = foamBand * foamBand * (0.30 + 0.30 * foamN);
            surface = lerp(surface, float3(0.94, 0.96, 0.98), saturate(foam));

            // ---- 9. Wet-shore darkening just above the waterline ------
            // Below waterline by < 5cm we're really wet rock/sand: darken
            // and tint slightly toward the water colour for continuity.
            if (below < 0.0)
            {
                float wetMix = saturate((-below) / 0.30);
                col = lerp(surface, col * 0.70, wetMix);
            }
            else
            {
                col = surface;
            }
        }
    }

            // Brush ring tint on terrain (subtle inner glow)
    if (BrushInfo.w > 0.5)
    {
        float2 d = float2(i.uv.x*(MapInfo.x-1) - BrushInfo.x,
                          i.uv.y*(MapInfo.y-1) - BrushInfo.y);
        float r = length(d);
        float ring = 1.0 - saturate(abs(r - BrushInfo.z) / 1.5);
        col = lerp(col, float3(1.0, 0.9, 0.2), ring * 0.35);
        // Falloff ring at ~55% radius (matches CPU brush kernel).
        float ring2 = 1.0 - saturate(abs(r - BrushInfo.z * 0.55) / 1.0);
        col = lerp(col, float3(1.0, 0.65, 0.1), ring2 * 0.30);
        float inside = 1.0 - smoothstep(BrushInfo.z*0.0, BrushInfo.z, r);
        col = lerp(col, col * 1.08, inside * 0.20);
    }

    // Chunk grid overlay (DebugInfo.w = chunk size in samples; 0 = off).
    if (DebugInfo.w > 0.5)
    {
        float chunk = DebugInfo.w;
        float2 sxy  = float2(i.uv.x*(MapInfo.x-1), i.uv.y*(MapInfo.y-1));
        float2 g    = abs(frac(sxy / chunk + 0.5) - 0.5);
        float2 grad = fwidth(sxy / chunk);
        float2 ln   = smoothstep(grad, float2(0,0), g);
        float  k    = saturate(max(ln.x, ln.y));
        col = lerp(col, float3(0.05, 0.05, 0.07), k * 0.55);
    }
)HLSL"
R"HLSL(
    // Debug visualization overrides (F4/F5).
    if (DebugInfo.x > 1.5)
    {
        // Slope: white = flat, red = steep.
        float s = 1.0 - saturate(N.y);
        return float4(s, 1.0 - s, 0.0, 1.0);
    }
    else if (DebugInfo.x > 0.5)
    {
        // Height: normalized greyscale across the map's range.
        float hn = saturate((i.h - DebugInfo.y) / max(0.001, DebugInfo.z));
        return float4(hn, hn, hn, 1.0);
    }

    // Distance fog: atmospheric haze that fades far terrain into the sky color.
    // Exponential squared curve matches real-world aerial perspective better
    // than linear fog and avoids the "suddenly visible" look at the far plane.
    {
        float camDist = distance(CamPos.xyz, i.wpos);
        float fogStart = MapInfo.x * MapInfo.z * 0.35;
        float fogEnd   = MapInfo.x * MapInfo.z * 1.60;
        float f = saturate((camDist - fogStart) / max(1.0, fogEnd - fogStart));
        f = f * f;
        float3 fogCol = float3(0.62, 0.72, 0.68);
        col = lerp(col, fogCol, f * 0.75);
    }

    return float4(col, 1.0);
}

// -------- Brush ring (line strip) reuses heightmap displacement --------
struct VSBOut { float4 pos : SV_POSITION; };

VSBOut VSBrush(VSIn i)
{
    VSBOut o;
    float W = MapInfo.x, H = MapInfo.y, cs = MapInfo.z;
    float h = SampleH(i.uv) + 0.4; // lift slightly above terrain
    float3 wpos = float3(i.uv.x * (W-1) * cs, h, i.uv.y * (H-1) * cs);
    o.pos = mul(float4(wpos,1), ViewProj);
    return o;
}

float4 PSBrush(VSBOut i) : SV_Target
{
    return float4(1.0, 0.85, 0.10, 1.0);
}

// -------- Skirt: thick soil/rock band around the perimeter --------
// Vertex carries (u, v, isBottom). Top vertices follow the terrain heightmap;
// bottom vertices sit a fixed distance below so the side wall has uniform thickness.
struct VSSkirtIn  { float3 uvb : TEXCOORD0; };
struct VSSkirtOut {
    float4 pos  : SV_POSITION;
    float3 wpos : TEXCOORD0;
    float  isBot: TEXCOORD1;
    float3 nrm  : TEXCOORD2;
};

VSSkirtOut VSSkirt(VSSkirtIn vin)
{
    VSSkirtOut o;
    float W = MapInfo.x, H = MapInfo.y, cs = MapInfo.z;
    float u = vin.uvb.x, v = vin.uvb.y, b = vin.uvb.z;
    const float SkirtDepth = 4.0; // world units of soil thickness

    float topH = SampleH(float2(u, v));
    float h    = lerp(topH, topH - SkirtDepth, b);
    float3 wpos = float3(u * (W - 1) * cs, h, v * (H - 1) * cs);

    // Outward normal: edge UVs are 0 or 1 on exactly one axis, that axis points outside.
    float3 n = float3(0, 0, 0);
    if (u < 0.001) n = float3(-1, 0, 0);
    else if (u > 0.999) n = float3(1, 0, 0);
    if (v < 0.001) n = float3(0, 0, -1);
    else if (v > 0.999) n = float3(0, 0, 1);

    o.pos   = mul(float4(wpos, 1), ViewProj);
    o.wpos  = wpos;
    o.isBot = b;
    o.nrm   = n;
    return o;
}

float4 PSSkirt(VSSkirtOut i) : SV_Target
{
    // Stratified soil: dark loam at bottom, lighter dirt near grass line, with
    // subtle horizontal bands so it doesn't look like a flat painted strip.
    float t = 1.0 - i.isBot;                              // 1 at top, 0 at bottom
    float3 darkSoil  = float3(0.18, 0.11, 0.07);
    float3 midSoil   = float3(0.36, 0.24, 0.14);
    float3 topSoil   = float3(0.48, 0.34, 0.20);
    float3 col = lerp(darkSoil, midSoil, saturate(t * 1.4));
    col        = lerp(col, topSoil, smoothstep(0.65, 1.0, t));

    // Horizontal striations from world Y (sediment lines).
    float strip = 0.5 + 0.5 * sin(i.wpos.y * 4.5);
    col *= 0.88 + 0.12 * strip;

    // Pseudo-noise speckle from world XZ for grain.
    float speck = frac(sin(dot(i.wpos.xz, float2(12.9898, 78.233))) * 43758.5453);
    col *= 0.93 + 0.07 * speck;

    // Cheap directional lighting against the outward face normal.
    float3 L = normalize(-LightDir.xyz);
    float ndl = saturate(dot(normalize(i.nrm), L));
    col *= LightDir.w + (1.0 - LightDir.w) * ndl;

    return float4(col, 1.0);
}
)HLSL";

// -------------------------------------------------------------------------------------
//  GPU init helpers
// -------------------------------------------------------------------------------------
static bool CompileShader(const char* entry, const char* target, ComPtr<ID3DBlob>& blob)
{
    ComPtr<ID3DBlob> err;
    UINT flags = D3DCOMPILE_ENABLE_STRICTNESS;
#ifdef _DEBUG
    flags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#endif
    HRESULT hr = D3DCompile(g_HLSL, std::strlen(g_HLSL), "homec.hlsl", nullptr, nullptr,
                            entry, target, flags, 0, &blob, &err);
    if (FAILED(hr)) {
        if (err) ::MessageBoxA(nullptr, (const char*)err->GetBufferPointer(), entry, MB_ICONERROR);
        return false;
    }
    return true;
}

bool GpuRenderer::Init(HWND hwnd)
{
    UINT flags = 0;
#ifdef _DEBUG
    flags |= D3D11_CREATE_DEVICE_BGRA_SUPPORT;
#endif
    D3D_FEATURE_LEVEL fls[] = { D3D_FEATURE_LEVEL_11_0 };
    D3D_FEATURE_LEVEL gotFL;

    // Pick the discrete adapter (max DedicatedVideoMemory, skip software / Basic Render Driver).
    // Combined with NvOptimusEnablement / AmdPowerXpressRequestHighPerformance exports, this
    // forces the editor onto the dGPU on hybrid laptops.
    ComPtr<IDXGIFactory1> pickFactory;
    ComPtr<IDXGIAdapter1> bestAdapter;
    SIZE_T bestVram = 0;
    if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&pickFactory)))) {
        for (UINT i = 0;; ++i) {
            ComPtr<IDXGIAdapter1> a;
            if (pickFactory->EnumAdapters1(i, &a) == DXGI_ERROR_NOT_FOUND) break;
            DXGI_ADAPTER_DESC1 desc{};
            if (FAILED(a->GetDesc1(&desc))) continue;
            if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;
            if (desc.DedicatedVideoMemory > bestVram) {
                bestVram = desc.DedicatedVideoMemory;
                bestAdapter = a;
            }
        }
    }

    HRESULT hr = D3D11CreateDevice(
        bestAdapter.Get(),
        bestAdapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE,
        nullptr, flags, fls, 1, D3D11_SDK_VERSION, &Dev, &gotFL, &Ctx);
    if (FAILED(hr)) {
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags,
                               fls, 1, D3D11_SDK_VERSION, &Dev, &gotFL, &Ctx);
        if (FAILED(hr)) return false;
    }

    ComPtr<IDXGIDevice> dxgiDev; Dev.As(&dxgiDev);
    ComPtr<IDXGIAdapter> adapter; dxgiDev->GetAdapter(&adapter);
    ComPtr<IDXGIFactory2> factory; adapter->GetParent(IID_PPV_ARGS(&factory));

    RECT rc; GetClientRect(hwnd, &rc);
    UINT w = std::max<LONG>(1, rc.right - rc.left);
    UINT h = std::max<LONG>(1, rc.bottom - rc.top);

    DXGI_SWAP_CHAIN_DESC1 scd{};
    scd.Width = w; scd.Height = h;
    scd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    scd.SampleDesc.Count = 1;
    scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scd.BufferCount = 2;
    scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    scd.Scaling = DXGI_SCALING_STRETCH;
    if (FAILED(factory->CreateSwapChainForHwnd(Dev.Get(), hwnd, &scd, nullptr, nullptr, &Swap)))
        return false;

    OnResize((int)w, (int)h);

    // Shaders
    ComPtr<ID3DBlob> vsT, vsP, hsT, dsT, psT, vsB, psB, vsK, psK;
    if (!CompileShader("VSTerrain",     "vs_5_0", vsT)) return false;
    if (!CompileShader("VSTerrainPass", "vs_5_0", vsP)) return false;
    if (!CompileShader("HSTerrain",     "hs_5_0", hsT)) return false;
    if (!CompileShader("DSTerrain",     "ds_5_0", dsT)) return false;
    if (!CompileShader("PSTerrain",     "ps_5_0", psT)) return false;
    if (!CompileShader("VSBrush",       "vs_5_0", vsB)) return false;
    if (!CompileShader("PSBrush",       "ps_5_0", psB)) return false;
    if (!CompileShader("VSSkirt",       "vs_5_0", vsK)) return false;
    if (!CompileShader("PSSkirt",       "ps_5_0", psK)) return false;

    Dev->CreateVertexShader(vsT->GetBufferPointer(), vsT->GetBufferSize(), nullptr, &VSTerrain);
    Dev->CreateVertexShader(vsP->GetBufferPointer(), vsP->GetBufferSize(), nullptr, &VSTerrainPass);
    Dev->CreateHullShader  (hsT->GetBufferPointer(), hsT->GetBufferSize(), nullptr, &HSTerrain);
    Dev->CreateDomainShader(dsT->GetBufferPointer(), dsT->GetBufferSize(), nullptr, &DSTerrain);
    Dev->CreatePixelShader (psT->GetBufferPointer(), psT->GetBufferSize(), nullptr, &PSTerrain);
    Dev->CreateVertexShader(vsB->GetBufferPointer(), vsB->GetBufferSize(), nullptr, &VSBrush);
    Dev->CreatePixelShader (psB->GetBufferPointer(), psB->GetBufferSize(), nullptr, &PSBrush);
    Dev->CreateVertexShader(vsK->GetBufferPointer(), vsK->GetBufferSize(), nullptr, &VSSkirt);
    Dev->CreatePixelShader (psK->GetBufferPointer(), psK->GetBufferSize(), nullptr, &PSSkirt);

    D3D11_INPUT_ELEMENT_DESC il[] = {
        {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0}
    };
    Dev->CreateInputLayout(il,1,vsT->GetBufferPointer(),vsT->GetBufferSize(),&ILTerrain);
    Dev->CreateInputLayout(il,1,vsB->GetBufferPointer(),vsB->GetBufferSize(),&ILBrush);

    D3D11_INPUT_ELEMENT_DESC ilK[] = {
        {"TEXCOORD",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0}
    };
    Dev->CreateInputLayout(ilK,1,vsK->GetBufferPointer(),vsK->GetBufferSize(),&ILSkirt);

    // Constant buffer
    D3D11_BUFFER_DESC cbd{};
    cbd.ByteWidth = sizeof(CBPerFrame);
    cbd.Usage = D3D11_USAGE_DEFAULT;
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    Dev->CreateBuffer(&cbd, nullptr, &CB);

    // Sampler / states
    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    Dev->CreateSamplerState(&sd, &SampLin);

    {
        D3D11_SAMPLER_DESC sw{};
        sw.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sw.AddressU = sw.AddressV = sw.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
        sw.MaxLOD = D3D11_FLOAT32_MAX;
        Dev->CreateSamplerState(&sw, &SampWrap);
    }

    // 1x1 white dummy texture for unused layer slots.
    {
        uint32_t white = 0xFFFFFFFFu;
        D3D11_TEXTURE2D_DESC td{};
        td.Width = 1; td.Height = 1; td.MipLevels = 1; td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_IMMUTABLE;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA sub{ &white, 4, 0 };
        Dev->CreateTexture2D(&td, &sub, &DummyWhite);
        Dev->CreateShaderResourceView(DummyWhite.Get(), nullptr, &DummyWhiteSRV);
        for (int i = 0; i < kMaxLayers; ++i) LayerSRV[i] = DummyWhiteSRV;
    }

    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_BACK;
    rd.DepthClipEnable = TRUE; rd.FrontCounterClockwise = FALSE;
    Dev->CreateRasterizerState(&rd, &RSSolid);
    rd.FillMode = D3D11_FILL_WIREFRAME; rd.CullMode = D3D11_CULL_NONE;
    Dev->CreateRasterizerState(&rd, &RSWire);

    D3D11_DEPTH_STENCIL_DESC dsd{};
    dsd.DepthEnable = TRUE;
    dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    dsd.DepthFunc = D3D11_COMPARISON_LESS;
    Dev->CreateDepthStencilState(&dsd, &DSS);

    D3D11_BLEND_DESC bd{};
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    Dev->CreateBlendState(&bd, &BSOpaque);

    // Splat created on demand per map (EnsureSplat).

    BuildGrid();

    // Brush ring dynamic VB (outer shape + inner falloff ring + stroke preview, up to 1024 verts)
    {
        D3D11_BUFFER_DESC vbd{};
        vbd.ByteWidth = sizeof(float) * 2 * 1024;
        vbd.Usage = D3D11_USAGE_DYNAMIC;
        vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        vbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        Dev->CreateBuffer(&vbd, nullptr, &VBBrush);
    }

    return true;
}

void GpuRenderer::OnResize(int w, int h)
{
    if (!Swap || w <= 0 || h <= 0) return;
    Ctx->OMSetRenderTargets(0, nullptr, nullptr);
    RTV.Reset(); DSV.Reset(); DepthTex.Reset();

    Swap->ResizeBuffers(0, (UINT)w, (UINT)h, DXGI_FORMAT_UNKNOWN, 0);

    ComPtr<ID3D11Texture2D> back;
    Swap->GetBuffer(0, IID_PPV_ARGS(&back));
    Dev->CreateRenderTargetView(back.Get(), nullptr, &RTV);

    D3D11_TEXTURE2D_DESC dd{};
    dd.Width = w; dd.Height = h; dd.MipLevels = 1; dd.ArraySize = 1;
    dd.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    dd.SampleDesc.Count = 1; dd.Usage = D3D11_USAGE_DEFAULT;
    dd.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    Dev->CreateTexture2D(&dd, nullptr, &DepthTex);
    Dev->CreateDepthStencilView(DepthTex.Get(), nullptr, &DSV);
}

void GpuRenderer::BuildGrid()
{
    const int N = GridN;
    std::vector<XMFLOAT2> uv; uv.reserve(N * N);
    for (int y = 0; y < N; ++y)
        for (int x = 0; x < N; ++x)
            uv.emplace_back((float)x / (N - 1), (float)y / (N - 1));

    std::vector<uint32_t> idx; idx.reserve((N - 1) * (N - 1) * 6);
    for (int y = 0; y < N - 1; ++y) {
        for (int x = 0; x < N - 1; ++x) {
            uint32_t i0 = y * N + x;
            uint32_t i1 = i0 + 1;
            uint32_t i2 = i0 + N;
            uint32_t i3 = i2 + 1;
            idx.push_back(i0); idx.push_back(i2); idx.push_back(i1);
            idx.push_back(i1); idx.push_back(i2); idx.push_back(i3);
        }
    }
    IndexCount = (UINT)idx.size();

    D3D11_BUFFER_DESC vbd{}; vbd.ByteWidth = (UINT)(uv.size() * sizeof(XMFLOAT2));
    vbd.Usage = D3D11_USAGE_IMMUTABLE; vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA sd{ uv.data(),0,0 };
    Dev->CreateBuffer(&vbd, &sd, &VBGrid);

    D3D11_BUFFER_DESC ibd{}; ibd.ByteWidth = (UINT)(idx.size() * sizeof(uint32_t));
    ibd.Usage = D3D11_USAGE_IMMUTABLE; ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
    D3D11_SUBRESOURCE_DATA isd{ idx.data(),0,0 };
    Dev->CreateBuffer(&ibd, &isd, &IBGrid);

    // ---- Skirt: 4 perimeter sides x (segs+1) x 2 verts (top/bottom) ----
    // Top vertex Y is computed from heightmap in the VS; bottom Y is top - SkirtDepth.
    const int SkirtSegs = 64;
    struct SkirtV { float u, v, b; };
    std::vector<SkirtV>   sv;  sv.reserve(4 * (SkirtSegs + 1) * 2);
    std::vector<uint32_t> sIdx; sIdx.reserve(4 * SkirtSegs * 6);

    auto pushSide = [&](float u0, float v0, float u1, float v1) {
        uint32_t base = (uint32_t)sv.size();
        for (int i = 0; i <= SkirtSegs; ++i) {
            float t = (float)i / SkirtSegs;
            float u = u0 + (u1 - u0) * t;
            float v = v0 + (v1 - v0) * t;
            sv.push_back({ u, v, 0.f }); // top
            sv.push_back({ u, v, 1.f }); // bottom
        }
        for (int i = 0; i < SkirtSegs; ++i) {
            uint32_t i0 = base + i * 2;
            uint32_t i1 = i0 + 1;
            uint32_t i2 = i0 + 2;
            uint32_t i3 = i0 + 3;
            // Outward winding so cull-back keeps the visible face.
            sIdx.push_back(i0); sIdx.push_back(i1); sIdx.push_back(i2);
            sIdx.push_back(i2); sIdx.push_back(i1); sIdx.push_back(i3);
        }
    };
    pushSide(0.f, 0.f, 1.f, 0.f); // south  v=0  (-Z face)
    pushSide(1.f, 1.f, 0.f, 1.f); // north  v=1  (+Z face), reversed for outward winding
    pushSide(0.f, 1.f, 0.f, 0.f); // west   u=0  (-X face)
    pushSide(1.f, 0.f, 1.f, 1.f); // east   u=1  (+X face)

    SkirtIndexCount = (UINT)sIdx.size();

    D3D11_BUFFER_DESC svbd{}; svbd.ByteWidth = (UINT)(sv.size() * sizeof(SkirtV));
    svbd.Usage = D3D11_USAGE_IMMUTABLE; svbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA svsd{ sv.data(), 0, 0 };
    Dev->CreateBuffer(&svbd, &svsd, &VBSkirt);

    D3D11_BUFFER_DESC sibd{}; sibd.ByteWidth = (UINT)(sIdx.size() * sizeof(uint32_t));
    sibd.Usage = D3D11_USAGE_IMMUTABLE; sibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
    D3D11_SUBRESOURCE_DATA sisd{ sIdx.data(), 0, 0 };
    Dev->CreateBuffer(&sibd, &sisd, &IBSkirt);
}

void GpuRenderer::EnsureHeightmap(int w, int h)
{
    if (HTex && HW == w && HH == h) return;
    HTex.Reset(); HSRV.Reset();
    HW = w; HH = h;
    D3D11_TEXTURE2D_DESC td{};
    td.Width = w; td.Height = h; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R32_FLOAT;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    Dev->CreateTexture2D(&td, nullptr, &HTex);
    Dev->CreateShaderResourceView(HTex.Get(), nullptr, &HSRV);
}

void GpuRenderer::UploadFullHeightmap(const TG::TerrainMap& m)
{
    EnsureHeightmap(m.Width, m.Height);
    if (!HTex || m.Heightmap.empty()) return;
    Ctx->UpdateSubresource(HTex.Get(), 0, nullptr,
                           m.Heightmap.data(),
                           (UINT)(m.Width * sizeof(float)), 0);
}

void GpuRenderer::UploadDirtyChunks(TG::HomecTerrainGenerator& gen)
{
    if (!gen.HasMap()) return;
    auto& m = gen.GetCurrentMapMutable();
    EnsureHeightmap(m.Width, m.Height);
    auto chunks = gen.GetDirtyChunks();
    if (chunks.empty()) return;
    int cs = gen.GetChunkSize();
    UINT srcPitch = (UINT)(m.Width * sizeof(float));
    for (auto& c : chunks) {
        int x0 = c.X * cs;
        int y0 = c.Y * cs;
        int x1 = std::min(x0 + cs, m.Width);
        int y1 = std::min(y0 + cs, m.Height);
        if (x1 <= x0 || y1 <= y0) continue;
        D3D11_BOX box{ (UINT)x0,(UINT)y0,0,(UINT)x1,(UINT)y1,1 };
        const float* src = &m.Heightmap[(size_t)y0 * m.Width + x0];
        Ctx->UpdateSubresource(HTex.Get(), 0, &box, src, srcPitch, 0);
    }
    gen.ClearDirtyChunks();
}

void GpuRenderer::EnsureSplat(int w, int h)
{
    if (SplatTex[0] && SW == w && SH == h) return;
    for (int s = 0; s < kSplatCount; ++s) { SplatTex[s].Reset(); SplatSRV[s].Reset(); }
    SW = w; SH = h;
    D3D11_TEXTURE2D_DESC td{};
    td.Width = w; td.Height = h; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    for (int s = 0; s < kSplatCount; ++s) {
        Dev->CreateTexture2D(&td, nullptr, &SplatTex[s]);
        Dev->CreateShaderResourceView(SplatTex[s].Get(), nullptr, &SplatSRV[s]);
    }
}

void GpuRenderer::UploadFullSplat()
{
    if (g_GrassMask.empty() || g_GrassW <= 0 || g_GrassH <= 0) return;
    EnsureSplat(g_GrassW, g_GrassH);
    const size_t sliceBytes = (size_t)g_GrassW * g_GrassH * 4;
    for (int s = 0; s < kSplatCount; ++s) {
        Ctx->UpdateSubresource(SplatTex[s].Get(), 0, nullptr,
                               g_GrassMask.data() + s * sliceBytes,
                               (UINT)(g_GrassW * 4), 0);
    }
    GrassDirtyClear();
}

void GpuRenderer::UploadSplatDirty()
{
    if (!GrassHasDirty() || g_GrassMask.empty()) return;
    EnsureSplat(g_GrassW, g_GrassH);
    int x0 = std::clamp((int)g_GrassDirty.left,   0, g_GrassW);
    int y0 = std::clamp((int)g_GrassDirty.top,    0, g_GrassH);
    int x1 = std::clamp((int)g_GrassDirty.right,  0, g_GrassW);
    int y1 = std::clamp((int)g_GrassDirty.bottom, 0, g_GrassH);
    if (x1 > x0 && y1 > y0) {
        D3D11_BOX box{ (UINT)x0,(UINT)y0,0,(UINT)x1,(UINT)y1,1 };
        const size_t sliceBytes = (size_t)g_GrassW * g_GrassH * 4;
        for (int s = 0; s < kSplatCount; ++s) {
            const uint8_t* src = g_GrassMask.data() + s * sliceBytes
                               + ((size_t)y0 * g_GrassW + x0) * 4;
            Ctx->UpdateSubresource(SplatTex[s].Get(), 0, &box, src,
                                   (UINT)(g_GrassW * 4), 0);
        }
    }
    GrassDirtyClear();
}

void GpuRenderer::UpdateBrushRing()
{
    if (!g_PickValid || !g_Gen.HasMap()) { BrushVerts = 0; BrushVertsInner = 0; BrushVertsStroke = 0; return; }
    auto& m = g_Gen.GetCurrentMap();

    // Single source of truth: ask the tool layer what the preview should look
    // like. InnerRadius is tool-aware (Road core, River channel, Lake basin,
    // Plateau body; default = 55% falloff core).
    TG::TerrainBrushParams params = BuildBrushParams();
    TG::BrushPreviewState  pv     = TG::BrushTools::MakePreview(params, g_PickX, g_PickY, g_PickValid);
    const float r  = (pv.OuterRadius > 0.f) ? pv.OuterRadius : (float)g_BrushSize;
    const float fr = (pv.InnerRadius > 0.f) ? pv.InnerRadius : r * 0.55f;

    // Build a closed polyline that traces the current brush shape.
    constexpr int kMaxV = 960;
    float pts[kMaxV * 2];
    int n = 0;
    auto push = [&](float ox, float oy) {
        if (n >= kMaxV) return;
        pts[n * 2 + 0] = ox; pts[n * 2 + 1] = oy; ++n;
    };

    switch (g_BrushShape) {
    case BrushShape::Square: {
        push(-r, -r); push( r, -r); push( r,  r); push(-r,  r); push(-r, -r);
        break;
    }
    case BrushShape::Diamond: {
        push( 0, -r); push( r,  0); push( 0,  r); push(-r,  0); push( 0, -r);
        break;
    }
    case BrushShape::Trapezoid: {
        float topHalf = r * 0.45f, botHalf = r;
        push(-topHalf, -r); push(topHalf, -r);
        push( botHalf,  r); push(-botHalf, r);
        push(-topHalf, -r);
        break;
    }
    case BrushShape::Ellipse: {
        const int segs = 64;
        float ry = r * 0.6f;
        for (int i = 0; i <= segs; ++i) {
            float a = (float)i / segs * XM_2PI;
            push(std::cos(a) * r, std::sin(a) * ry);
        }
        break;
    }
    case BrushShape::Circle:
    default: {
        const int segs = 64;
        for (int i = 0; i <= segs; ++i) {
            float a = (float)i / segs * XM_2PI;
            push(std::cos(a) * r, std::sin(a) * r);
        }
        break;
    }
    }

    BrushVerts = (UINT)n;
    if (BrushVerts == 0) { BrushVertsInner = 0; BrushVertsStroke = 0; return; }

    // Inner core ring -- radius supplied by MakePreview so it matches the
    // actual tool semantics (Road core, River channel, Lake basin, etc.).
    int innerStart = n;
    {
        const int segs = 32;
        float ry = (g_BrushShape == BrushShape::Ellipse) ? fr * 0.6f : fr;
        for (int i = 0; i <= segs; ++i) {
            float a = (float)i / segs * XM_2PI;
            push(std::cos(a) * fr, std::sin(a) * ry);
        }
    }
    BrushVertsInner = (UINT)(n - innerStart);

    // Stroke preview polyline (Road/River, sample-space). Stored as offsets
    // from the cursor so the per-vertex transform converts them into the same
    // UV space as the ring. Anchored to the live cursor so the line chases the
    // mouse before each carve commits.
    int strokeStart = n;
    if (!g_StrokePreview.empty()) {
        for (auto& sp : g_StrokePreview) {
            push(sp.x - g_PickX, sp.y - g_PickY);
            if (n >= kMaxV) break;
        }
        if (n < kMaxV) push(0.f, 0.f);
    }
    BrushVertsStroke = (UINT)(n - strokeStart);
    if (BrushVertsStroke < 2) { n = strokeStart; BrushVertsStroke = 0; }

    D3D11_MAPPED_SUBRESOURCE ms{};
    if (FAILED(Ctx->Map(VBBrush.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &ms))) {
        BrushVerts = 0; BrushVertsInner = 0; BrushVertsStroke = 0; return;
    }
    float* dst = (float*)ms.pData;
    for (int i = 0; i < n; ++i) {
        float sx = std::clamp(g_PickX + pts[i * 2 + 0], 0.f, (float)(m.Width - 1));
        float sy = std::clamp(g_PickY + pts[i * 2 + 1], 0.f, (float)(m.Height - 1));
        dst[i * 2 + 0] = sx / (m.Width - 1);
        dst[i * 2 + 1] = sy / (m.Height - 1);
    }
    Ctx->Unmap(VBBrush.Get(), 0);
}

void GpuRenderer::Render(struct ImDrawData* drawData)
{
    if (!Swap) return;

    // Push dirty chunks first
    UploadDirtyChunks(g_Gen);
    UploadSplatDirty();
    UpdateBrushRing();

    float clear[4] = { 0.10f, 0.13f, 0.18f, 1.f };
    Ctx->OMSetRenderTargets(1, RTV.GetAddressOf(), DSV.Get());
    Ctx->ClearRenderTargetView(RTV.Get(), clear);
    Ctx->ClearDepthStencilView(DSV.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.f, 0);

    D3D11_VIEWPORT vp{ 0,0,(float)g_CanvasW,(float)g_CanvasH,0,1 };
    Ctx->RSSetViewports(1, &vp);

    if (!g_Gen.HasMap() || !HSRV) {
        if (drawData)
            ImGui_ImplDX11_RenderDrawData(drawData);
        Swap->Present(1, 0);
        return;
    }

    auto& m = g_Gen.GetCurrentMap();

    // Camera matrices
    XMVECTOR up = XMVectorSet(0, 1, 0, 0);
    float cy = std::cos(g_Cam.SPitch), sy = std::sin(g_Cam.SPitch);
    XMVECTOR off = XMVectorSet(g_Cam.SDistance * cy * std::cos(g_Cam.SYaw),
                               g_Cam.SDistance * sy,
                               g_Cam.SDistance * cy * std::sin(g_Cam.SYaw), 0);
    XMVECTOR tgt = XMLoadFloat3(&g_Cam.STarget);
    XMVECTOR eye = XMVectorAdd(tgt, off);
    XMMATRIX V = XMMatrixLookAtLH(eye, tgt, up);
    XMMATRIX P = XMMatrixPerspectiveFovLH(XMConvertToRadians(60.f),
                  (float)g_CanvasW / std::max(1, g_CanvasH), 0.5f, 8000.f);
    XMMATRIX VP = XMMatrixTranspose(V * P);

    // Store the non-transposed matrix so the CPU spawn-pin projection in
    // DrawEditorUI.inl can call ProjectWorldToScreen() each frame.
    XMStoreFloat4x4(&g_LastVPRaw, V * P);

    CBPerFrame cb{};
    XMStoreFloat4x4(&cb.ViewProj, VP);
    cb.MapInfo = { (float)m.Width, (float)m.Height, m.CellSize, 1.f };
    cb.LightDir = { -0.4f, -1.f, -0.3f, 0.35f };
    XMStoreFloat3((XMFLOAT3*)&cb.CamPos, eye);
    cb.CamPos.w = (float)GetTickCount() * 0.001f;
    cb.BrushInfo = { g_PickX, g_PickY, (float)g_BrushSize, g_PickValid ? 1.f : 0.f };
    for (int s = 0; s < 3; ++s) {
        int b = s * 4;
        cb.LayerHas[s]  = { (b+0 < kMaxLayers && g_LayerHasTex[b+0]) ? 1.f : 0.f,
                            (b+1 < kMaxLayers && g_LayerHasTex[b+1]) ? 1.f : 0.f,
                            (b+2 < kMaxLayers && g_LayerHasTex[b+2]) ? 1.f : 0.f,
                            (b+3 < kMaxLayers && g_LayerHasTex[b+3]) ? 1.f : 0.f };
        cb.LayerTile[s] = { (b+0 < kMaxLayers) ? g_LayerTile[b+0] : 1.f,
                            (b+1 < kMaxLayers) ? g_LayerTile[b+1] : 1.f,
                            (b+2 < kMaxLayers) ? g_LayerTile[b+2] : 1.f,
                            (b+3 < kMaxLayers) ? g_LayerTile[b+3] : 1.f };
    }
    cb.WaterInfo = { g_WaterLevel, 1.f, 0.f, 0.f };
    {
        float hMin = m.Heightmap.empty() ? 0.f : m.Heightmap[0];
        float hMax = hMin;
        for (float h : m.Heightmap) { if (h < hMin) hMin = h; if (h > hMax) hMax = h; }
        cb.DebugInfo = { (float)g_DebugMode, hMin, std::max(1e-3f, hMax - hMin),
                         g_ChunkGrid ? (float)g_Gen.GetChunkSize() : 0.f };
    }
    Ctx->UpdateSubresource(CB.Get(), 0, nullptr, &cb, 0, 0);

    // Terrain
    Ctx->IASetInputLayout(ILTerrain.Get());
    UINT stride = sizeof(XMFLOAT2), offs = 0;
    Ctx->IASetVertexBuffers(0, 1, VBGrid.GetAddressOf(), &stride, &offs);
    Ctx->IASetIndexBuffer(IBGrid.Get(), DXGI_FORMAT_R32_UINT, 0);

    ID3D11ShaderResourceView* hsrv[1] = { HSRV.Get() };

    if (g_Tessellation) {
        // Reuse existing triangle index buffer as 3-control-point patches.
        Ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST);
        Ctx->VSSetShader(VSTerrainPass.Get(), nullptr, 0);
        Ctx->HSSetShader(HSTerrain.Get(), nullptr, 0);
        Ctx->DSSetShader(DSTerrain.Get(), nullptr, 0);
        // HS samples heightmap for tess factor; DS samples for displacement + normals.
        Ctx->HSSetConstantBuffers(0, 1, CB.GetAddressOf());
        Ctx->HSSetShaderResources(0, 1, hsrv);
        Ctx->HSSetSamplers(0, 1, SampLin.GetAddressOf());
        Ctx->DSSetConstantBuffers(0, 1, CB.GetAddressOf());
        Ctx->DSSetShaderResources(0, 1, hsrv);
        Ctx->DSSetSamplers(0, 1, SampLin.GetAddressOf());
    } else {
        Ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        Ctx->VSSetShader(VSTerrain.Get(), nullptr, 0);
        Ctx->HSSetShader(nullptr, nullptr, 0);
        Ctx->DSSetShader(nullptr, nullptr, 0);
        Ctx->VSSetConstantBuffers(0, 1, CB.GetAddressOf());
        Ctx->VSSetShaderResources(0, 1, hsrv);
        Ctx->VSSetSamplers(0, 1, SampLin.GetAddressOf());
    }

    Ctx->PSSetShader(PSTerrain.Get(), nullptr, 0);
    Ctx->PSSetConstantBuffers(0, 1, CB.GetAddressOf());
    {
        ID3D11ShaderResourceView* psSrvs[14] = {
            HSRV.Get(),
            SplatSRV[0].Get(), SplatSRV[1].Get(), SplatSRV[2].Get(),
            LayerSRV[0].Get(), LayerSRV[1].Get(), LayerSRV[2].Get(), LayerSRV[3].Get(),
            LayerSRV[4].Get(), LayerSRV[5].Get(), LayerSRV[6].Get(), LayerSRV[7].Get(),
            LayerSRV[8].Get(), LayerSRV[9].Get()
        };
        Ctx->PSSetShaderResources(0, 14, psSrvs);
        ID3D11SamplerState* psSamps[2] = { SampLin.Get(), SampWrap.Get() };
        Ctx->PSSetSamplers(0, 2, psSamps);
    }

    Ctx->RSSetState(g_Wireframe ? RSWire.Get() : RSSolid.Get());
    Ctx->OMSetDepthStencilState(DSS.Get(), 0);
    float bf[4] = { 0,0,0,0 };
    Ctx->OMSetBlendState(BSOpaque.Get(), bf, 0xFFFFFFFF);
    Ctx->DrawIndexed(IndexCount, 0, 0);

    // Unbind tess stages so subsequent draws (skirt / brush ring) aren't tessellated.
    if (g_Tessellation) {
        Ctx->HSSetShader(nullptr, nullptr, 0);
        Ctx->DSSetShader(nullptr, nullptr, 0);
    }

    // ---- Skirt (soil thickness around perimeter) ----
    if (SkirtIndexCount > 0 && !g_Wireframe)
    {
        Ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        Ctx->IASetInputLayout(ILSkirt.Get());
        UINT sStride = sizeof(float) * 3, sOffs = 0;
        Ctx->IASetVertexBuffers(0, 1, VBSkirt.GetAddressOf(), &sStride, &sOffs);
        Ctx->IASetIndexBuffer(IBSkirt.Get(), DXGI_FORMAT_R32_UINT, 0);
        Ctx->VSSetShader(VSSkirt.Get(), nullptr, 0);
        Ctx->VSSetConstantBuffers(0, 1, CB.GetAddressOf());
        // VS samples heightmap (t0) for the top edge displacement.
        ID3D11ShaderResourceView* vsSrvs[1] = { HSRV.Get() };
        Ctx->VSSetShaderResources(0, 1, vsSrvs);
        Ctx->VSSetSamplers(0, 1, SampLin.GetAddressOf());
        Ctx->PSSetShader(PSSkirt.Get(), nullptr, 0);
        Ctx->PSSetConstantBuffers(0, 1, CB.GetAddressOf());
        Ctx->RSSetState(RSSolid.Get());
        Ctx->DrawIndexed(SkirtIndexCount, 0, 0);
    }

    // Brush ring (line strip on top of terrain): outer shape + inner falloff ring.
    if (BrushVerts > 0) {
        Ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP);
        Ctx->IASetInputLayout(ILBrush.Get());
        UINT s2 = sizeof(float) * 2, o2 = 0;
        Ctx->IASetVertexBuffers(0, 1, VBBrush.GetAddressOf(), &s2, &o2);
        Ctx->VSSetShader(VSBrush.Get(), nullptr, 0);
        Ctx->PSSetShader(PSBrush.Get(), nullptr, 0);
        Ctx->RSSetState(RSSolid.Get());
        Ctx->Draw(BrushVerts, 0);
        if (BrushVertsInner > 0) {
            Ctx->Draw(BrushVertsInner, BrushVerts);
        }
        if (BrushVertsStroke > 0) {
            Ctx->Draw(BrushVertsStroke, BrushVerts + BrushVertsInner);
        }
    }

    if (drawData)
        ImGui_ImplDX11_RenderDrawData(drawData);

    Swap->Present(1, 0);
}

// =====================================================================================
//  Procedural noise (used by mountain brush for ridged / fbm shapes)
// =====================================================================================
static inline float HashF(int x, int y)
{
    uint32_t h = (uint32_t)(x * 374761393) ^ (uint32_t)(y * 668265263);
    h = (h ^ (h >> 13)) * 1274126177u;
    return (h & 0xFFFF) / 65535.0f;
}
static inline float SmoothLerp(float a, float b, float t) { return a + (b - a) * (t * t * (3.f - 2.f * t)); }
static float ValueNoise2(float x, float y)
{
    int xi = (int)std::floor(x), yi = (int)std::floor(y);
    float xf = x - xi, yf = y - yi;
    float a = HashF(xi,     yi),     b = HashF(xi + 1, yi);
    float c = HashF(xi,     yi + 1), d = HashF(xi + 1, yi + 1);
    return SmoothLerp(SmoothLerp(a, b, xf), SmoothLerp(c, d, xf), yf);
}
static float Fbm2(float x, float y, int octaves)
{
    float amp = 1.f, freq = 1.f, sum = 0.f, norm = 0.f;
    for (int i = 0; i < octaves; ++i) {
        sum  += amp * ValueNoise2(x * freq, y * freq);
        norm += amp;
        amp  *= 0.5f;
        freq *= 2.0f;
    }
    return sum / std::max(1e-6f, norm); // 0..1
}

// =====================================================================================
//  Brush footprint shape mask. Returns a weight in [0,1]: 1 fully inside the shape,
//  0 outside, with a small smooth edge so the masked brush blends in.
// =====================================================================================
static float BrushShapeWeight(float dx, float dy, float r, BrushShape shape)
{
    if (r <= 0.f) return 0.f;
    float ax = std::fabs(dx), ay = std::fabs(dy);
    // "sd" is a signed distance: <=0 inside the shape, >0 outside, in pixel units.
    float sd;
    switch (shape) {
    case BrushShape::Square:
        sd = std::max(ax, ay) - r;
        break;
    case BrushShape::Diamond:
        sd = (ax + ay) - r;
        break;
    case BrushShape::Ellipse: {
        // Wider than tall (2:1.2 aspect).
        float ry = r * 0.6f;
        float ux = dx / r, uy = dy / std::max(0.0001f, ry);
        float k  = std::sqrt(ux * ux + uy * uy);
        sd = (k - 1.f) * r;
        break;
    }
    case BrushShape::Trapezoid: {
        // Wider at the bottom (+y) than the top (-y).
        if (ay > r) { sd = ay - r; break; }
        float t = (dy + r) / (2.f * r);   // 0 top..1 bottom
        if (t < 0.f) t = 0.f; if (t > 1.f) t = 1.f;
        float halfW = r * (0.45f + 0.55f * t); // top 45% .. bottom 100%
        sd = std::max(ax - halfW, ay - r);
        break;
    }
    case BrushShape::Circle:
    default:
        sd = std::sqrt(dx * dx + dy * dy) - r;
        break;
    }
    // Smooth edge: 1 inside, smoothstep to 0 across the last few pixels of the boundary.
    float edge = std::max(1.f, r * 0.08f);
    float t = -sd / edge; // >=1 well inside, <=0 outside
    if (t <= 0.f) return 0.f;
    if (t >= 1.f) return 1.f;
    return t * t * (3.f - 2.f * t);
}

// =====================================================================================
static std::string FindTextureDir()
{
    char exe[MAX_PATH]; GetModuleFileNameA(nullptr, exe, MAX_PATH);
    std::string d = exe;
    auto p = d.find_last_of("\\/");
    if (p != std::string::npos) d.resize(p);
    // Walk up looking for Homec.Renderer\assets\Textures\Ground (primary)
    // or the legacy Homec.TerrainEditor\Textures folder.
    std::string probe = d;
    for (int i = 0; i < 8; ++i) {
        std::string cand = probe + "\\Homec.Renderer\\assets\\Textures\\Ground";
        DWORD a = GetFileAttributesA(cand.c_str());
        if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) return cand;
        std::string cand2 = probe + "\\Homec.TerrainEditor\\Textures";
        a = GetFileAttributesA(cand2.c_str());
        if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) return cand2;
        auto pp = probe.find_last_of("\\/"); if (pp == std::string::npos) break;
        probe.resize(pp);
    }
    // Fallback: create a Textures folder next to the exe.
    std::string fb = d + "\\Textures";
    CreateDirectoryA(fb.c_str(), nullptr);
    return fb;
}

static void ScanTextures()
{
    g_TexNames.clear();
    if (!g_hTexCombo) return;
    SendMessageA(g_hTexCombo, CB_RESETCONTENT, 0, 0);
    SendMessageA(g_hTexCombo, CB_ADDSTRING, 0, (LPARAM)"-- none (height bands) --");

    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((g_TextureDir + "\\*.*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::string n = fd.cFileName;
            auto dot = n.find_last_of('.'); if (dot == std::string::npos) continue;
            std::string ext = n.substr(dot + 1);
            for (auto& c : ext) c = (char)tolower((unsigned char)c);
            if (ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "bmp" ||
                ext == "tga" || ext == "tif" || ext == "tiff")
            {
                g_TexNames.push_back(n);
                SendMessageA(g_hTexCombo, CB_ADDSTRING, 0, (LPARAM)n.c_str());
            }
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }

    // Reselect previously-chosen entry if still present.
    int sel = 0;
    if (!g_SelectedTexName.empty()) {
        for (size_t i = 0; i < g_TexNames.size(); ++i)
            if (g_TexNames[i] == g_SelectedTexName) { sel = (int)i + 1; break; }
        if (sel == 0) g_SelectedTexName.clear();
    }
    SendMessageA(g_hTexCombo, CB_SETCURSEL, sel, 0);
}

// =====================================================================================
//  Editor logic (brushes, undo, picking, IO)
// =====================================================================================
static void PushUndo()
{
    if (!g_Gen.HasMap()) return;
    auto& m = g_Gen.GetCurrentMap();
    UndoSnap s; s.W = m.Width; s.H_ = m.Height; s.H = m.Heightmap;
    s.Splat = g_GrassMask;
    g_Undo.push_back(std::move(s));
    if (g_Undo.size() > kUndoMax) g_Undo.erase(g_Undo.begin());
}

static void DoUndo()
{
    if (g_Undo.empty() || !g_Gen.HasMap()) return;
    auto& s = g_Undo.back();
    auto& m = g_Gen.GetCurrentMapMutable();
    if (s.W == m.Width && s.H_ == m.Height) {
        m.Heightmap = s.H;
        g_GR.UploadFullHeightmap(m);
        g_Gen.ClearDirtyChunks();
        if (!s.Splat.empty() && s.Splat.size() == g_GrassMask.size()) {
            g_GrassMask = s.Splat;
            GrassDirtyClear();
            g_GR.UploadFullSplat();
        }
    }
    g_Undo.pop_back();
    InvalidateRect(g_hCanvas, nullptr, FALSE);
}


static void ApplyGrassBrush(int cx, int cy, int radius, float strength, bool erase)
{
    if (g_GrassMask.empty()) return;
    int W = g_GrassW, H = g_GrassH;
    int x0 = std::max(0, cx - radius), x1 = std::min(W - 1, cx + radius);
    int y0 = std::max(0, cy - radius), y1 = std::min(H - 1, cy + radius);
    if (x1 < x0 || y1 < y0) return;
    int active = std::clamp(g_ActiveLayer, 0, kMaxLayers - 1);
    float r2 = (float)radius * radius;
    int delta = (int)std::round(strength * 64.f);
    if (delta < 1) delta = 1;
    const size_t sliceBytes = (size_t)W * H * 4;
    // Pointer helper: weight byte of layer L at pixel (x,y).
    auto weightPtr = [&](int L, int x, int y) -> uint8_t* {
        return &g_GrassMask[(L / 4) * sliceBytes + ((size_t)y * W + x) * 4 + (L % 4)];
    };
    // True spray brush: BINARY stochastic painting. Each pixel either gets a full
    // splat or nothing - no smooth gradient. Inside ~50% of the radius the probability
    // is 1.0 (solid core); from there it tapers to 0 at the edge so the outer band
    // becomes scattered dots that get denser toward the centre. Repeated strokes over
    // the same area accumulate (more dots fill in) until coverage looks solid.
    // Per-stroke seed makes successive clicks generate different droplet patterns.
    int strokeSeed = (int)(cx * 7919 + cy * 6151);
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            float dx = (float)(x - cx), dy = (float)(y - cy);
            float d2 = dx * dx + dy * dy;
            if (d2 > r2) continue;
            float t = 1.f - std::sqrt(d2) / radius; // 0 at edge .. 1 at center
            // Paint probability profile.
            //   - inside coreT >= 1 (solid)        : t > ~0.55
            //   - mid band (rim): probability = t^2 (lots of dots)
            //   - outer rim     : sparse droplets
            float coreP = std::clamp((t - 0.45f) / 0.35f, 0.f, 1.f); // 1 inside ~55% radius
            float rimP  = t * t;                                       // squared falloff
            float prob  = std::max(coreP, rimP * 0.9f);
            // Hash that changes per-pixel AND per-click for fresh droplet patterns.
            float n1 = HashF(x + strokeSeed, y * 31 + strokeSeed * 17);
            // Reject the pixel completely if the random draw beats our probability.
            if (n1 > prob) continue;
            // BINARY paint: full delta whenever we paint, regardless of distance.
            // (Tiny jitter keeps each splat slightly different so the result isn't flat.)
            float n2 = HashF(x * 19 - strokeSeed, y * 11 + strokeSeed * 23);
            float jitter = 0.8f + 0.4f * n2;
            int add = (int)std::round(delta * jitter);
            if (add <= 0) continue;
            uint8_t* pxA = weightPtr(active, x, y);
            if (erase) {
                *pxA = (uint8_t)std::clamp((int)*pxA - add, 0, 255);
            } else {
                // Add to active layer; subtract proportionally from the other 9 layers
                // spread across the 3 splat sub-blocks.
                int oldA = *pxA;
                int newA = std::clamp(oldA + add, 0, 255);
                int gained = newA - oldA;
                *pxA = (uint8_t)newA;
                if (gained > 0) {
                    uint8_t* others[kMaxLayers - 1];
                    int oCount = 0, otherSum = 0;
                    for (int L = 0; L < kMaxLayers; ++L) {
                        if (L == active) continue;
                        uint8_t* p = weightPtr(L, x, y);
                        others[oCount++] = p;
                        otherSum += *p;
                    }
                    if (otherSum > 0) {
                        int taken = 0;
                        for (int k = 0; k < oCount; ++k) {
                            int cur = *others[k];
                            int take = (gained * cur) / otherSum;
                            int newC = std::clamp(cur - take, 0, 255);
                            taken += (cur - newC);
                            *others[k] = (uint8_t)newC;
                        }
                        int leftover = gained - taken;
                        for (int k = 0; k < oCount && leftover > 0; ++k) {
                            int cur = *others[k];
                            int take = std::min(cur, leftover);
                            *others[k] = (uint8_t)(cur - take);
                            leftover -= take;
                        }
                    }
                }
            }
        }
    GrassDirtyAdd(x0, y0, x1 + 1, y1 + 1);
}

// Map editor-side enums to the tool layer's enums (one-way, trivial).
static TG::TerrainToolType ToToolType(BrushKind k)
{
    switch (k) {
    case BrushKind::Raise:       return TG::TerrainToolType::Raise;
    case BrushKind::Lower:       return TG::TerrainToolType::Lower;
    case BrushKind::Smooth:      return TG::TerrainToolType::Smooth;
    case BrushKind::Flatten:     return TG::TerrainToolType::Flatten;
    case BrushKind::Noise:       return TG::TerrainToolType::Noise;
    case BrushKind::Mountain:    return TG::TerrainToolType::Mountain;
    case BrushKind::Plateau:     return TG::TerrainToolType::Plateau;
    case BrushKind::PlateauLift: return TG::TerrainToolType::LiftPlateau;
    case BrushKind::Road:        return TG::TerrainToolType::Road;
    case BrushKind::River:       return TG::TerrainToolType::River;
    case BrushKind::Lake:        return TG::TerrainToolType::Lake;
    case BrushKind::Erode:       return TG::TerrainToolType::Erode;
    case BrushKind::Terrace:     return TG::TerrainToolType::Terrace;
    case BrushKind::Ridge:       return TG::TerrainToolType::Ridge;
    }
    return TG::TerrainToolType::Raise;
}
static TG::TerrainBrushShape ToBrushShape(BrushShape s)
{
    switch (s) {
    case BrushShape::Circle:    return TG::TerrainBrushShape::Circle;
    case BrushShape::Square:    return TG::TerrainBrushShape::Square;
    case BrushShape::Diamond:   return TG::TerrainBrushShape::Diamond;
    case BrushShape::Ellipse:   return TG::TerrainBrushShape::Ellipse;
    case BrushShape::Trapezoid: return TG::TerrainBrushShape::Trapezoid;
    }
    return TG::TerrainBrushShape::Circle;
}

// Build the params common to every dispatch, then let the tool layer decide
// what to do. Stroke continuity (last sample -> current sample) is handed in
// for Road and River so they carve a continuous path instead of disjoint dabs.

// Friendly name for the active-tool label / status messages.
static const char* BrushKindName(BrushKind k)
{
    switch (k) {
    case BrushKind::Raise:       return "Raise";
    case BrushKind::Lower:       return "Lower";
    case BrushKind::Smooth:      return "Smooth";
    case BrushKind::Flatten:     return "Flatten";
    case BrushKind::Noise:       return "Noise";
    case BrushKind::Mountain:    return "Mountain";
    case BrushKind::Plateau:     return "Plateau";
    case BrushKind::PlateauLift: return "Lift Plateau";
    case BrushKind::Road:        return "Road";
    case BrushKind::River:       return "River";
    case BrushKind::Lake:        return "Lake";
    case BrushKind::Erode:       return "Erode";
    case BrushKind::Terrace:     return "Terrace";
    case BrushKind::Ridge:       return "Ridge";
    }
    return "?";
}

// Single source of truth for switching tool: updates state + status + the
// per-tool option row bindings. Called from both keyboard and toolbar paths.
static void SetActiveBrush(BrushKind k, const char* status)
{
    g_Brush = k;
    if (status) SetStatus(status);
    RefreshToolOptionsUI();
}

// Bind 4 reusable Tool Option rows to whichever fields the active tool cares
// about. Hides unused rows so the panel never shows a parameter the current
// tool will silently ignore.
static void RefreshToolOptionsUI()
{
    for (int i = 0; i < 4; ++i) g_OptBindings[i] = { nullptr, nullptr, "%.2f", 0.f, 1.f };
    switch (g_Brush) {
    case BrushKind::Road:
        g_OptBindings[0] = { "Width",     &g_ToolParams.RoadWidth,        "%.2f", 0.10f, 4.0f };
        g_OptBindings[1] = { "EdgeSoft",  &g_ToolParams.RoadEdgeSoftness, "%.2f", 0.0f,  1.0f };
        break;
    case BrushKind::River:
        g_OptBindings[0] = { "Width",     &g_ToolParams.RiverWidth,        "%.2f", 0.10f, 4.0f };
        g_OptBindings[1] = { "Depth",     &g_ToolParams.RiverDepth,        "%.2f", 0.05f, 4.0f };
        g_OptBindings[2] = { "BankSoft",  &g_ToolParams.RiverBankSoftness, "%.2f", 0.0f,  1.0f };
        break;
    case BrushKind::Lake:
        g_OptBindings[0] = { "Radius",    &g_ToolParams.LakeRadius,        "%.2f", 0.10f, 4.0f };
        g_OptBindings[1] = { "Depth",     &g_ToolParams.LakeDepth,         "%.2f", 0.05f, 4.0f };
        g_OptBindings[2] = { "BasinSoft", &g_ToolParams.LakeBasinSoftness, "%.2f", 0.0f,  1.0f };
        break;
    case BrushKind::Mountain:
        g_OptBindings[0] = { "Peak",      &g_ToolParams.MountainPeakStrength, "%.2f", 0.10f, 5.0f };
        g_OptBindings[1] = { "Curve",     &g_ToolParams.MountainFalloffCurve, "%.2f", 0.50f, 4.0f };
        break;
    case BrushKind::Plateau:
    case BrushKind::PlateauLift:
        g_OptBindings[0] = { "EdgeSoft",  &g_ToolParams.PlateauEdgeSoftness, "%.2f", 0.0f, 1.0f };
        break;
    case BrushKind::Noise:
        g_OptBindings[0] = { "Amplitude", &g_ToolParams.NoiseAmplitude, "%.2f", 0.0f, 4.0f };
        g_OptBindings[1] = { "Frequency", &g_ToolParams.NoiseFrequency, "%.3f", 0.005f, 1.0f };
        break;
    case BrushKind::Smooth:
        g_OptBindings[0] = { "Falloff",   &g_ToolParams.Falloff, "%.2f", 0.0f, 1.0f };
        break;
    case BrushKind::Erode:
        g_OptBindings[0] = { "Iterations", nullptr,                  "%.0f", 1.0f, 32.0f }; // int via slider only
        g_OptBindings[1] = { "TalusAngle", &g_ToolParams.TalusAngle, "%.2f", 0.0f, 1.0f };
        g_OptBindings[2] = { "Rate",       &g_ToolParams.ErodeRate,  "%.2f", 0.0f, 1.0f };
        break;
    case BrushKind::Terrace:
        g_OptBindings[0] = { "Step",      &g_ToolParams.TerraceStep,      "%.2f", 0.05f, 16.0f };
        g_OptBindings[1] = { "Sharpness", &g_ToolParams.TerraceSharpness, "%.2f", 0.0f, 1.0f };
        break;
    case BrushKind::Ridge:
        g_OptBindings[0] = { "Height",    &g_ToolParams.RidgeHeight,    "%.2f", 0.10f, 4.0f };
        g_OptBindings[1] = { "Width",     &g_ToolParams.RidgeWidth,     "%.2f", 0.10f, 4.0f };
        g_OptBindings[2] = { "Roughness", &g_ToolParams.RidgeRoughness, "%.2f", 0.0f,  1.0f };
        break;
    default: break;
    }
    for (int i = 0; i < 4; ++i) {
        bool show = (g_OptBindings[i].Label != nullptr);
        if (g_hOptLabel[i]) ShowWindow(g_hOptLabel[i], show ? SW_SHOW : SW_HIDE);
        if (g_hOptEdit[i])  ShowWindow(g_hOptEdit[i],  show ? SW_SHOW : SW_HIDE);
        if (show) {
            SetWindowTextA(g_hOptLabel[i], g_OptBindings[i].Label);
            char b[32];
            if (g_OptBindings[i].Value)
                sprintf_s(b, g_OptBindings[i].Format, *g_OptBindings[i].Value);
            else
                b[0] = '\0';
            SetWindowTextA(g_hOptEdit[i], b);
        }
    }
    if (g_hActiveToolLabel) {
        char st[64]; sprintf_s(st, "Active: %s", BrushKindName(g_Brush));
        SetWindowTextA(g_hActiveToolLabel, st);
    }
}

// Build the full TerrainBrushParams from current editor state. Single source of
// truth so ApplyBrushAt and UpdateBrushRing always agree on what the tool will do.
static TG::TerrainBrushParams BuildBrushParams()
{
    TG::TerrainBrushParams p;
    p.Tool         = ToToolType(g_Brush);
    p.Shape        = ToBrushShape(g_BrushShape);
    p.Radius       = g_BrushSize;
    p.Strength     = g_BrushStrength;
    p.Falloff      = g_ToolParams.Falloff;
    p.TargetHeight = g_BrushTarget;
    p.NoiseAmplitude       = g_ToolParams.NoiseAmplitude;
    p.NoiseFrequency       = g_ToolParams.NoiseFrequency;
    p.MountainPeakStrength = g_ToolParams.MountainPeakStrength;
    p.MountainFalloffCurve = g_ToolParams.MountainFalloffCurve;
    p.PlateauEdgeSoftness  = g_ToolParams.PlateauEdgeSoftness;
    p.RoadWidth            = g_ToolParams.RoadWidth;
    p.RoadEdgeSoftness     = g_ToolParams.RoadEdgeSoftness;
    p.RoadMinHeight        = g_WaterLevel + 0.05f;
    p.RiverWidth           = g_ToolParams.RiverWidth;
    p.RiverDepth           = g_ToolParams.RiverDepth;
    p.RiverBankSoftness    = g_ToolParams.RiverBankSoftness;
    p.LakeRadius           = g_ToolParams.LakeRadius;
    p.LakeDepth            = g_ToolParams.LakeDepth;
    p.LakeBasinSoftness    = g_ToolParams.LakeBasinSoftness;
    p.ErodeIterations      = g_ToolParams.ErodeIterations;
    p.TalusAngle           = g_ToolParams.TalusAngle;
    p.ErodeRate            = g_ToolParams.ErodeRate;
    p.TerraceStep          = g_ToolParams.TerraceStep;
    p.TerraceSharpness     = g_ToolParams.TerraceSharpness;
    p.RidgeHeight          = g_ToolParams.RidgeHeight;
    p.RidgeWidth           = g_ToolParams.RidgeWidth;
    p.RidgeRoughness       = g_ToolParams.RidgeRoughness;
    // Raise/Lower: smooth (no hard-edge) falloff + per-dab local auto-smoothing.
    // These defaults match the brush-tuning spec; the per-stroke smoothing pass
    // in FinishStrokeAutoSmooth() still runs on top to flatten any residual
    // 1-pixel spikes the user manages to stack with very rapid drags.
    p.FalloffType          = TG::TerrainFalloffType::Smoothstep;
    p.AutoSmoothEnabled    = g_AutoSmoothStrokes;
    p.SmoothStrength       = 0.25f;
    p.SmoothIterations     = 2;
    // Raise/Lower stroke amount comes from ApplyBrushAt's stamp spacing
    // (one stamp per ~30% radius) so the per-dab strength must stay modest;
    // otherwise summed overlapping stamps build a steep cliff instead of a
    // gentle plateau. We rescale the user's 0..1 strength slider down by 4x
    // for these two tools only, keeping the slider's "feel" intact while
    // making the stroke look like a smooth meadow / hill instead of stacked
    // domes ("kat kat").
    if (g_Brush == BrushKind::Raise || g_Brush == BrushKind::Lower) {
        p.Strength = g_BrushStrength * 0.25f;
    }
    return p;
}

static void ApplyBrushAt(float fx, float fy)
{
    if (!g_Gen.HasMap()) return;
    int cx = (int)std::round(fx), cy = (int)std::round(fy);

    const bool isStrokeTool =
        (g_Brush == BrushKind::River) || (g_Brush == BrushKind::Road) ||
        (g_Brush == BrushKind::Ridge);

    // Raise/Lower (and the other "stampable" sculpt tools) need uniform
    // spacing along the cursor path. Without it, every WM_MOUSEMOVE frame
    // commits a full-strength dab on top of the previous one, the smoothstep
    // domes pile up at slightly offset centres and the user sees concentric
    // "kat kat" / ring artefacts (Raise looks layered, not like a smooth
    // hill). We solve this Photoshop-style: the brush emits one stamp every
    // 'spacing' samples along the stroke, no matter how fast or slow the
    // cursor moves. Smooth, Flatten and the procedural tools are NOT spaced
    // because their math is idempotent or naturally area-based.
    const bool isStampSculpt =
        (g_Brush == BrushKind::Raise) ||
        (g_Brush == BrushKind::Lower);

    // Track stroke footprint for the auto-smooth pass on mouse-up. Skip the
    // tools that are themselves smoothing operations (Smooth/Flatten) since
    // re-smoothing them would just kill resolution.
    const bool trackForSmooth =
        (g_Brush != BrushKind::Smooth) &&
        (g_Brush != BrushKind::Flatten);
    if (trackForSmooth) {
        StrokeBoundsAdd(cx, cy, std::max(1, g_BrushSize));
        g_StrokeTouchedHeight = true;
    }

    // Drag throttle: skip mouse-move applies that fall closer than ~25% of the
    // brush radius to the previous sample. Keeps stroke spacing predictable
    // and avoids over-carving when the user moves the cursor slowly.
    if (isStrokeTool && g_LastApplyValid) {
        const float ddx = fx - g_LastApplyX;
        const float ddy = fy - g_LastApplyY;
        const float minStep = std::max(0.5f, g_BrushSize * 0.25f);
        if (ddx * ddx + ddy * ddy < minStep * minStep) return;
    }

    TG::TerrainBrushParams p = BuildBrushParams();

    if (isStrokeTool) {
        if (g_LastApplyValid) {
            p.StrokePoints.push_back({ g_LastApplyX, g_LastApplyY });
            p.StrokePoints.push_back({ fx, fy });
        }
        // else: empty stroke -> tool layer falls back to a single dab.
        TG::BrushTools::Apply(g_Gen, cx, cy, p);
        g_LastApplyX = fx; g_LastApplyY = fy; g_LastApplyValid = true;
        // Mirror the committed sample into the on-screen stroke preview.
        g_StrokePreview.push_back({ fx, fy });
        return;
    }

    if (isStampSculpt)
    {
        // Spacing in *samples*. ~30% of brush radius gives a smooth dome
        // when summed with the smoothstep falloff: each stamp's centre sits
        // well inside the previous stamp's plateau, so overlaps add up to a
        // continuous slope instead of stacking discrete bumps.
        const float spacing = std::max(0.5f, g_BrushSize * 0.30f);

        if (!g_LastApplyValid) {
            // First dab of the stroke - commit a single stamp.
            TG::BrushTools::Apply(g_Gen, cx, cy, p);
            g_LastApplyX = fx; g_LastApplyY = fy; g_LastApplyValid = true;
            return;
        }

        float ddx = fx - g_LastApplyX;
        float ddy = fy - g_LastApplyY;
        float dist = std::sqrt(ddx * ddx + ddy * ddy);
        if (dist < spacing) return; // not far enough yet

        // Walk the segment in 'spacing'-sized steps and stamp at every step.
        // Cap step count so a sudden huge jump (e.g. user warps the cursor
        // across the map) doesn't turn into hundreds of dabs in one frame.
        int steps = (int)std::floor(dist / spacing);
        if (steps > 64) steps = 64;
        float invD = 1.f / std::max(1e-4f, dist);
        float ux = ddx * invD, uy = ddy * invD;
        float lastX = g_LastApplyX, lastY = g_LastApplyY;
        for (int i = 1; i <= steps; ++i) {
            float sx = g_LastApplyX + ux * spacing * i;
            float sy = g_LastApplyY + uy * spacing * i;
            int   ix = (int)std::round(sx);
            int   iy = (int)std::round(sy);
            TG::BrushTools::Apply(g_Gen, ix, iy, p);
            StrokeBoundsAdd(ix, iy, std::max(1, g_BrushSize));
            lastX = sx; lastY = sy;
        }
        g_LastApplyX = lastX; g_LastApplyY = lastY;
        return;
    }

    TG::BrushTools::Apply(g_Gen, cx, cy, p);
    g_LastApplyValid = false;
}

// Run several global smoothing passes over the entire heightmap, then push the
// result to the GPU in one shot. Useful for de-noising procedural starts.
static void DoSmoothAll()
{
    if (!g_Gen.HasMap()) return;
    PushUndo();
    auto& m = g_Gen.GetCurrentMapMutable();
    int cx = m.Width / 2, cy = m.Height / 2;
    int r  = std::max(m.Width, m.Height); // full map coverage
    int iters = std::max(1, g_SmoothAllIters);
    for (int i = 0; i < iters; ++i)
        g_Gen.SmoothArea(cx, cy, r, 0.5f);
    g_GR.UploadFullHeightmap(m);
    g_Gen.ClearDirtyChunks();
    InvalidateRect(g_hCanvas, nullptr, FALSE);
    char st[64]; sprintf_s(st, "Smoothed entire map (%d passes)", iters);
    SetStatus(st);
}

// CPU ray-pick over heightmap
static bool RayPickTerrain(int mx, int my, float& outX, float& outY)
{
    if (!g_Gen.HasMap() || g_CanvasW <= 0 || g_CanvasH <= 0) return false;
    auto& m = g_Gen.GetCurrentMap();

    XMVECTOR up = XMVectorSet(0, 1, 0, 0);
    float cy = std::cos(g_Cam.SPitch), sy = std::sin(g_Cam.SPitch);
    XMVECTOR off = XMVectorSet(g_Cam.SDistance * cy * std::cos(g_Cam.SYaw),
                               g_Cam.SDistance * sy,
                               g_Cam.SDistance * cy * std::sin(g_Cam.SYaw), 0);
    XMVECTOR tgt = XMLoadFloat3(&g_Cam.STarget);
    XMVECTOR eye = XMVectorAdd(tgt, off);
    XMMATRIX V = XMMatrixLookAtLH(eye, tgt, up);
    XMMATRIX P = XMMatrixPerspectiveFovLH(XMConvertToRadians(60.f),
                  (float)g_CanvasW / std::max(1, g_CanvasH), 0.5f, 8000.f);

    float ndcX = (2.f * mx / g_CanvasW) - 1.f;
    float ndcY = 1.f - (2.f * my / g_CanvasH);
    XMVECTOR pNear = XMVectorSet(ndcX, ndcY, 0.f, 1.f);
    XMVECTOR pFar  = XMVectorSet(ndcX, ndcY, 1.f, 1.f);
    XMMATRIX inv = XMMatrixInverse(nullptr, V * P);
    XMVECTOR wNear = XMVector4Transform(pNear, inv); wNear /= XMVectorGetW(wNear);
    XMVECTOR wFar  = XMVector4Transform(pFar,  inv); wFar  /= XMVectorGetW(wFar);
    XMVECTOR dir = XMVector3Normalize(wFar - wNear);

    XMFLOAT3 o, d;
    XMStoreFloat3(&o, wNear);
    XMStoreFloat3(&d, dir);

    // March
    float t = 0.f, tMax = 4000.f, step = std::max(0.5f, m.CellSize * 0.5f);
    float prevDiff = (o.y) - m.Sample(0, 0);
    for (float tt = 0.f; tt < tMax; tt += step) {
        XMFLOAT3 p{ o.x + d.x * tt, o.y + d.y * tt, o.z + d.z * tt };
        float sx = p.x / m.CellSize;
        float sz = p.z / m.CellSize;
        if (sx < 0 || sz < 0 || sx >= m.Width || sz >= m.Height) { prevDiff = 1.f; continue; }
        float h = m.Sample((int)sx, (int)sz);
        float diff = p.y - h;
        if (diff <= 0.f && prevDiff > 0.f) {
            outX = sx; outY = sz; return true;
        }
        prevDiff = diff;
    }
    return false;
}

// =====================================================================================
//  IO helpers
// =====================================================================================
static std::string DefaultMapsDir()
{
    char exe[MAX_PATH]; GetModuleFileNameA(nullptr, exe, MAX_PATH);
    std::string p = exe;
    auto pos = p.find_last_of("\\/");
    if (pos != std::string::npos) p.resize(pos);
    p += "\\Maps";
    CreateDirectoryA(p.c_str(), nullptr);
    return p;
}

static void RefreshMapListUI()
{
    SendMessageA(g_hMapList, CB_RESETCONTENT, 0, 0);
    g_Gen.RefreshMapList();
    for (auto& n : g_Gen.GetAvailableMaps())
        SendMessageA(g_hMapList, CB_ADDSTRING, 0, (LPARAM)n.c_str());
}

static void SetStatus(const char* s)
{
    if (g_hStatus) SendMessageA(g_hStatus, SB_SETTEXTA, 0, (LPARAM)s);
}

static void ExportR16()
{
    if (!g_Gen.HasMap()) return;
    auto& m = g_Gen.GetCurrentMap();
    char file[MAX_PATH] = "heightmap.r16";
    OPENFILENAMEA ofn{ sizeof(ofn) };
    ofn.hwndOwner = g_hMain;
    ofn.lpstrFilter = "Raw R16\0*.r16\0All\0*.*\0";
    ofn.lpstrFile = file; ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_OVERWRITEPROMPT;
    ofn.lpstrDefExt = "r16";
    if (!GetSaveFileNameA(&ofn)) return;

    std::ofstream os(file, std::ios::binary);
    if (!os) { SetStatus("Export failed"); return; }
    float minH = m.Heightmap[0], maxH = m.Heightmap[0];
    for (float h : m.Heightmap) { minH = std::min(minH, h); maxH = std::max(maxH, h); }
    float range = std::max(1e-6f, maxH - minH);
    std::vector<uint16_t> out(m.Heightmap.size());
    for (size_t i = 0; i < m.Heightmap.size(); ++i) {
        float n = (m.Heightmap[i] - minH) / range;
        out[i] = (uint16_t)std::clamp(n * 65535.f, 0.f, 65535.f);
    }
    os.write((const char*)out.data(), out.size() * sizeof(uint16_t));
    SetStatus("Exported R16 heightmap");
}

// ---------------------------------------------------------------------------
//  Sidecar exports for external paint / splat tools
// ---------------------------------------------------------------------------
//
//  .nrm  (normal map sidecar, RGB8)
//  ----------------------------------
//  Layout:
//    char[4]  magic = "NRM1"
//    uint32   width
//    uint32   height
//    uint8[3] rgb per pixel, row-major (y-major), W*H*3 bytes
//  Encoding: n = normalize(N); rgb = (n * 0.5 + 0.5) * 255
//  Normals are derived from heightmap central differences and normalized.
//
//  .r8   (slope sidecar, R8)
//  ----------------------------------
//  Layout:
//    char[4]  magic = "SLP1"
//    uint32   width
//    uint32   height
//    uint8    slope per pixel, row-major, W*H bytes
//  Encoding: slope = saturate(1 - normal.y) * 255  (0 = flat, 255 = vertical cliff)
//
static void ComputeNormalsRGB8(const TG::TerrainMap& m, std::vector<uint8_t>& out)
{
    out.assign((size_t)m.Width * m.Height * 3, 0);
    const float cs = std::max(1e-4f, m.CellSize);
    for (int y = 0; y < m.Height; ++y) {
        for (int x = 0; x < m.Width; ++x) {
            int xm = std::max(0, x - 1), xp = std::min(m.Width  - 1, x + 1);
            int ym = std::max(0, y - 1), yp = std::min(m.Height - 1, y + 1);
            float hL = m.Heightmap[(size_t)y  * m.Width + xm];
            float hR = m.Heightmap[(size_t)y  * m.Width + xp];
            float hD = m.Heightmap[(size_t)ym * m.Width + x ];
            float hU = m.Heightmap[(size_t)yp * m.Width + x ];
            float dhdx = (hR - hL) / ((xp - xm) * cs);
            float dhdy = (hU - hD) / ((yp - ym) * cs);
            float nx = -dhdx, ny = 1.f, nz = -dhdy;
            float il = 1.f / std::sqrt(nx * nx + ny * ny + nz * nz);
            nx *= il; ny *= il; nz *= il;
            size_t o = ((size_t)y * m.Width + x) * 3;
            out[o + 0] = (uint8_t)std::clamp((nx * 0.5f + 0.5f) * 255.f, 0.f, 255.f);
            out[o + 1] = (uint8_t)std::clamp((ny * 0.5f + 0.5f) * 255.f, 0.f, 255.f);
            out[o + 2] = (uint8_t)std::clamp((nz * 0.5f + 0.5f) * 255.f, 0.f, 255.f);
        }
    }
}

static void ComputeSlopeR8(const TG::TerrainMap& m, std::vector<uint8_t>& out)
{
    out.assign((size_t)m.Width * m.Height, 0);
    const float cs = std::max(1e-4f, m.CellSize);
    for (int y = 0; y < m.Height; ++y) {
        for (int x = 0; x < m.Width; ++x) {
            int xm = std::max(0, x - 1), xp = std::min(m.Width  - 1, x + 1);
            int ym = std::max(0, y - 1), yp = std::min(m.Height - 1, y + 1);
            float hL = m.Heightmap[(size_t)y  * m.Width + xm];
            float hR = m.Heightmap[(size_t)y  * m.Width + xp];
            float hD = m.Heightmap[(size_t)ym * m.Width + x ];
            float hU = m.Heightmap[(size_t)yp * m.Width + x ];
            float dhdx = (hR - hL) / ((xp - xm) * cs);
            float dhdy = (hU - hD) / ((yp - ym) * cs);
            float ny = 1.f / std::sqrt(1.f + dhdx * dhdx + dhdy * dhdy);
            float slope = std::clamp(1.f - ny, 0.f, 1.f);
            out[(size_t)y * m.Width + x] = (uint8_t)(slope * 255.f);
        }
    }
}

static void ExportNormalsNRM()
{
    if (!g_Gen.HasMap()) { SetStatus("No map"); return; }
    auto& m = g_Gen.GetCurrentMap();
    char file[MAX_PATH] = "normals.nrm";
    OPENFILENAMEA ofn{ sizeof(ofn) };
    ofn.hwndOwner = g_hMain;
    ofn.lpstrFilter = "Normal sidecar (RGB8)\0*.nrm\0All\0*.*\0";
    ofn.lpstrFile = file; ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_OVERWRITEPROMPT;
    ofn.lpstrDefExt = "nrm";
    if (!GetSaveFileNameA(&ofn)) return;

    std::vector<uint8_t> rgb;
    ComputeNormalsRGB8(m, rgb);
    std::ofstream os(file, std::ios::binary);
    if (!os) { SetStatus("Normal export failed"); return; }
    uint32_t w = (uint32_t)m.Width, h = (uint32_t)m.Height;
    os.write("NRM1", 4);
    os.write((const char*)&w, sizeof(w));
    os.write((const char*)&h, sizeof(h));
    os.write((const char*)rgb.data(), rgb.size());
    SetStatus("Exported normals (.nrm RGB8)");
}

static void ExportSlopeR8File()
{
    if (!g_Gen.HasMap()) { SetStatus("No map"); return; }
    auto& m = g_Gen.GetCurrentMap();
    char file[MAX_PATH] = "slope.r8";
    OPENFILENAMEA ofn{ sizeof(ofn) };
    ofn.hwndOwner = g_hMain;
    ofn.lpstrFilter = "Slope sidecar (R8)\0*.r8\0All\0*.*\0";
    ofn.lpstrFile = file; ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_OVERWRITEPROMPT;
    ofn.lpstrDefExt = "r8";
    if (!GetSaveFileNameA(&ofn)) return;

    std::vector<uint8_t> r8;
    ComputeSlopeR8(m, r8);
    std::ofstream os(file, std::ios::binary);
    if (!os) { SetStatus("Slope export failed"); return; }
    uint32_t w = (uint32_t)m.Width, h = (uint32_t)m.Height;
    os.write("SLP1", 4);
    os.write((const char*)&w, sizeof(w));
    os.write((const char*)&h, sizeof(h));
    os.write((const char*)r8.data(), r8.size());
    SetStatus("Exported slope (.r8)");
}

// Load an external RGBA splatmap from disk (any common image format) and
// display it. Channels R,G,B,A are mapped to the editor's first splat block
// (layers 0..3). Splat blocks 1..2 (layers 4..9) are zeroed. While loaded,
// in-editor splat editing is locked â€” terrain geometry brushes still work.
static bool LoadSplatFromFile(const std::string& path)
{
    if (!g_Gen.HasMap()) { SetStatus("Create/load a map first."); return false; }
    auto& m = g_Gen.GetCurrentMap();

    ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&wic)))) {
        SetStatus("Splat load failed (WIC)"); return false;
    }
    int n = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    std::wstring wp(n > 0 ? n - 1 : 0, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, wp.data(), n);

    ComPtr<IWICBitmapDecoder> dec;
    if (FAILED(wic->CreateDecoderFromFilename(wp.c_str(), nullptr, GENERIC_READ,
                                              WICDecodeMetadataCacheOnLoad, &dec))) {
        SetStatus("Splat load failed (open)"); return false;
    }
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(dec->GetFrame(0, &frame))) { SetStatus("Splat load failed (frame)"); return false; }
    UINT iw = 0, ih = 0; frame->GetSize(&iw, &ih);
    if ((int)iw != m.Width || (int)ih != m.Height) {
        char st[200];
        sprintf_s(st, "Splat size mismatch: image %ux%u, map %dx%d", iw, ih, m.Width, m.Height);
        SetStatus(st);
        return false;
    }
    ComPtr<IWICFormatConverter> conv;
    if (FAILED(wic->CreateFormatConverter(&conv))) { SetStatus("Splat load failed (conv)"); return false; }
    if (FAILED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA,
                                WICBitmapDitherTypeNone, nullptr, 0,
                                WICBitmapPaletteTypeCustom))) {
        SetStatus("Splat load failed (fmt)"); return false;
    }
    std::vector<uint8_t> rgba((size_t)iw * ih * 4);
    if (FAILED(conv->CopyPixels(nullptr, iw * 4, (UINT)rgba.size(), rgba.data()))) {
        SetStatus("Splat load failed (pixels)"); return false;
    }

    // Make sure the editor splat mirror is sized to the map.
    if (g_GrassW != m.Width || g_GrassH != m.Height ||
        (int)g_GrassMask.size() != m.Width * m.Height * kSplatCount * 4) {
        g_GrassMask.assign((size_t)m.Width * m.Height * kSplatCount * 4, 0);
        g_GrassW = m.Width; g_GrassH = m.Height;
    } else {
        std::fill(g_GrassMask.begin(), g_GrassMask.end(), (uint8_t)0);
    }

    // Block 0 holds layers 0..3, channel-aligned with R,G,B,A from the input.
    const size_t pixels = (size_t)m.Width * m.Height;
    uint8_t* dst = g_GrassMask.data(); // block 0, layers 0..3
    for (size_t i = 0; i < pixels; ++i) {
        dst[i * 4 + 0] = rgba[i * 4 + 0]; // layer 0 <- R
        dst[i * 4 + 1] = rgba[i * 4 + 1]; // layer 1 <- G
        dst[i * 4 + 2] = rgba[i * 4 + 2]; // layer 2 <- B
        dst[i * 4 + 3] = rgba[i * 4 + 3]; // layer 3 <- A
    }
    GrassDirtyAdd(0, 0, m.Width, m.Height);
    g_GR.EnsureSplat(m.Width, m.Height);
    g_GR.UploadFullSplat();
    InvalidateRect(g_hCanvas, nullptr, FALSE);

    g_SplatLocked = true;
    g_ExternalSplatPath = path;
    SetStatus(("Loaded external splatmap (read-only): " + path).c_str());
    return true;
}

static void DoLoadSplatDialog()
{
    char file[MAX_PATH] = "";
    OPENFILENAMEA ofn{ sizeof(ofn) };
    ofn.hwndOwner = g_hMain;
    ofn.lpstrFilter = "Image\0*.png;*.tga;*.bmp;*.jpg;*.jpeg;*.tif;*.tiff\0All\0*.*\0";
    ofn.lpstrFile = file; ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (!GetOpenFileNameA(&ofn)) return;
    LoadSplatFromFile(file);
}

static bool WritePngGray(const wchar_t* path, int w, int h,
                         const void* pixels, UINT stride, REFWICPixelFormatGUID fmt)
{
    ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&wic)))) return false;
    ComPtr<IWICStream> stream;
    if (FAILED(wic->CreateStream(&stream))) return false;
    if (FAILED(stream->InitializeFromFilename(path, GENERIC_WRITE))) return false;
    ComPtr<IWICBitmapEncoder> enc;
    if (FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc))) return false;
    if (FAILED(enc->Initialize(stream.Get(), WICBitmapEncoderNoCache))) return false;
    ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(enc->CreateNewFrame(&frame, nullptr))) return false;
    frame->Initialize(nullptr);
    frame->SetSize((UINT)w, (UINT)h);
    WICPixelFormatGUID pf = fmt;
    frame->SetPixelFormat(&pf);
    if (memcmp(&pf, &fmt, sizeof(GUID)) != 0) return false;
    if (FAILED(frame->WritePixels((UINT)h, stride, stride * h, (BYTE*)pixels))) return false;
    return SUCCEEDED(frame->Commit()) && SUCCEEDED(enc->Commit());
}

// Load any common image format -> BGRA8 GPU texture + keep a CPU copy for export bake.
static bool LoadLayerTextureBGRA8(const std::string& path, int slot)
{
    if (slot < 0 || slot >= kMaxLayers) return false;
    ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&wic)))) return false;
    int n = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    std::wstring wp(n > 0 ? n - 1 : 0, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, wp.data(), n);

    ComPtr<IWICBitmapDecoder> dec;
    if (FAILED(wic->CreateDecoderFromFilename(wp.c_str(), nullptr, GENERIC_READ,
                                              WICDecodeMetadataCacheOnLoad, &dec))) return false;
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(dec->GetFrame(0, &frame))) return false;
    UINT w = 0, h = 0; frame->GetSize(&w, &h);
    if (w == 0 || h == 0) return false;

    ComPtr<IWICFormatConverter> conv;
    if (FAILED(wic->CreateFormatConverter(&conv))) return false;
    if (FAILED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA,
                                WICBitmapDitherTypeNone, nullptr, 0,
                                WICBitmapPaletteTypeCustom))) return false;

    std::vector<uint8_t> px((size_t)w * h * 4);
    if (FAILED(conv->CopyPixels(nullptr, w * 4, (UINT)px.size(), px.data()))) return false;

    D3D11_TEXTURE2D_DESC td{};
    td.Width = w; td.Height = h; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA sub{ px.data(), w * 4, 0 };

    ComPtr<ID3D11Texture2D>          newTex;
    ComPtr<ID3D11ShaderResourceView> newSrv;
    if (FAILED(g_GR.Dev->CreateTexture2D(&td, &sub, &newTex))) return false;
    if (FAILED(g_GR.Dev->CreateShaderResourceView(newTex.Get(), nullptr, &newSrv))) return false;

    g_GR.LayerTex[slot]  = newTex;
    g_GR.LayerSRV[slot]  = newSrv;
    g_LayerCpu[slot]     = std::move(px);
    g_LayerCpuW[slot]    = (int)w;
    g_LayerCpuH[slot]    = (int)h;
    g_LayerHasTex[slot]  = true;
    return true;
}

static const char* SurvivalVegetationTypeFromModel(const std::string& model);
static float IslandSmoothstep(float a, float b, float x);
static float IslandFbm(float x, float y, uint32_t seed);

static void ExportMapPack()
{
    if (!g_Gen.HasMap()) { SetStatus("No map"); return; }
    auto& m = g_Gen.GetCurrentMap();

    char base[MAX_PATH] = "";
    if (!g_ExportDir.empty()) {
        strncpy_s(base, g_ExportDir.c_str(), _TRUNCATE);
    } else {
        BROWSEINFOA bi{}; bi.hwndOwner = g_hMain;
        bi.lpszTitle = "Choose Maps directory (e.g. Homec.Renderer\\assets\\Maps)";
        bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
        LPITEMIDLIST pidl = SHBrowseForFolderA(&bi);
        if (!pidl) return;
        SHGetPathFromIDListA(pidl, base);
        CoTaskMemFree(pidl);
        if (!base[0]) { SetStatus("No folder chosen"); return; }
        g_ExportDir = base;
        if (g_hExportDirEdit) SetWindowTextA(g_hExportDirEdit, base);
        SaveSettings();
    }

    std::string folder = std::string(base) + "\\" + m.Name;
    CreateDirectoryA(folder.c_str(), nullptr);

    float minH = m.Heightmap[0], maxH = m.Heightmap[0];
    for (float h : m.Heightmap) { minH = std::min(minH, h); maxH = std::max(maxH, h); }
    float range = std::max(1e-6f, maxH - minH);
    std::vector<uint16_t> h16(m.Heightmap.size());
    for (size_t i = 0; i < m.Heightmap.size(); ++i)
        h16[i] = (uint16_t)std::clamp((m.Heightmap[i] - minH) / range * 65535.f, 0.f, 65535.f);

    auto toW = [](const std::string& s) {
        int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
        std::wstring w(n > 0 ? n - 1 : 0, L'\0');
        if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
        return w;
    };
    std::wstring hPath = toW(folder + "\\heightmap.png");
    std::wstring sPath = toW(folder + "\\splatmap.png");

    bool okH = WritePngGray(hPath.c_str(), m.Width, m.Height, h16.data(),
                            (UINT)(m.Width * sizeof(uint16_t)), GUID_WICPixelFormat16bppGray);
    bool okS = true;
    if (!g_GrassMask.empty() && g_GrassW == m.Width && g_GrassH == m.Height) {
        // Renderer's splatmap is single-channel grayscale; export the union of non-base layers (1..9).
        std::vector<uint8_t> gray((size_t)m.Width * m.Height);
        const size_t sliceBytes = (size_t)m.Width * m.Height * 4;
        for (size_t i = 0; i < gray.size(); ++i) {
            uint8_t g = 0;
            for (int L = 1; L < kMaxLayers; ++L) {
                uint8_t v = g_GrassMask[(L / 4) * sliceBytes + i * 4 + (L % 4)];
                if (v > g) g = v;
            }
            gray[i] = g;
        }
        okS = WritePngGray(sPath.c_str(), m.Width, m.Height, gray.data(),
                           (UINT)m.Width, GUID_WICPixelFormat8bppGray);
    } else {
        std::vector<uint8_t> zero((size_t)m.Width * m.Height, 0);
        okS = WritePngGray(sPath.c_str(), m.Width, m.Height, zero.data(),
                           (UINT)m.Width, GUID_WICPixelFormat8bppGray);
    }

    // Build colormap.png (BGR24) using the same height-band palette as the editor preview.
    // Without this the renderer's t0 (diffuse) slot is left with stale data and the
    // terrain ends up showing whatever texture was last bound (e.g. character face).
    auto smoothstep = [](float a, float b, float x) {
        float t = std::clamp((x - a) / (b - a), 0.f, 1.f);
        return t * t * (3.f - 2.f * t);
    };
    auto lerp3 = [](const float a[3], const float b[3], float t, float out[3]) {
        out[0] = a[0] + (b[0] - a[0]) * t;
        out[1] = a[1] + (b[1] - a[1]) * t;
        out[2] = a[2] + (b[2] - a[2]) * t;
    };
    const float cWater[3] = { 0.10f, 0.30f, 0.55f };
    const float cSand[3]  = { 0.78f, 0.70f, 0.45f };
    const float cGrass[3] = { 0.25f, 0.55f, 0.20f };
    const float cRock[3]  = { 0.45f, 0.40f, 0.36f };
    const float cSnow[3]  = { 0.95f, 0.95f, 0.98f };

    std::vector<uint8_t> bgr((size_t)m.Width * m.Height * 3);
    for (int y = 0; y < m.Height; ++y) {
        for (int x = 0; x < m.Width; ++x) {
            float h = m.Heightmap[(size_t)y * m.Width + x];

            // Procedural fallback color (used wherever a layer has no texture).
            float c[3];
            lerp3(cWater, cSand,  smoothstep(-2.0f, 0.5f, h), c);
            float t1[3]; lerp3(c, cGrass, smoothstep(0.5f, 4.0f, h), t1);
            float t2[3]; lerp3(t1, cRock, smoothstep(8.0f, 18.0f, h), t2);
            float band[3]; lerp3(t2, cSnow, smoothstep(22.0f, 32.0f, h), band);

            float weights[kMaxLayers] = {};
            float wsum = 0.f;
            if (!g_GrassMask.empty()) {
                const size_t sliceBytes = (size_t)m.Width * m.Height * 4;
                const size_t pixOff = ((size_t)y * m.Width + x) * 4;
                for (int L = 0; L < kMaxLayers; ++L) {
                    weights[L] = g_GrassMask[(L / 4) * sliceBytes + pixOff + (L % 4)] / 255.f;
                    wsum += weights[L];
                }
            }

            float colR, colG, colB;
            if (wsum < 0.001f) {
                // Nothing painted -> procedural height-band (matches editor preview).
                colR = band[0]; colG = band[1]; colB = band[2];
            } else {
                float invSum = 1.f / wsum;
                colR = colG = colB = 0.f;
                float uvx = (m.Width  > 1) ? (float)x / (m.Width  - 1) : 0.f;
                float uvy = (m.Height > 1) ? (float)y / (m.Height - 1) : 0.f;
                for (int li = 0; li < kMaxLayers; ++li) {
                    if (weights[li] < 0.001f) continue;
                    float wn = weights[li] * invSum;
                    float lr, lg, lb;
                    if (g_LayerHasTex[li] && !g_LayerCpu[li].empty()) {
                        int tw = g_LayerCpuW[li], th = g_LayerCpuH[li];
                        float tile = std::max(0.5f, g_LayerTile[li]);
                        // World-space tiling to match PSTerrain shader: uv = wpos.xz / tile.
                        // tile = world units per single texture repeat.
                        float wx = (float)x * m.CellSize;
                        float wy = (float)y * m.CellSize;
                        float fx = (wx / tile) * tw;
                        float fy = (wy / tile) * th;
                        int tx = (int)std::floor(fx); tx %= tw; if (tx < 0) tx += tw;
                        int ty = (int)std::floor(fy); ty %= th; if (ty < 0) ty += th;
                        const uint8_t* p = &g_LayerCpu[li][((size_t)ty * tw + tx) * 4];
                        lb = p[0] / 255.f; lg = p[1] / 255.f; lr = p[2] / 255.f; // BGRA
                    } else {
                        lr = band[0]; lg = band[1]; lb = band[2];
                    }
                    colR += lr * wn; colG += lg * wn; colB += lb * wn;
                }
            }

            size_t i = ((size_t)y * m.Width + x) * 3;
            bgr[i + 0] = (uint8_t)std::clamp(colB * 255.f, 0.f, 255.f); // B
            bgr[i + 1] = (uint8_t)std::clamp(colG * 255.f, 0.f, 255.f); // G
            bgr[i + 2] = (uint8_t)std::clamp(colR * 255.f, 0.f, 255.f); // R
        }
    }
    std::wstring cPath = toW(folder + "\\colormap.png");
    bool okC = WritePngGray(cPath.c_str(), m.Width, m.Height, bgr.data(),
                            (UINT)(m.Width * 3), GUID_WICPixelFormat24bppBGR);

    // ---- Gameplay masks (water, walkability, diggable soil/resources) ----
    // watermask   : 255 where terrain Y < waterLevel, else 0.
    // walkmask    : 255 if NOT water AND slope <= maxSlopeDeg; else 0.
    // slopemap    : 255 = vertical cliff, 0 = perfectly flat.
    // digmask     : soft terrain budget for future digging/deformation.
    // resource_map: B=clay/sand, G=soil/roots, R=stone/ore.
    const float maxSlopeDeg = 45.f;
    const float maxSlopeCos = std::cos(maxSlopeDeg * 3.14159265f / 180.f);
    std::vector<uint8_t> watermask((size_t)m.Width * m.Height, 0);
    std::vector<uint8_t> walkmask ((size_t)m.Width * m.Height, 0);
    std::vector<uint8_t> slopemap ((size_t)m.Width * m.Height, 0);
    std::vector<uint8_t> digmask  ((size_t)m.Width * m.Height, 0);
    std::vector<uint8_t> resourceBgr((size_t)m.Width * m.Height * 3, 0);
    const float cs = std::max(1e-4f, m.CellSize);
    for (int y = 0; y < m.Height; ++y) {
        for (int x = 0; x < m.Width; ++x) {
            size_t idx = (size_t)y * m.Width + x;
            float h = m.Heightmap[idx];
            bool water = (h < g_WaterLevel);
            watermask[idx] = water ? 255 : 0;

            int xm = std::max(0, x - 1), xp = std::min(m.Width  - 1, x + 1);
            int ym = std::max(0, y - 1), yp = std::min(m.Height - 1, y + 1);
            float hL = m.Heightmap[(size_t)y  * m.Width + xm];
            float hR = m.Heightmap[(size_t)y  * m.Width + xp];
            float hD = m.Heightmap[(size_t)ym * m.Width + x ];
            float hU = m.Heightmap[(size_t)yp * m.Width + x ];
            float dhdx = (hR - hL) / ((xp - xm) * cs);
            float dhdy = (hU - hD) / ((yp - ym) * cs);
            float ny   = 1.f / std::sqrt(1.f + dhdx * dhdx + dhdy * dhdy); // normal.y
            bool steep = (ny < maxSlopeCos);
            walkmask[idx] = (water || steep) ? 0 : 255;
            float steepness = std::clamp(1.f - ny, 0.f, 1.f);
            slopemap[idx]   = (uint8_t)(steepness * 255.f);

            const float aboveWater = h - g_WaterLevel;
            const float sx = (m.Width  > 1) ? (float)x / (m.Width  - 1) : 0.5f;
            const float sy = (m.Height > 1) ? (float)y / (m.Height - 1) : 0.5f;
            const float deposit = IslandFbm(sx * 14.0f + 2.1f, sy * 14.0f - 5.7f, 0xD16A7B51u);
            const float organic = IslandFbm(sx * 8.0f - 11.0f, sy * 8.0f + 17.0f, 0x50F17A1Du);
            const bool diggable = !water && aboveWater > 0.35f && aboveWater < 18.5f &&
                                  steepness < 0.48f;
            if (diggable) {
                const float beach = 1.f - IslandSmoothstep(1.15f, 4.65f, aboveWater);
                const float uplandStone = IslandSmoothstep(8.0f, 18.0f, aboveWater);
                const float slopeStone = IslandSmoothstep(0.20f, 0.55f, steepness);
                const float clay = std::clamp(beach * (0.42f + deposit * 0.58f), 0.f, 1.f);
                const float stone = std::clamp(std::max(uplandStone, slopeStone) *
                                               (0.48f + deposit * 0.52f), 0.f, 1.f);
                const float soil = std::clamp((1.f - beach) * (1.f - stone * 0.70f) *
                                              (0.52f + organic * 0.48f), 0.f, 1.f);
                const float digBudget = std::clamp(0.28f + clay * 0.38f + soil * 0.46f +
                                                   (1.f - steepness) * 0.18f - stone * 0.16f,
                                                   0.f, 1.f);
                digmask[idx] = (uint8_t)std::clamp(digBudget * 255.f, 0.f, 255.f);

                size_t off = idx * 3;
                resourceBgr[off + 0] = (uint8_t)std::clamp(clay  * 255.f, 0.f, 255.f);
                resourceBgr[off + 1] = (uint8_t)std::clamp(soil  * 255.f, 0.f, 255.f);
                resourceBgr[off + 2] = (uint8_t)std::clamp(stone * 255.f, 0.f, 255.f);
            }
        }
    }
    std::wstring wmPath = toW(folder + "\\watermask.png");
    std::wstring kmPath = toW(folder + "\\walkmask.png");
    std::wstring smPath = toW(folder + "\\slopemap.png");
    std::wstring dmPath = toW(folder + "\\digmask.png");
    std::wstring rmPath = toW(folder + "\\resource_map.png");
    bool okWM = WritePngGray(wmPath.c_str(), m.Width, m.Height, watermask.data(),
                             (UINT)m.Width, GUID_WICPixelFormat8bppGray);
    bool okKM = WritePngGray(kmPath.c_str(), m.Width, m.Height, walkmask.data(),
                             (UINT)m.Width, GUID_WICPixelFormat8bppGray);
    bool okSM = WritePngGray(smPath.c_str(), m.Width, m.Height, slopemap.data(),
                             (UINT)m.Width, GUID_WICPixelFormat8bppGray);
    bool okDM = WritePngGray(dmPath.c_str(), m.Width, m.Height, digmask.data(),
                             (UINT)m.Width, GUID_WICPixelFormat8bppGray);
    bool okRM = WritePngGray(rmPath.c_str(), m.Width, m.Height, resourceBgr.data(),
                             (UINT)(m.Width * 3), GUID_WICPixelFormat24bppBGR);

    // Always use the baked colormap as the terrain diffuse. The 'File' combo selection
    // is only for the brush/library preview - using it as the terrain texture would tile
    // that single image across the entire map (the bug the admin panel was showing).
    std::string terrainTexName = "colormap.png";

    float halfX = (std::max)(0.5f, (m.Width  - 1) * m.CellSize * 0.5f);
    float halfZ = (std::max)(0.5f, (m.Height - 1) * m.CellSize * 0.5f);

    // Spawn point: prefer the user-placed pin (Set Spawn button), otherwise
    // fall back to map centre. Renderer terrain mesh is centred at origin so:
    //   renderer worldX = (sampleX - (W-1)/2) * cellSize
    float spawnX, spawnY, spawnZ;
    if (g_HasSpawnPoint) {
        float halfW = (m.Width  - 1) * m.CellSize * 0.5f;
        float halfH = (m.Height - 1) * m.CellSize * 0.5f;
        spawnX = g_SpawnSX * m.CellSize - halfW;
        spawnZ = g_SpawnSZ * m.CellSize - halfH;
        spawnY = g_SpawnGroundY + 1.0f; // 1 m above terrain surface
    } else {
        int   spawnSX  = std::clamp(m.Width  / 2, 0, m.Width  - 1);
        int   spawnSZ  = std::clamp(m.Height / 2, 0, m.Height - 1);
        float terrainY = m.Heightmap[(size_t)spawnSZ * m.Width + spawnSX];
        spawnX = 0.0f;
        spawnY = terrainY + 1.0f;
        spawnZ = 0.0f;
    }

    // ----- Rastertek tut. 31 water tuning -----
    // Engine load sirasinda Scene/MapLoader bu degerleri:
    //   - DX11Renderer::SetWaterRTTQuality((WaterRTTQuality)waterRTTQuality)
    //   - LakeComponent::Params().RefRefrParams.x = waterReflRefrScale
    //   - LakeComponent::Params().RefRefrParams.y = waterReflLerp
    // olarak uygular. Editor preview (terrain shader tinti) bu degerlerden
    // etkilenmez; in-engine test ile dogrulanir ("tune-then-test" workflow).
    const char* qstr =
        (g_WaterRTTQualitySel == 0) ? "Low"  :
        (g_WaterRTTQualitySel == 2) ? "High" : "Medium";
    auto jsonEscape = [](const std::string& value) {
        std::string out;
        out.reserve(value.size());
        for (unsigned char ch : value) {
            switch (ch) {
            case '\\': out += "\\\\"; break;
            case '"':  out += "\\\""; break;
            case '\b': out += "\\b";  break;
            case '\f': out += "\\f";  break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (ch < 0x20) {
                    char buf[7];
                    sprintf_s(buf, "\\u%04x", ch);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(ch));
                }
                break;
            }
        }
        return out;
    };

    bool layerPainted[kMaxLayers] = {};
    if (!g_GrassMask.empty() && g_GrassW == m.Width && g_GrassH == m.Height) {
        const size_t pixels = (size_t)m.Width * m.Height;
        const size_t sliceBytes = pixels * 4;
        for (int L = 0; L < kMaxLayers; ++L) {
            const size_t baseOff = (L / 4) * sliceBytes + (L % 4);
            for (size_t p = 0; p < pixels; ++p) {
                if (g_GrassMask[baseOff + p * 4] > 8) {
                    layerPainted[L] = true;
                    break;
                }
            }
        }
    }

    std::string layerTextureJson;
    bool firstLayerTexture = true;
    int exportedLayerTextureCount = 0;
    int paintedLayersWithoutTexture = 0;
    int layerTextureCopyFailures = 0;
    const int exportLayerLimit = std::min(kMaxLayers, 8);
    for (int i = 0; i < exportLayerLimit; ++i) {
        if (g_LayerFile[i].empty()) {
            if (layerPainted[i])
                ++paintedLayersWithoutTexture;
            continue;
        }

        const std::string sourceTexture = g_TextureDir + "\\" + g_LayerFile[i];
        const std::string packedTexture = folder + "\\" + g_LayerFile[i];
        if (GetFileAttributesA(sourceTexture.c_str()) != INVALID_FILE_ATTRIBUTES) {
            if (_stricmp(sourceTexture.c_str(), packedTexture.c_str()) != 0 &&
                !CopyFileA(sourceTexture.c_str(), packedTexture.c_str(), FALSE))
            {
                ++layerTextureCopyFailures;
            }
        } else if (GetFileAttributesA(packedTexture.c_str()) == INVALID_FILE_ATTRIBUTES) {
            ++layerTextureCopyFailures;
        }

        ++exportedLayerTextureCount;
        if (firstLayerTexture) {
            layerTextureJson += "    \"layerTextures\": [\n";
            firstLayerTexture = false;
        } else {
            layerTextureJson += ",\n";
        }
        layerTextureJson += "      { \"layer\": " + std::to_string(i)
            + ", \"file\": \"" + jsonEscape(g_LayerFile[i]) + "\""
            + ", \"tile\": " + std::to_string(std::max(0.5f, g_LayerTile[i])) + " }";
    }
    if (!layerTextureJson.empty())
        layerTextureJson += "\n    ],\n";

    std::vector<std::string> exportWarnings;
    if (!okH || !okS || !okC || !okWM || !okKM || !okSM || !okDM || !okRM)
        exportWarnings.push_back("image-write-failed");
    if (exportedLayerTextureCount == 0)
        exportWarnings.push_back("no-layer-textures");
    if (paintedLayersWithoutTexture > 0)
        exportWarnings.push_back("painted-layer-missing-texture:" + std::to_string(paintedLayersWithoutTexture));
    if (layerTextureCopyFailures > 0)
        exportWarnings.push_back("layer-texture-copy-failed:" + std::to_string(layerTextureCopyFailures));
    if (spawnY <= g_WaterLevel + 0.35f)
        exportWarnings.push_back("spawn-near-water");
    if (g_WaterLevel <= minH - 0.5f || g_WaterLevel >= maxH + 0.5f)
        exportWarnings.push_back("water-level-outside-height-range");

    std::string warningSummary;
    for (size_t i = 0; i < exportWarnings.size(); ++i) {
        if (i > 0)
            warningSummary += ",";
        warningSummary += exportWarnings[i];
    }

    std::string json =
        "{\n  \"name\": \"" + m.Name + "\",\n"
        "  \"terrain\": {\n"
        "    \"heightmap\": \"heightmap.png\",\n"
        "    \"texture\": \"" + terrainTexName + "\",\n"
        "    \"splatmap\": \"splatmap.png\",\n" +
        layerTextureJson +
        "    \"heightScale\": " + std::to_string(range) + ",\n"
        "    \"worldScale\": " + std::to_string(m.CellSize) + ",\n"
        "    \"position\": [0.0, " + std::to_string(minH) + ", 0.0],\n"
        "    \"waterLevel\": " + std::to_string(g_WaterLevel) + ",\n"
        "    \"waterRTTQuality\": \"" + qstr + "\",\n"
        "    \"waterReflRefrScale\": " + std::to_string(g_WaterReflRefrScale) + ",\n"
        "    \"waterReflLerp\": " + std::to_string(g_WaterReflLerp) + ",\n"
        "    \"watermask\": \"watermask.png\",\n"
        "    \"walkmask\": \"walkmask.png\",\n"
        "    \"digmask\": \"digmask.png\",\n"
        "    \"resourceMap\": \"resource_map.png\",\n"
        "    \"diggable\": { \"enabled\": true, \"mask\": \"digmask.png\", \"resourceMap\": \"resource_map.png\", \"blueChannel\": \"clay_sand\", \"greenChannel\": \"soil_roots\", \"redChannel\": \"stone_ore\" },\n"
        "    \"maxSlopeDeg\": 45.0\n"
        "  },\n"
        "  \"spawnPoint\": [" + std::to_string(spawnX) + ", " + std::to_string(spawnY) + ", " + std::to_string(spawnZ) + "],\n"
        "  \"lighting\": {\n"
        "    \"ambient\": [0.18, 0.22, 0.20],\n"
        "    \"directional\": { \"direction\": [-0.35, -0.85, 0.45], \"color\": [1.0, 0.92, 0.78] }\n"
        "  },\n"
        "  \"groundCollider\": { \"position\": [0.0, -1.0, 0.0], \"halfExtents\": ["
        + std::to_string(halfX) + ", 1.0, " + std::to_string(halfZ) + "] },\n"
        "  \"lights\": [],\n"
        "  \"entities\": [\n"
        "    {\n"
        "      \"name\": \"Player\",\n"
        "      \"tag\": \"Player\",\n"
        "      \"model\": \"hunter/T-Pose.fbx\",\n"
        "      \"idleClip\": \"hunter/Idle.fbx\",\n"
        "      \"runClip\": \"hunter/Walking_forward.fbx\",\n"
        "      \"backwardClip\": \"hunter/Walking_back.fbx\",\n"
        "      \"position\": [" + std::to_string(spawnX) + ", " + std::to_string(spawnY) + ", " + std::to_string(spawnZ) + "],\n"
        "      \"scale\": " + std::to_string(g_PlayerScale) + ",\n"
        "      \"collider\": { \"halfExtents\": [0.3, 0.9, 0.3] },\n"
        "      \"rigidbody\": { \"mass\": 1.0, \"useGravity\": true, \"isStatic\": false }\n"
        "    }\n"
        "  ],\n"
        "  \"portals\": [],\n"
        "  \"weather\": {\n"
        "    \"skyZenithColor\": [0.08, 0.22, 0.55],\n"
        "    \"skyHorizonColor\": [0.62, 0.78, 0.86],\n"
        "    \"sunColor\": [1.0, 0.86, 0.62],\n"
        "    \"sunIntensity\": 1.35,\n"
        "    \"sunSize\": 0.065,\n"
        "    \"cloudDensity\": 0.58,\n"
        "    \"cloudSpeed\": 0.012,\n"
        "    \"cloudScale\": 4.5,\n"
        "    \"cloudColor\": [0.94, 0.96, 0.92],\n"
        "    \"fogColor\": [0.62, 0.72, 0.68],\n"
        "    \"fogStart\": 180.0,\n"
        "    \"fogEnd\": 760.0\n"
        "  }\n}\n";
    {
        std::ofstream os(folder + "\\map.json");
        os << json;
    }

    bool okVeg = true;
    {
        std::string vegJson = "{\n  \"placements\": [";
        for (size_t i = 0; i < m.Objects.size(); ++i) {
            const auto& obj = m.Objects[i];
            if (i > 0)
                vegJson += ",";
            float rotDeg = obj.Rotation.y * (180.0f / XM_PI);
            float scale = std::max(0.001f, obj.Scale.x);
            vegJson += "\n    {\n";
            vegJson += "      \"model\": \"" + jsonEscape(obj.Type) + "\",\n";
            vegJson += "      \"position\": [" + std::to_string(obj.Position.x) + ", "
                + std::to_string(obj.Position.y) + ", " + std::to_string(obj.Position.z) + "],\n";
            vegJson += "      \"rotation\": " + std::to_string(rotDeg) + ",\n";
            vegJson += "      \"scale\": " + std::to_string(scale) + ",\n";
            vegJson += "      \"type\": \"" + std::string(SurvivalVegetationTypeFromModel(obj.Type)) + "\"\n";
            vegJson += "    }";
        }
        vegJson += "\n  ]\n}\n";

        std::ofstream os(folder + "\\vegetation.json");
        if (os.is_open()) {
            os << vegJson;
        } else {
            okVeg = false;
        }
    }

    std::string status = "Exported map folder: " + folder
        + "  (heightmap:" + (okH ? "ok" : "FAIL")
        + " splatmap:" + (okS ? "ok" : "FAIL")
        + " colormap:" + (okC ? "ok" : "FAIL")
        + " watermask:" + (okWM ? "ok" : "FAIL")
        + " walkmask:" + (okKM ? "ok" : "FAIL")
        + " slopemap:" + (okSM ? "ok" : "FAIL")
        + " digmask:" + (okDM ? "ok" : "FAIL")
        + " resources:" + (okRM ? "ok" : "FAIL")
        + " vegetation:" + (okVeg ? "ok" : "FAIL");
    if (!warningSummary.empty()) {
        std::string visibleWarnings = warningSummary;
        if (visibleWarnings.size() > 180)
            visibleWarnings = visibleWarnings.substr(0, 177) + "...";
        status += " warnings:" + visibleWarnings + ")";
    } else {
        status += " warnings:none)";
    }
    SetStatus(status.c_str());
    if (!warningSummary.empty())
        OutputDebugStringA(("[TerrainEditor] Export validation warnings: " + warningSummary + "\n").c_str());
}

// =====================================================================================
//  Camera + frame tick
// =====================================================================================
static void TickCamera()
{
    auto lerp = [](float a, float b, float t) { return a + (b - a) * t; };
    const float k = 0.18f;
    g_Cam.STarget.x = lerp(g_Cam.STarget.x, g_Cam.Target.x, k);
    g_Cam.STarget.y = lerp(g_Cam.STarget.y, g_Cam.Target.y, k);
    g_Cam.STarget.z = lerp(g_Cam.STarget.z, g_Cam.Target.z, k);
    g_Cam.SYaw      = lerp(g_Cam.SYaw,      g_Cam.Yaw,      k);
    g_Cam.SPitch    = lerp(g_Cam.SPitch,    g_Cam.Pitch,    k);
    g_Cam.SDistance = lerp(g_Cam.SDistance, g_Cam.Distance, k);

    // Ground clearance
    if (g_Gen.HasMap()) {
        auto& m = g_Gen.GetCurrentMap();
        int sx = (int)std::clamp(g_Cam.STarget.x / m.CellSize, 0.f, (float)(m.Width - 1));
        int sz = (int)std::clamp(g_Cam.STarget.z / m.CellSize, 0.f, (float)(m.Height - 1));
        float h = m.Sample(sx, sz);
        g_Cam.STarget.y = std::max(g_Cam.STarget.y, h);
    }
}

static void ResetCamera()
{
    if (g_Gen.HasMap()) {
        auto& m = g_Gen.GetCurrentMap();
        g_Cam.Target = { m.Width * m.CellSize * 0.5f, 0.f, m.Height * m.CellSize * 0.5f };
        g_Cam.Distance = std::max(m.Width, m.Height) * m.CellSize * 1.2f;
    }
    g_Cam.Yaw = XM_PIDIV4;
    g_Cam.Pitch = XM_PIDIV4 * 0.6f;
}

// =====================================================================================
//  Map operations
// =====================================================================================
static void LockSizeControls(bool lock)
{
    BOOL en = lock ? FALSE : TRUE;
    EnableWindow(g_hMapWSlider, en);
    EnableWindow(g_hMapWEdit,   en);
    EnableWindow(g_hMapHSlider, en);
    EnableWindow(g_hMapHEdit,   en);
    EnableWindow(g_hMapPreset,  en);
    if (g_hMapResPreset) EnableWindow(g_hMapResPreset, en);
}

// Recompute cellSize from the currently-selected world size + heightmap
// resolution and reflect it in the on-panel info label. Shows a warning when
// cell size > 2 m so the user understands why brush sculpting may look blocky.
static void UpdateCellSizeInfo()
{
    if (!g_hMapCellInfo) return;
    int worldW = (int)SendMessage(g_hMapWSlider, TBM_GETPOS, 0, 0);
    int worldH = (int)SendMessage(g_hMapHSlider, TBM_GETPOS, 0, 0);
    int resIdx = std::clamp(g_MapResSel, 0, kMapResOptionCount - 1);
    int gridN  = kMapResOptions[resIdx];
    float csX  = (float)worldW / std::max(1, gridN - 1);
    float csZ  = (float)worldH / std::max(1, gridN - 1);
    char b[160];
    if (csX > 2.f || csZ > 2.f) {
        sprintf_s(b, "Cell %.2f x %.2f m  - WARNING: high cell size, sculpting may look blocky", csX, csZ);
    } else {
        sprintf_s(b, "Cell %.2f x %.2f m  (grid %dx%d)", csX, csZ, gridN, gridN);
    }
    SetWindowTextA(g_hMapCellInfo, b);
}

static void UpdateNewButton()
{
    if (!g_hBtnNew) return;
    bool has = g_Gen.HasMap();
    SetWindowTextA(g_hBtnNew, has ? "Reset Map" : "Create Map");
    // Disable Create until size chosen; always allow Reset.
    EnableWindow(g_hBtnNew, has || g_SizeChosen ? TRUE : FALSE);
}

// ---- Co-op survival island generator ---------------------------------------
// Preset 0 intentionally means "Random" in the UI. The resolved value is kept
// deterministic for the selected seed so the same seed can be reproduced.
static const char* SurvivalIslandPresetName(int preset)
{
    switch (preset) {
    case 1: return "Lagoon";
    case 2: return "Rocky";
    case 3: return "Atoll";
    case 4: return "Twin Cove";
    default: return "Random";
    }
}

static uint32_t IslandMakeSeedFromTick()
{
    uint32_t s = (uint32_t)GetTickCount();
    s ^= (uint32_t)(uintptr_t)&s;
    s ^= 0x9E3779B9u;
    return s ? s : 0xA53A9D17u;
}

static uint32_t IslandHash(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}

static float IslandRand01(uint32_t& state)
{
    state = state * 1664525u + 1013904223u;
    return (IslandHash(state) & 0x00FFFFFFu) / 16777215.0f;
}

static float IslandSmoothstep(float a, float b, float x)
{
    float denom = b - a;
    if (std::fabs(denom) < 1e-6f) return x < a ? 0.f : 1.f;
    float t = std::clamp((x - a) / denom, 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

static float IslandLerp(float a, float b, float t)
{
    return a + (b - a) * t;
}

static float IslandHashGrid(int x, int y, uint32_t seed)
{
    uint32_t h = seed;
    h ^= (uint32_t)x * 0x8DA6B343u;
    h ^= (uint32_t)y * 0xD8163841u;
    return (IslandHash(h) & 0x00FFFFFFu) / 16777215.0f;
}

static float IslandValueNoise(float x, float y, uint32_t seed)
{
    int x0 = (int)std::floor(x);
    int y0 = (int)std::floor(y);
    float fx = x - (float)x0;
    float fy = y - (float)y0;
    float sx = fx * fx * (3.f - 2.f * fx);
    float sy = fy * fy * (3.f - 2.f * fy);

    float a = IslandHashGrid(x0,     y0,     seed);
    float b = IslandHashGrid(x0 + 1, y0,     seed);
    float c = IslandHashGrid(x0,     y0 + 1, seed);
    float d = IslandHashGrid(x0 + 1, y0 + 1, seed);
    float ab = IslandLerp(a, b, sx);
    float cd = IslandLerp(c, d, sx);
    return IslandLerp(ab, cd, sy);
}

static float IslandFbm(float x, float y, uint32_t seed)
{
    float sum = 0.f;
    float amp = 0.55f;
    float norm = 0.f;
    float freq = 1.f;
    for (int i = 0; i < 5; ++i) {
        sum += IslandValueNoise(x * freq, y * freq, seed + (uint32_t)i * 1013u) * amp;
        norm += amp;
        amp *= 0.5f;
        freq *= 2.03f;
    }
    return norm > 0.f ? sum / norm : 0.f;
}

static float IslandBump(float x, float z, float cx, float cz, float rx, float rz)
{
    float dx = (x - cx) / std::max(0.001f, rx);
    float dz = (z - cz) / std::max(0.001f, rz);
    return std::exp(-(dx * dx + dz * dz));
}

static std::string IslandLowerCopy(std::string v)
{
    for (char& c : v)
        c = (char)std::tolower((unsigned char)c);
    return v;
}

static bool IslandFileExists(const std::string& path)
{
    DWORD a = GetFileAttributesA(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static bool IslandDirectoryExists(const std::string& path)
{
    DWORD a = GetFileAttributesA(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static std::string IslandRendererAssetsDir()
{
    std::string tex = g_TextureDir;
    for (char& c : tex)
        if (c == '/') c = '\\';

    std::string low = IslandLowerCopy(tex);
    const std::string suffix = "\\textures\\ground";
    size_t pos = low.rfind(suffix);
    if (pos != std::string::npos)
        return tex.substr(0, pos);

    char exe[MAX_PATH]; GetModuleFileNameA(nullptr, exe, MAX_PATH);
    std::string probe = exe;
    size_t slash = probe.find_last_of("\\/");
    if (slash != std::string::npos) probe.resize(slash);
    for (int i = 0; i < 8; ++i) {
        std::string cand = probe + "\\Homec.Renderer\\assets";
        if (IslandDirectoryExists(cand))
            return cand;
        size_t pp = probe.find_last_of("\\/");
        if (pp == std::string::npos) break;
        probe.resize(pp);
    }
    return {};
}

static int IslandResolvePreset(int presetSel, uint32_t seed)
{
    if (presetSel >= 1 && presetSel <= 4) return presetSel;
    return 1 + (int)(IslandHash(seed ^ 0x51C2A375u) % 4u);
}

static float IslandSlopeAt(const TG::TerrainMap& m, int x, int y)
{
    int x0 = std::max(0, x - 1);
    int x1 = std::min(m.Width - 1, x + 1);
    int y0 = std::max(0, y - 1);
    int y1 = std::min(m.Height - 1, y + 1);
    float dx = m.Heightmap[(size_t)y * m.Width + x1] - m.Heightmap[(size_t)y * m.Width + x0];
    float dz = m.Heightmap[(size_t)y1 * m.Width + x] - m.Heightmap[(size_t)y0 * m.Width + x];
    float denom = std::max(0.05f, m.CellSize * 2.f);
    return std::sqrt(dx * dx + dz * dz) / denom;
}

static void SmoothSurvivalIslandHeights(TG::TerrainMap& m, int iterations)
{
    if (m.Width < 3 || m.Height < 3 || m.Heightmap.empty()) return;
    std::vector<float> tmp(m.Heightmap.size());
    for (int it = 0; it < iterations; ++it) {
        tmp = m.Heightmap;
        for (int y = 1; y < m.Height - 1; ++y) {
            for (int x = 1; x < m.Width - 1; ++x) {
                size_t i = (size_t)y * m.Width + x;
                float h = m.Heightmap[i];
                float avg =
                    m.Heightmap[i] * 4.f +
                    m.Heightmap[i - 1] + m.Heightmap[i + 1] +
                    m.Heightmap[i - m.Width] + m.Heightmap[i + m.Width] +
                    m.Heightmap[i - m.Width - 1] + m.Heightmap[i - m.Width + 1] +
                    m.Heightmap[i + m.Width - 1] + m.Heightmap[i + m.Width + 1];
                avg /= 12.f;
                float blend = (h < g_WaterLevel) ? 0.18f : 0.34f;
                tmp[i] = IslandLerp(h, avg, blend);
            }
        }
        m.Heightmap.swap(tmp);
    }
}

static void SetSurvivalIslandSplatWeight(int layer, size_t pixel, uint8_t value)
{
    if (layer < 0 || layer >= kMaxLayers || g_GrassMask.empty()) return;
    const size_t sliceBytes = (size_t)g_GrassW * g_GrassH * 4;
    g_GrassMask[(layer / 4) * sliceBytes + pixel * 4 + (layer % 4)] = value;
}

static void PaintSurvivalIslandSplat(const TG::TerrainMap& m)
{
    g_GrassW = m.Width;
    g_GrassH = m.Height;
    g_GrassMask.assign((size_t)m.Width * m.Height * kSplatCount * 4, 0);

    for (int y = 0; y < m.Height; ++y) {
        for (int x = 0; x < m.Width; ++x) {
            size_t pixel = (size_t)y * m.Width + x;
            float h = m.Heightmap[pixel];
            float slope = IslandSlopeAt(m, x, y);

            float wet  = IslandSmoothstep(g_WaterLevel - 0.15f, g_WaterLevel + 0.45f, h) *
                         (1.f - IslandSmoothstep(g_WaterLevel + 0.45f, g_WaterLevel + 1.10f, h));
            float sand = IslandSmoothstep(g_WaterLevel + 0.10f, g_WaterLevel + 0.55f, h) *
                         (1.f - IslandSmoothstep(g_WaterLevel + 0.95f, g_WaterLevel + 2.30f, h));
            float rock = std::max(IslandSmoothstep(0.35f, 1.25f, slope),
                                  IslandSmoothstep(g_WaterLevel + 8.0f, g_WaterLevel + 16.0f, h));
            wet  = std::clamp(wet,  0.f, 0.55f);
            sand = std::clamp(sand, 0.f, 0.85f);
            rock = std::clamp(rock, 0.f, 0.95f);

            float grass = std::max(0.f, 1.f - sand - rock - wet);
            float sum = std::max(0.001f, grass + sand + rock + wet);
            grass /= sum; sand /= sum; rock /= sum; wet /= sum;

            SetSurvivalIslandSplatWeight(0, pixel, (uint8_t)std::clamp(grass * 255.f, 0.f, 255.f));
            SetSurvivalIslandSplatWeight(1, pixel, (uint8_t)std::clamp(sand  * 255.f, 0.f, 255.f));
            SetSurvivalIslandSplatWeight(2, pixel, (uint8_t)std::clamp(rock  * 255.f, 0.f, 255.f));
            SetSurvivalIslandSplatWeight(3, pixel, (uint8_t)std::clamp(wet   * 255.f, 0.f, 255.f));
        }
    }

    GrassDirtyClear();
    g_SplatLocked = false;
    g_ExternalSplatPath.clear();
}

static bool AssignSurvivalIslandTextureLayer(int layer,
                                             const std::vector<const char*>& candidates,
                                             float tile)
{
    if (layer < 0 || layer >= kMaxLayers || g_TextureDir.empty())
        return false;

    for (const char* file : candidates) {
        const std::string fullPath = g_TextureDir + "\\" + file;
        if (!IslandFileExists(fullPath))
            continue;
        if (!LoadLayerTextureBGRA8(fullPath, layer))
            continue;

        g_LayerFile[layer] = file;
        g_LayerHasTex[layer] = true;
        g_LayerTile[layer] = tile;
        if (g_hTexSlotCombo) {
            std::string label = std::to_string(layer) + ": " + g_LayerFile[layer];
            SendMessageA(g_hTexSlotCombo, CB_DELETESTRING, layer, 0);
            SendMessageA(g_hTexSlotCombo, CB_INSERTSTRING, layer, (LPARAM)label.c_str());
        }
        return true;
    }

    return false;
}

static void AutoAssignSurvivalIslandTextures()
{
    // Layer layout: 0 inland grass, 1 dry beach sand, 2 rock/cliff, 3 wet shore/dirt.
    AssignSurvivalIslandTextureLayer(0, {
        "Grass_Dirt_Blend_01.png",
        "Grass_Field_01.png",
        "Dry_Grass_Dirt_01.png",
        "field_ground.png",
    }, 28.f);
    AssignSurvivalIslandTextureLayer(1, {
        "terrain_sand_ripple_01.png",
        "terrain_dune_sparse_grass_01.png",
        "terrain_beach_wet_sand_01.png",
    }, 22.f);
    AssignSurvivalIslandTextureLayer(2, {
        "terrain_rocky_beach_01.png",
        "Rocky_Soil_01.png",
        "mossy_rock_ground_01.png",
        "forest_rocky_floor_01.png",
    }, 18.f);
    AssignSurvivalIslandTextureLayer(3, {
        "terrain_beach_wet_sand_01.png",
        "Road_Dirt_01.png",
        "Dark_Gravel_Dirt_01.png",
    }, 18.f);

    if (g_hTexSlotCombo)
        SendMessageA(g_hTexSlotCombo, CB_SETCURSEL, std::clamp(g_ActiveLayer, 0, kMaxLayers - 1), 0);
}

static const char* SurvivalVegetationTypeFromModel(const std::string& model)
{
    std::string low = IslandLowerCopy(model);
    if (low.find("bushes/") == 0 || low.find("bushes\\") == 0) return "bush";
    if (low.find("trees/") == 0 || low.find("trees\\") == 0) return "tree";
    if (low.find("rocks/") == 0 || low.find("rocks\\") == 0) return "rock";
    return "decoration";
}

static bool SurvivalObjectAssetExists(const std::string& modelRel)
{
    std::string assets = IslandRendererAssetsDir();
    if (assets.empty())
        return false;
    return IslandFileExists(assets + "\\Objects\\" + modelRel);
}

static std::string PickExistingSurvivalAsset(const std::vector<const char*>& candidates, uint32_t& rng)
{
    std::vector<std::string> existing;
    for (const char* rel : candidates) {
        if (SurvivalObjectAssetExists(rel))
            existing.emplace_back(rel);
    }
    if (existing.empty())
        return {};
    int idx = (int)(IslandRand01(rng) * (float)existing.size());
    idx = std::clamp(idx, 0, (int)existing.size() - 1);
    return existing[(size_t)idx];
}

static bool CanPlaceSurvivalObject(const std::vector<DirectX::XMFLOAT2>& used,
                                   float x,
                                   float z,
                                   float minDist)
{
    const float minDist2 = minDist * minDist;
    for (const auto& p : used) {
        float dx = p.x - x;
        float dz = p.y - z;
        if (dx * dx + dz * dz < minDist2)
            return false;
    }
    return true;
}

static void AddSurvivalObject(TG::TerrainMap& m,
                              const std::string& modelRel,
                              float worldX,
                              float worldY,
                              float worldZ,
                              float yawRad,
                              float scale)
{
    if (modelRel.empty())
        return;
    TG::PlacedObject obj;
    obj.Type = modelRel;
    obj.Position = { worldX, worldY, worldZ };
    obj.Rotation = { 0.f, yawRad, 0.f };
    obj.Scale = { scale, scale, scale };
    m.Objects.push_back(obj);
}

static float SurvivalScaleJitter(uint32_t& rng, float lo = 0.92f, float hi = 1.12f)
{
    return lo + (hi - lo) * IslandRand01(rng);
}

static float SurvivalPlayerScaleRatio()
{
    // Keep generated props proportional if the editor player preview scale is
    // changed. Default 0.02 is the current Homec hunter reference scale.
    return std::clamp(g_PlayerScale / 0.02f, 0.70f, 1.35f);
}

static float SurvivalBaseScaleForModel(const std::string& modelRel, const char* kind)
{
    std::string low = IslandLowerCopy(modelRel);
    if (strcmp(kind, "tree") == 0) {
        if (low.find("curved_palm") != std::string::npos) return 0.050f;
        if (low.find("tall_palm") != std::string::npos) return 0.054f;
        if (low.find("compact_broadleaf") != std::string::npos) return 0.038f;
        if (low.find("dense_canopy") != std::string::npos) return 0.035f;
        if (low.find("small_broadleaf") != std::string::npos) return 0.033f;
        if (low.find("ancient_olive") != std::string::npos) return 0.034f;
        if (low.find("young_pine") != std::string::npos) return 0.039f;
        return 0.036f;
    }
    if (strcmp(kind, "bush") == 0) {
        if (low.find("bushsmall") != std::string::npos) return 0.018f;
        if (low.find("bushmedium") != std::string::npos) return 0.024f;
        if (low.find("bushbig") != std::string::npos) return 0.031f;
        if (low.find("bushcone") != std::string::npos) return 0.024f;
        return 0.023f;
    }
    if (strcmp(kind, "rock") == 0) {
        // These FBX rock assets are already large in world space. Keep survival
        // generator placements in small prop/boulder territory; large cliffs
        // should come from terrain height, not one gigantic mesh.
        if (low.find("rock_001") != std::string::npos) return 0.030f;
        if (low.find("rock_002") != std::string::npos) return 0.027f;
        if (low.find("rock_003") != std::string::npos) return 0.032f;
        if (low.find("rock_004") != std::string::npos) return 0.030f;
        if (low.find("rock_005") != std::string::npos) return 0.026f;
        if (low.find("rock_006") != std::string::npos) return 0.026f;
        if (low.find("rock_009") != std::string::npos) return 0.055f;
        if (low.find("rock_011") != std::string::npos) return 0.032f;
        if (low.find("rock_012") != std::string::npos) return 0.050f;
        if (low.find("rock_017") != std::string::npos) return 0.052f;
        return 0.035f;
    }
    if (strcmp(kind, "log") == 0) {
        if (low.find("fallen_tree") != std::string::npos) return 0.027f;
        if (low.find("dead_tree") != std::string::npos) return 0.030f;
        return 0.022f;
    }
    return 0.02f;
}

static float SurvivalObjectScaleForModel(const std::string& modelRel,
                                         const char* kind,
                                         uint32_t& rng)
{
    float jitter = 1.0f;
    if (strcmp(kind, "tree") == 0) jitter = SurvivalScaleJitter(rng, 0.90f, 1.16f);
    else if (strcmp(kind, "bush") == 0) jitter = SurvivalScaleJitter(rng, 0.85f, 1.22f);
    else if (strcmp(kind, "rock") == 0) jitter = SurvivalScaleJitter(rng, 0.72f, 1.18f);
    else if (strcmp(kind, "log") == 0)  jitter = SurvivalScaleJitter(rng, 0.82f, 1.10f);
    float scale = SurvivalBaseScaleForModel(modelRel, kind) * SurvivalPlayerScaleRatio() * jitter;
    if (strcmp(kind, "rock") == 0)
        scale = std::clamp(scale, 0.014f, 0.085f);
    return scale;
}

static void PlaceSurvivalIslandSpawn(const TG::TerrainMap& m)
{
    float bestScore = 1e30f;
    int bestX = m.Width / 2;
    int bestY = m.Height / 2;
    const float targetX = 0.48f;
    const float targetY = 0.58f;

    for (int y = 2; y < m.Height - 2; y += 2) {
        float fy = (m.Height > 1) ? (float)y / (m.Height - 1) : 0.5f;
        for (int x = 2; x < m.Width - 2; x += 2) {
            float h = m.Heightmap[(size_t)y * m.Width + x];
            if (h < g_WaterLevel + 0.85f || h > g_WaterLevel + 8.5f) continue;
            float slope = IslandSlopeAt(m, x, y);
            if (slope > 0.45f) continue;

            float fx = (m.Width > 1) ? (float)x / (m.Width - 1) : 0.5f;
            float dx = fx - targetX;
            float dy = fy - targetY;
            float centreDx = fx - 0.5f;
            float centreDy = fy - 0.5f;
            float centreDist = std::sqrt(centreDx * centreDx + centreDy * centreDy);
            if (centreDist > 0.42f) continue;

            float score = dx * dx + dy * dy + slope * 0.35f +
                          std::fabs(h - (g_WaterLevel + 2.2f)) * 0.035f;
            if (score < bestScore) {
                bestScore = score;
                bestX = x;
                bestY = y;
            }
        }
    }

    g_SpawnSX = std::clamp(bestX, 0, m.Width - 1);
    g_SpawnSZ = std::clamp(bestY, 0, m.Height - 1);
    g_SpawnGroundY = m.Heightmap[(size_t)g_SpawnSZ * m.Width + g_SpawnSX];
    g_HasSpawnPoint = true;
    g_SetSpawnMode = false;
}

static void PopulateSurvivalIslandObjects(TG::TerrainMap& m,
                                          uint32_t seed,
                                          int preset,
                                          int worldW,
                                          int worldH)
{
    m.Objects.clear();

    uint32_t rng = seed ^ 0x64E9A73Bu;
    const float halfW = (m.Width  - 1) * m.CellSize * 0.5f;
    const float halfH = (m.Height - 1) * m.CellSize * 0.5f;
    const float rawAreaScale = (worldW * worldH) / (2048.f * 2048.f);
    const float densityScale = std::clamp(std::pow(std::max(0.01f, rawAreaScale), 0.82f), 0.22f, 2.40f);
    const int treeTarget = std::clamp((int)(125.f * densityScale), 28, 300);
    const int bushTarget = std::clamp((int)(180.f * densityScale), 42, 430);
    const int rockTarget = std::clamp((int)(95.f  * densityScale), 26, 240);
    const int logTarget  = std::clamp((int)(18.f  * densityScale), 5, 44);

    const std::vector<const char*> treeModels = {
        "trees/Curved_Palm_Tree_01.fbx",
        "trees/Tall_Palm_Tree_01.fbx",
        "trees/Compact_Broadleaf_Tree_01.fbx",
        "trees/Dense_Canopy_Tree_01.fbx",
        "trees/Small_Broadleaf_Tree_01.fbx",
        "trees/Ancient_Olive_Tree_01.fbx",
        "trees/Young_Pine_Tree_01.fbx",
    };
    const std::vector<const char*> bushModels = {
        "bushes/BushSmall/BushSmall1.fbx",
        "bushes/BushSmall/BushSmall2.fbx",
        "bushes/BushMedium/BushMed1.fbx",
        "bushes/BushMedium/BushMed2.fbx",
        "bushes/BushBig/BushBig1.fbx",
        "bushes/BushCone/BushCone1.fbx",
    };
    const std::vector<const char*> rockModels = {
        "rocks/Rock_001.fbx", "rocks/Rock_002.fbx", "rocks/Rock_003.fbx",
        "rocks/Rock_004.fbx", "rocks/Rock_005.fbx", "rocks/Rock_006.fbx",
        "rocks/Rock_009.fbx", "rocks/Rock_011.fbx", "rocks/Rock_012.fbx",
        "rocks/Rock_017.fbx",
    };
    const std::vector<const char*> logModels = {
        "trees/log_01.fbx",
        "trees/fallen_tree.fbx",
        "trees/dead_tree_1.fbx",
        "trees/Dead_Branch_Tree_01.fbx",
    };

    std::vector<DirectX::XMFLOAT2> usedTrees;
    std::vector<DirectX::XMFLOAT2> usedBushes;
    std::vector<DirectX::XMFLOAT2> usedRocks;

    auto sampleCandidate = [&](int& sx, int& sy, float& h, float& slope,
                               float& worldX, float& worldZ) {
        sx = 2 + (int)(IslandRand01(rng) * (float)std::max(1, m.Width - 4));
        sy = 2 + (int)(IslandRand01(rng) * (float)std::max(1, m.Height - 4));
        sx = std::clamp(sx, 2, m.Width - 3);
        sy = std::clamp(sy, 2, m.Height - 3);
        h = m.Heightmap[(size_t)sy * m.Width + sx];
        slope = IslandSlopeAt(m, sx, sy);
        worldX = sx * m.CellSize - halfW;
        worldZ = sy * m.CellSize - halfH;
    };

    auto farFromSpawn = [&](float worldX, float worldZ, float minDist) {
        if (!g_HasSpawnPoint)
            return true;
        float spawnX = g_SpawnSX * m.CellSize - halfW;
        float spawnZ = g_SpawnSZ * m.CellSize - halfH;
        float dx = worldX - spawnX;
        float dz = worldZ - spawnZ;
        return dx * dx + dz * dz >= minDist * minDist;
    };

    auto addMany = [&](int target, const char* kind) {
        int placed = 0;
        int attempts = target * 45;
        for (int a = 0; a < attempts && placed < target; ++a) {
            int sx, sy;
            float h, slope, wx, wz;
            sampleCandidate(sx, sy, h, slope, wx, wz);
            if (h < g_WaterLevel + 0.55f)
                continue;

            float fx = (m.Width  > 1) ? (float)sx / (m.Width  - 1) : 0.5f;
            float fy = (m.Height > 1) ? (float)sy / (m.Height - 1) : 0.5f;
            float dx = fx - 0.5f;
            float dy = fy - 0.5f;
            float centerDist = std::sqrt(dx * dx + dy * dy);
            float forest = IslandFbm(fx * 8.0f + 13.7f, fy * 8.0f - 8.2f, seed + 701u);
            float coastBand = 1.f - IslandSmoothstep(g_WaterLevel + 1.0f, g_WaterLevel + 4.2f, h);
            float yaw = IslandRand01(rng) * XM_2PI;

            if (strcmp(kind, "tree") == 0) {
                if (h < g_WaterLevel + 1.45f || h > g_WaterLevel + 17.0f || slope > 0.34f)
                    continue;
                if (forest < (preset == 3 ? 0.54f : 0.42f))
                    continue;
                if (!farFromSpawn(wx, wz, 58.f) || !CanPlaceSurvivalObject(usedTrees, wx, wz, 24.f))
                    continue;
                std::string model = PickExistingSurvivalAsset(treeModels, rng);
                float scale = SurvivalObjectScaleForModel(model, "tree", rng);
                AddSurvivalObject(m, model, wx, h, wz, yaw, scale);
                usedTrees.push_back({ wx, wz });
                ++placed;
            } else if (strcmp(kind, "bush") == 0) {
                if (h < g_WaterLevel + 0.95f || h > g_WaterLevel + 12.5f || slope > 0.46f)
                    continue;
                if (forest < 0.30f && coastBand < 0.35f)
                    continue;
                if (!farFromSpawn(wx, wz, 34.f) || !CanPlaceSurvivalObject(usedBushes, wx, wz, 9.0f))
                    continue;
                std::string model = PickExistingSurvivalAsset(bushModels, rng);
                float scale = SurvivalObjectScaleForModel(model, "bush", rng);
                AddSurvivalObject(m, model, wx, h, wz, yaw, scale);
                usedBushes.push_back({ wx, wz });
                ++placed;
            } else if (strcmp(kind, "rock") == 0) {
                if (h < g_WaterLevel + 0.35f || h > g_WaterLevel + 22.0f || slope > 0.82f)
                    continue;
                float rockyChance = std::max(coastBand, IslandSmoothstep(0.22f, 0.64f, slope));
                if (rockyChance < 0.28f && centerDist < 0.25f)
                    continue;
                if (!farFromSpawn(wx, wz, 28.f) || !CanPlaceSurvivalObject(usedRocks, wx, wz, 14.f))
                    continue;
                std::string model = PickExistingSurvivalAsset(rockModels, rng);
                float scale = SurvivalObjectScaleForModel(model, "rock", rng);
                AddSurvivalObject(m, model, wx, h + 0.02f, wz, yaw, scale);
                usedRocks.push_back({ wx, wz });
                ++placed;
            } else {
                if (h < g_WaterLevel + 0.85f || h > g_WaterLevel + 8.0f || slope > 0.38f)
                    continue;
                if (!farFromSpawn(wx, wz, 40.f) || !CanPlaceSurvivalObject(usedTrees, wx, wz, 16.f))
                    continue;
                std::string model = PickExistingSurvivalAsset(logModels, rng);
                float scale = SurvivalObjectScaleForModel(model, "log", rng);
                AddSurvivalObject(m, model, wx, h + 0.02f, wz, yaw, scale);
                usedTrees.push_back({ wx, wz });
                ++placed;
            }
        }
    };

    addMany(treeTarget, "tree");
    addMany(bushTarget, "bush");
    addMany(rockTarget, "rock");
    addMany(logTarget,  "log");
}

struct SurvivalReliefFeature
{
    float cx, cz;
    float rx, rz;
    float amount;
    float step;
    int mode; // 0 hill, 1 dig basin, 2 terraced shelf
};

static void ApplySurvivalIslandGameplayRelief(TG::TerrainMap& m,
                                              uint32_t seed,
                                              int preset,
                                              int worldW,
                                              int worldH)
{
    if (m.Width < 3 || m.Height < 3 || m.Heightmap.empty())
        return;

    uint32_t rng = seed ^ 0xC411ED5u;
    const float longSide = (float)std::max(worldW, worldH);
    const float reliefScale = std::clamp(std::pow(std::max(0.20f, longSide / 2048.0f), 0.22f),
                                         0.82f, 1.26f);
    const float rockyBoost = (preset == 2) ? 1.28f : 1.0f;
    std::vector<SurvivalReliefFeature> features;

    auto addFeature = [&](int mode, float minR, float maxR, float amountLo, float amountHi) {
        const float ang = IslandRand01(rng) * XM_2PI;
        const float r = minR + (maxR - minR) * IslandRand01(rng);
        SurvivalReliefFeature f{};
        f.cx = std::cos(ang) * r;
        f.cz = std::sin(ang) * r;
        f.rx = 0.13f + IslandRand01(rng) * 0.18f;
        f.rz = 0.10f + IslandRand01(rng) * 0.16f;
        f.amount = (amountLo + (amountHi - amountLo) * IslandRand01(rng)) * reliefScale;
        f.step = (0.65f + IslandRand01(rng) * 0.55f) * reliefScale;
        f.mode = mode;
        features.push_back(f);
    };

    const int hillCount = (preset == 2) ? 6 : 4;
    const int basinCount = (preset == 3) ? 2 : 4;
    const int shelfCount = (preset == 2) ? 4 : 3;
    for (int i = 0; i < hillCount; ++i)
        addFeature(0, 0.06f, 0.42f, 1.25f, 3.85f * rockyBoost);
    for (int i = 0; i < basinCount; ++i)
        addFeature(1, 0.15f, 0.48f, 0.80f, 2.10f);
    for (int i = 0; i < shelfCount; ++i)
        addFeature(2, 0.08f, 0.38f, 0.75f, 1.80f * rockyBoost);

    const float ridgeDir = IslandRand01(rng) * XM_2PI;
    const float ridgeC = std::cos(ridgeDir);
    const float ridgeS = std::sin(ridgeDir);
    const float ridgeWidth = (preset == 2) ? 0.020f : 0.034f;
    const float ridgePower = ((preset == 2) ? 5.4f : 3.6f) * reliefScale;

    for (int y = 0; y < m.Height; ++y) {
        float nz = (m.Height > 1) ? ((float)y / (m.Height - 1) - 0.5f) * 2.f : 0.f;
        for (int x = 0; x < m.Width; ++x) {
            float nx = (m.Width > 1) ? ((float)x / (m.Width - 1) - 0.5f) * 2.f : 0.f;
            float dist = std::sqrt(nx * nx + nz * nz);
            size_t idx = (size_t)y * m.Width + x;
            float h = m.Heightmap[idx];
            if (h < g_WaterLevel + 0.10f)
                continue;

            const float coastProtect = IslandSmoothstep(0.72f, 0.38f, dist);
            const float inland = IslandSmoothstep(g_WaterLevel + 0.75f, g_WaterLevel + 7.2f, h) *
                                 coastProtect;
            if (inland <= 0.001f)
                continue;

            const float along = nx * ridgeC + nz * ridgeS;
            const float across = -nx * ridgeS + nz * ridgeC;
            float mainRidge = std::exp(-(across * across) / ridgeWidth) *
                              IslandSmoothstep(-0.62f, 0.56f, along) * inland;
            float brokenRidge = IslandFbm(nx * 4.2f + 19.0f, nz * 4.2f - 7.0f, seed + 0x501u);
            h += mainRidge * ridgePower * (0.60f + brokenRidge * 0.55f);

            const float wrinkle = IslandFbm(nx * 7.4f - 3.0f, nz * 7.4f + 9.0f, seed + 0x721u) - 0.5f;
            const float valley = IslandFbm(nx * 2.2f + 31.0f, nz * 2.2f - 22.0f, seed + 0xA91u);
            h += wrinkle * 1.25f * inland * reliefScale;
            h -= IslandSmoothstep(0.22f, 0.62f, valley) * 0.70f * inland * reliefScale;

            for (const auto& f : features) {
                const float bump = IslandBump(nx, nz, f.cx, f.cz, f.rx, f.rz) * inland;
                if (bump <= 0.001f)
                    continue;

                if (f.mode == 0) {
                    h += bump * f.amount;
                } else if (f.mode == 1) {
                    const float floorH = g_WaterLevel + 0.82f + f.step * 0.35f;
                    const float lowered = std::max(floorH, h - f.amount);
                    h = IslandLerp(h, lowered, std::clamp(bump * 0.82f, 0.f, 0.88f));
                } else {
                    const float base = g_WaterLevel + 2.0f;
                    const float terraced = base + std::floor((h - base) / std::max(0.25f, f.step) + 0.5f) * f.step;
                    h = IslandLerp(h, terraced, std::clamp(bump * 0.55f, 0.f, 0.55f));
                    h += bump * f.amount * 0.32f;
                }
            }

            const float high = IslandSmoothstep(g_WaterLevel + 5.5f, g_WaterLevel + 15.0f, h) *
                               coastProtect;
            if (high > 0.001f) {
                const float terraceNoise = IslandFbm(nx * 3.1f + 5.0f, nz * 3.1f - 12.0f, seed + 0xD33u);
                const float mask = IslandSmoothstep(0.48f, 0.82f, terraceNoise) * high;
                const float step = 1.15f * reliefScale;
                const float base = g_WaterLevel + 3.0f;
                const float terraced = base + std::floor((h - base) / step + 0.5f) * step;
                h = IslandLerp(h, terraced, std::clamp(mask * 0.28f, 0.f, 0.32f));
            }

            m.Heightmap[idx] = std::clamp(h, g_WaterLevel - 5.5f, g_WaterLevel + 34.0f * reliefScale);
        }
    }
}

static bool CreateSurvivalIslandMap(const std::string& rawName,
                                    int worldW,
                                    int worldH,
                                    int gridN,
                                    uint32_t seed,
                                    int presetSel)
{
    if (gridN < 33) gridN = 33;
    worldW = std::clamp(worldW, 64, 4096);
    worldH = std::clamp(worldH, 64, 4096);
    seed = seed ? seed : IslandMakeSeedFromTick();
    int preset = IslandResolvePreset(presetSel, seed);

    const int W = gridN;
    const int H = gridN;
    const float csX = (float)worldW / std::max(1, gridN - 1);
    const float csZ = (float)worldH / std::max(1, gridN - 1);
    const float cellSize = (csX + csZ) * 0.5f;
    std::string name = rawName.empty() ? "CoopIsland" : rawName;

    g_WaterLevel = 0.55f;
    g_Gen.NewMap(name, W, H, cellSize, g_WaterLevel - 3.0f);
    auto& m = g_Gen.GetCurrentMapMutable();
    g_Undo.clear();

    uint32_t rng = seed ^ 0xBADC0DEu;
    const float phaseA = IslandRand01(rng) * XM_2PI;
    const float phaseB = IslandRand01(rng) * XM_2PI;
    float radiusBase = 0.67f + (IslandRand01(rng) - 0.5f) * 0.06f;
    if (preset == 2) radiusBase -= 0.02f;
    if (preset == 3) radiusBase += 0.05f;
    if (preset == 4) radiusBase += 0.02f;

    const float ridgeDir = IslandRand01(rng) * XM_2PI;
    const float ridgeC = std::cos(ridgeDir);
    const float ridgeS = std::sin(ridgeDir);

    for (int y = 0; y < H; ++y) {
        float vz = (H > 1) ? ((float)y / (H - 1) - 0.5f) * 2.f : 0.f;
        for (int x = 0; x < W; ++x) {
            float vx = (W > 1) ? ((float)x / (W - 1) - 0.5f) * 2.f : 0.f;
            float dist = std::sqrt(vx * vx + vz * vz);
            float angle = std::atan2(vz, vx);

            float edgeNoise = (IslandFbm(std::cos(angle) * 2.4f + 12.7f,
                                         std::sin(angle) * 2.4f - 4.2f,
                                         seed + 17u) - 0.5f) * 0.18f;
            edgeNoise += std::sin(angle * 3.f + phaseA) * 0.035f;
            edgeNoise += std::sin(angle * 5.f + phaseB) * 0.024f;
            if (preset == 4) edgeNoise += std::cos(angle * 2.f - phaseA) * 0.055f;

            float radius = radiusBase + edgeNoise;
            float land = IslandSmoothstep(radius + 0.075f, radius - 0.060f, dist);
            float inland = IslandSmoothstep(radius - 0.045f, radius - 0.34f, dist);

            float seabed = g_WaterLevel - 2.0f -
                3.2f * IslandSmoothstep(radius + 0.04f, 1.35f, dist);
            float broad = IslandFbm(vx * 2.7f + 41.f, vz * 2.7f - 29.f, seed + 101u);
            float detail = IslandFbm(vx * 13.5f - 7.f, vz * 13.5f + 3.f, seed + 211u) - 0.5f;
            float hills = std::pow(std::max(0.f, inland), 1.30f) *
                          std::pow(std::max(0.f, broad), 1.65f) * 8.5f;
            float landHeight = g_WaterLevel + 0.22f + inland * 2.7f + hills + detail * 0.55f;

            if (preset == 1) {
                float lagoon = IslandBump(vx, vz, -0.12f, 0.08f, 0.30f, 0.22f);
                float southCove = IslandBump(vx, vz, 0.02f, 0.63f, 0.22f, 0.18f);
                landHeight = IslandLerp(landHeight, g_WaterLevel - 0.45f, lagoon * 0.82f * land);
                landHeight = IslandLerp(landHeight, g_WaterLevel + 0.10f, southCove * 0.55f * land);
            } else if (preset == 2) {
                float along = vx * ridgeC + vz * ridgeS;
                float across = -vx * ridgeS + vz * ridgeC;
                float ridge = std::exp(-(across * across) / 0.030f) *
                              IslandSmoothstep(-0.65f, 0.50f, along) * inland;
                landHeight += ridge * 8.0f + hills * 0.35f;
            } else if (preset == 3) {
                float centerLagoon = IslandSmoothstep(0.38f, 0.14f, dist);
                float ring = std::exp(-((dist - 0.52f) * (dist - 0.52f)) / 0.018f);
                landHeight = IslandLerp(landHeight, g_WaterLevel - 0.35f, centerLagoon * 0.88f * land);
                landHeight += ring * 2.4f * land;
            } else if (preset == 4) {
                float lobeA = IslandBump(vx, vz, -0.30f, -0.03f, 0.34f, 0.42f);
                float lobeB = IslandBump(vx, vz,  0.31f,  0.08f, 0.35f, 0.40f);
                float coveA = IslandBump(vx, vz, -0.68f,  0.18f, 0.18f, 0.26f);
                float coveB = IslandBump(vx, vz,  0.70f, -0.14f, 0.18f, 0.24f);
                landHeight += (lobeA + lobeB) * 1.05f * inland;
                landHeight = IslandLerp(landHeight, g_WaterLevel + 0.05f, (coveA + coveB) * 0.42f * land);
            }

            float h = IslandLerp(seabed, landHeight, land);
            h = std::clamp(h, g_WaterLevel - 5.5f, g_WaterLevel + 30.0f);
            m.Heightmap[(size_t)y * W + x] = h;
        }
    }

    SmoothSurvivalIslandHeights(m, preset == 2 ? 1 : 2);
    ApplySurvivalIslandGameplayRelief(m, seed, preset, worldW, worldH);
    SmoothSurvivalIslandHeights(m, 1);
    g_Gen.ClampHeightRect(0, 0, W - 1, H - 1);
    g_Gen.MarkRegionDirty(0, 0, W - 1, H - 1);
    g_Gen.MarkUnsaved();

    PlaceSurvivalIslandSpawn(m);
    PaintSurvivalIslandSplat(m);
    AutoAssignSurvivalIslandTextures();
    PopulateSurvivalIslandObjects(m, seed, preset, worldW, worldH);

    g_GR.UploadFullHeightmap(m);
    g_GR.EnsureSplat(W, H);
    g_GR.UploadFullSplat();
    ResetCamera();

    char msg[240];
    sprintf_s(msg, "Co-op survival island: %s  |  seed %u  |  objects %zu  |  %dm x %dm  |  grid %dx%d",
              SurvivalIslandPresetName(preset), seed, m.Objects.size(), worldW, worldH, W, H);
    SetStatus(msg);
    InvalidateRect(g_hCanvas, nullptr, FALSE);
    return true;
}

static void DoUnloadMap()
{
    g_Gen.Unload();
    g_Undo.clear();
    g_GrassMask.clear();
    g_GrassW = g_GrassH = 0;
    GrassDirtyClear();
    g_SplatLocked = false;
    g_ExternalSplatPath.clear();
    g_SizeChosen = false;
    LockSizeControls(false);
    UpdateNewButton();
    SetStatus("Map unloaded - choose Width/Height and click Create Map");
    InvalidateRect(g_hCanvas, nullptr, FALSE);
}

// Map "size" is now the world footprint in metres. The actual vertex grid is
// driven by the separate Heightmap Resolution dropdown so big worlds can keep
// a tight (~1 m) cell size and avoid the blocky raise look.
static void DoNewMap(int worldW, int worldH)
{
    char name[128]; GetWindowTextA(g_hMapName, name, 128);
    std::string n = name[0] ? name : "untitled";

    int resIdx = std::clamp(g_MapResSel, 0, kMapResOptionCount - 1);
    int gridN  = kMapResOptions[resIdx];                // samples per side
    int W      = gridN;                                  // heightmap width
    int H      = gridN;                                  // heightmap height
    float cellSizeX = (float)worldW / std::max(1, gridN - 1);
    float cellSizeZ = (float)worldH / std::max(1, gridN - 1);
    // TerrainMap stores a single cellSize; pick the dominant axis so world
    // extents come out right when worldW == worldH (the common case). When
    // they differ, average is the least-bad choice without changing the data
    // model.
    float cellSize  = (cellSizeX + cellSizeZ) * 0.5f;

    // Yeni harita: duz cim zemin. baseHeight=2.0 cim renk bandinin (smoothstep 0.5..4.0)
    // ortasina denk geldigi icin shader fallback'i yesil verir; splat henuz bos olsa bile
    // kullanici tum bos haritada cimen gorur.
    g_Gen.NewMap(n, W, H, cellSize, 2.0f);
    g_Undo.clear();
    g_GR.UploadFullHeightmap(g_Gen.GetCurrentMap());

    // Init splat as kSplatCount RGBA8 textures, all zeros. Nothing painted -> fallback.
    g_GrassW = W; g_GrassH = H;
    g_GrassMask.assign((size_t)W * H * kSplatCount * 4, 0);
    GrassDirtyClear();
    g_SplatLocked = false;
    g_ExternalSplatPath.clear();
    g_GR.EnsureSplat(W, H);
    g_GR.UploadFullSplat();

    LockSizeControls(true);
    UpdateNewButton();
    ResetCamera();
    char msg[160];
    sprintf_s(msg, "Map created %dm x %dm  |  grid %dx%d  |  cell %.2f m",
              worldW, worldH, W, H, cellSize);
    SetStatus(msg);
    if (cellSize > 2.0f)
    {
        OutputDebugStringA(("[TerrainEditor] Warning: Cell size is high (" +
            std::to_string(cellSize) + " m). Terrain sculpting may look blocky."
            " Use higher heightmap resolution.\n").c_str());
    }
    InvalidateRect(g_hCanvas, nullptr, FALSE);
}

static void DoNewSurvivalIslandMap(int worldW, int worldH, uint32_t seed, int presetSel)
{
    char name[128]; GetWindowTextA(g_hMapName, name, 128);
    std::string n = name[0] ? name : "CoopIsland";

    int resIdx = std::clamp(g_MapResSel, 0, kMapResOptionCount - 1);
    int gridN = kMapResOptions[resIdx];
    if (CreateSurvivalIslandMap(n, worldW, worldH, gridN, seed, presetSel)) {
        LockSizeControls(true);
        UpdateNewButton();
    }
}

static void DoSaveMap()
{
    if (!g_Gen.HasMap()) { SetStatus("No map to save"); return; }
    // Sync the name typed in the panel into the current map BEFORE saving;
    // otherwise the generator keeps writing under the old/default name and the
    // user thinks save "didn't work" because their typed name never appears.
    char name[128] = ""; GetWindowTextA(g_hMapName, name, 128);
    if (name[0]) {
        auto& mm = g_Gen.GetCurrentMapMutable();
        if (mm.Name != name) mm.Name = name;
    }
    bool ok = g_Gen.SaveMap(false);
    if (!ok) {
        // Treat "already exists" as the most common cause and offer overwrite.
        if (MessageBoxA(g_hMain, "Overwrite existing map?", "Save", MB_YESNO | MB_ICONQUESTION) == IDYES)
            ok = g_Gen.SaveMap(true);
    }
    if (ok) {
        RefreshMapListUI();
        char st[160]; sprintf_s(st, "Saved: %s", g_Gen.GetCurrentMap().Name.c_str());
        SetStatus(st);
    } else {
        std::string err = g_Gen.GetLastError();
        if (err.empty()) err = "(unknown error - check Maps directory permissions)";
        char st[320]; sprintf_s(st, "Save FAILED: %s", err.c_str());
        SetStatus(st);
        MessageBoxA(g_hMain, st, "Save failed", MB_ICONERROR);
    }
}

static void DoLoadSelected()
{
    int sel = (int)SendMessageA(g_hMapList, CB_GETCURSEL, 0, 0);
    if (sel < 0) return;
    char buf[128]; SendMessageA(g_hMapList, CB_GETLBTEXT, sel, (LPARAM)buf);
    if (g_Gen.LoadMap(buf)) {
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
        SetWindowTextA(g_hMapName, buf);
        SendMessage(g_hMapWSlider, TBM_SETPOS, TRUE, m.Width);
        SendMessage(g_hMapHSlider, TBM_SETPOS, TRUE, m.Height);
        char b[16]; sprintf_s(b, "%d", m.Width);  SetWindowTextA(g_hMapWEdit, b);
        sprintf_s(b, "%d", m.Height); SetWindowTextA(g_hMapHEdit, b);
        LockSizeControls(true);
        UpdateNewButton();
        ResetCamera();
        SetStatus("Loaded");
        InvalidateRect(g_hCanvas, nullptr, FALSE);
    } else {
        SetStatus(g_Gen.GetLastError().c_str());
    }
}

// =====================================================================================
//  UI Layout
// =====================================================================================
static HFONT g_UIFont = nullptr;

static size_t RegisterPanelChild(HWND hw, int x, int y, int w, int h, bool addToCurrentGroup)
{
    PanelChild c;
    c.hw = hw;
    c.ox = x;
    c.oy = y;
    c.ow = w;
    c.oh = h;
    c.offscreenHidden = false;

    g_PanelChildren.push_back(c);
    size_t idx = g_PanelChildren.size() - 1;

    // Son açılan group içinde kalan kontrolleri o group'a bağla.
    // Böylece collapse/expand ve scroll aynı layout verisini kullanır.
    if (addToCurrentGroup && !g_PanelGroups.empty())
    {
        PanelGroup& g = g_PanelGroups.back();

        const bool insideGroup =
            y >= g.origY &&
            y < g.origY + g.expandedH &&
            hw != g.box &&
            hw != g.toggle;

        if (insideGroup)
        {
            g.childIdx.push_back(idx);
            g.childOffY.push_back(y - g.origY);
        }
    }

    return idx;
}

static HWND MakeText(const char* t, int x, int y, int w, int h)
{
    HWND hw = CreateWindowA(
        "STATIC",
        t,
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
        x, y, w, h,
        g_hPanelContent,
        nullptr,
        g_hInst,
        nullptr
    );

    SendMessageA(hw, WM_SETFONT, (WPARAM)g_UIFont, TRUE);
    RegisterPanelChild(hw, x, y, w, h, true);
    return hw;
}

static HWND MakeButton(const char* t, int x, int y, int w, int h, int id)
{
    HWND hw = CreateWindowA(
        "BUTTON",
        t,
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
        x, y, w, h,
        g_hPanelContent,
        (HMENU)(intptr_t)id,
        g_hInst,
        nullptr
    );

    SendMessageA(hw, WM_SETFONT, (WPARAM)g_UIFont, TRUE);
    RegisterPanelChild(hw, x, y, w, h, true);
    return hw;
}

static HWND MakeCheck(const char* t, int x, int y, int w, int h, int id, bool on)
{
    HWND hw = CreateWindowA(
        "BUTTON",
        t,
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_AUTOCHECKBOX,
        x, y, w, h,
        g_hPanelContent,
        (HMENU)(intptr_t)id,
        g_hInst,
        nullptr
    );

    SendMessageA(hw, WM_SETFONT, (WPARAM)g_UIFont, TRUE);
    SendMessageA(hw, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0);

    RegisterPanelChild(hw, x, y, w, h, true);
    return hw;
}

static HWND MakeEdit(const char* t, int x, int y, int w, int h, int id)
{
    HWND hw = CreateWindowA(
        "EDIT",
        t,
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_BORDER | ES_AUTOHSCROLL,
        x, y, w, h,
        g_hPanelContent,
        (HMENU)(intptr_t)id,
        g_hInst,
        nullptr
    );

    SendMessageA(hw, WM_SETFONT, (WPARAM)g_UIFont, TRUE);
    RegisterPanelChild(hw, x, y, w, h, true);
    return hw;
}

static HWND MakeSlider(int x, int y, int w, int h, int id, int mn, int mx, int val)
{
    HWND hw = CreateWindowA(
        TRACKBAR_CLASSA,
        "",
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | TBS_HORZ | TBS_NOTICKS,
        x, y, w, h,
        g_hPanelContent,
        (HMENU)(intptr_t)id,
        g_hInst,
        nullptr
    );

    SendMessageA(hw, TBM_SETRANGE, TRUE, MAKELONG(mn, mx));
    SendMessageA(hw, TBM_SETPOS, TRUE, val);

    RegisterPanelChild(hw, x, y, w, h, true);
    return hw;
}

static HWND MakeCombo(int x, int y, int w, int h, int id)
{
    HWND hw = CreateWindowA(
        "COMBOBOX",
        "",
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | CBS_DROPDOWNLIST | WS_VSCROLL,
        x, y, w, h,
        g_hPanelContent,
        (HMENU)(intptr_t)id,
        g_hInst,
        nullptr
    );

    SendMessageA(hw, WM_SETFONT, (WPARAM)g_UIFont, TRUE);
    RegisterPanelChild(hw, x, y, w, h, true);
    return hw;
}

static HWND MakeGroup(const char* t, int x, int y, int w, int h)
{
    HWND hw = CreateWindowA(
        "BUTTON",
        t,
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_GROUPBOX,
        x, y, w, h,
        g_hPanelContent,
        nullptr,
        g_hInst,
        nullptr
    );

    SendMessageA(hw, WM_SETFONT, (WPARAM)g_UIFont, TRUE);

    // Groupbox da normal child gibi scroll edilecek.
    g_PanelChildren.push_back({ hw, x, y, w, h, false });

    return hw;
}

// =====================================================================================
//  Settings Modal Dialog
// =====================================================================================
static HWND g_hSettingsDlg = nullptr;

static HFONT DlgFont()
{
    static HFONT f = CreateFontA(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, VARIABLE_PITCH, "Segoe UI");
    return f;
}

static HWND DlgLabel(HWND dlg, const char* t, int x, int y, int w, int h)
{
    HWND hw = CreateWindowA("STATIC", t, WS_CHILD | WS_VISIBLE, x, y, w, h, dlg, nullptr, g_hInst, nullptr);
    SendMessage(hw, WM_SETFONT, (WPARAM)DlgFont(), TRUE);
    return hw;
}

static HWND DlgEdit(HWND dlg, const char* t, int x, int y, int w, int h, int id)
{
    HWND hw = CreateWindowA("EDIT", t, WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
                            x, y, w, h, dlg, (HMENU)(intptr_t)id, g_hInst, nullptr);
    SendMessage(hw, WM_SETFONT, (WPARAM)DlgFont(), TRUE);
    return hw;
}

static HWND DlgCheck(HWND dlg, const char* t, int x, int y, int w, int h, int id, bool on)
{
    HWND hw = CreateWindowA("BUTTON", t, WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                            x, y, w, h, dlg, (HMENU)(intptr_t)id, g_hInst, nullptr);
    SendMessage(hw, WM_SETFONT, (WPARAM)DlgFont(), TRUE);
    SendMessage(hw, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0);
    return hw;
}

static HWND DlgButton(HWND dlg, const char* t, int x, int y, int w, int h, int id)
{
    HWND hw = CreateWindowA("BUTTON", t, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                            x, y, w, h, dlg, (HMENU)(intptr_t)id, g_hInst, nullptr);
    SendMessage(hw, WM_SETFONT, (WPARAM)DlgFont(), TRUE);
    return hw;
}

static LRESULT CALLBACK SettingsDlgProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_COMMAND: {
        WORD id = LOWORD(wp);
        if (id == IDC_SD_EXPORT_BROWSE) {
            BROWSEINFOA bi{}; bi.hwndOwner = dlg;
            bi.lpszTitle = "Choose export Maps directory";
            bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
            LPITEMIDLIST pidl = SHBrowseForFolderA(&bi);
            if (pidl) {
                char buf[MAX_PATH] = "";
                SHGetPathFromIDListA(pidl, buf);
                CoTaskMemFree(pidl);
                if (buf[0]) SetWindowTextA(GetDlgItem(dlg, IDC_SD_EXPORT_EDIT), buf);
            }
        }
        else if (id == IDC_SD_OK) {
            char b[MAX_PATH];
            // Export dir
            GetWindowTextA(GetDlgItem(dlg, IDC_SD_EXPORT_EDIT), b, MAX_PATH);
            g_ExportDir = b;
            // Player scale
            GetWindowTextA(GetDlgItem(dlg, IDC_SD_PLAYER_SCALE), b, 64);
            float ps = (float)atof(b);
            if (ps > 1e-5f && ps < 100.f) g_PlayerScale = ps;
            if (g_hPlayerScaleEdit) { char bb[32]; sprintf_s(bb, "%.4f", g_PlayerScale); SetWindowTextA(g_hPlayerScaleEdit, bb); }
            // Water level
            GetWindowTextA(GetDlgItem(dlg, IDC_SD_WATER_LEVEL), b, 64);
            g_WaterLevel = (float)atof(b);
            // Toggles
            g_AutosaveEnabled = (SendMessage(GetDlgItem(dlg, IDC_SD_AUTOSAVE), BM_GETCHECK, 0, 0) == BST_CHECKED);
            g_Tessellation    = (SendMessage(GetDlgItem(dlg, IDC_SD_TESS),     BM_GETCHECK, 0, 0) == BST_CHECKED);
            g_Wireframe       = (SendMessage(GetDlgItem(dlg, IDC_SD_WIRE),     BM_GETCHECK, 0, 0) == BST_CHECKED);
            if (g_hAutosaveChk) SendMessage(g_hAutosaveChk, BM_SETCHECK, g_AutosaveEnabled ? BST_CHECKED : BST_UNCHECKED, 0);
            if (g_hTessChk)     SendMessage(g_hTessChk, BM_SETCHECK, g_Tessellation ? BST_CHECKED : BST_UNCHECKED, 0);
            if (g_hWireChk)     SendMessage(g_hWireChk, BM_SETCHECK, g_Wireframe ? BST_CHECKED : BST_UNCHECKED, 0);
            // Layer tiles
            for (int i = 0; i < kMaxLayers; ++i) {
                GetWindowTextA(GetDlgItem(dlg, IDC_SD_TILE0 + i), b, 32);
                g_LayerTile[i] = std::clamp((float)atof(b), 0.5f, 1024.f);
            }
            if (g_hTexTileEdit) { char bb[16]; sprintf_s(bb, "%g", g_LayerTile[g_ActiveLayer]); SetWindowTextA(g_hTexTileEdit, bb); }
            SaveSettings();
            InvalidateRect(g_hCanvas, nullptr, FALSE);
            DestroyWindow(dlg);
            SetStatus("Settings saved");
        }
        else if (id == IDC_SD_CANCEL) {
            DestroyWindow(dlg);
        }
        return 0;
    }
    case WM_CLOSE:
        DestroyWindow(dlg);
        return 0;
    case WM_DESTROY:
        g_hSettingsDlg = nullptr;
        EnableWindow(g_hMain, TRUE);
        SetForegroundWindow(g_hMain);
        return 0;
    }
    return DefWindowProcA(dlg, msg, wp, lp);
}

static void ShowSettingsDialog()
{
    if (g_hSettingsDlg) { SetForegroundWindow(g_hSettingsDlg); return; }

    static bool regOnce = false;
    if (!regOnce) {
        WNDCLASSA wc{}; wc.lpfnWndProc = SettingsDlgProc; wc.hInstance = g_hInst;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = "HomecSettingsDlg";
        RegisterClassA(&wc);
        regOnce = true;
    }

    const int dlgW = 420, dlgH = 440;
    RECT rc; GetWindowRect(g_hMain, &rc);
    int px = (rc.left + rc.right) / 2 - dlgW / 2;
    int py = (rc.top + rc.bottom) / 2 - dlgH / 2;

    g_hSettingsDlg = CreateWindowExA(WS_EX_DLGMODALFRAME, "HomecSettingsDlg", "Settings",
        WS_POPUP | WS_CAPTION | WS_SYSMENU, px, py, dlgW, dlgH,
        g_hMain, nullptr, g_hInst, nullptr);
    if (!g_hSettingsDlg) return;

    EnableWindow(g_hMain, FALSE); // modal

    int x = 14, y = 14, lw = 100, ew = 200, line = 28;
    char b[MAX_PATH];

    // Export directory
    DlgLabel(g_hSettingsDlg, "Export Directory:", x, y + 2, lw, 18);
    DlgEdit(g_hSettingsDlg, g_ExportDir.c_str(), x + lw, y, ew, 22, IDC_SD_EXPORT_EDIT);
    DlgButton(g_hSettingsDlg, "Browse", x + lw + ew + 6, y, 60, 22, IDC_SD_EXPORT_BROWSE);
    y += line + 4;

    // Player scale
    DlgLabel(g_hSettingsDlg, "Player Scale:", x, y + 2, lw, 18);
    sprintf_s(b, "%.4f", g_PlayerScale);
    DlgEdit(g_hSettingsDlg, b, x + lw, y, 80, 22, IDC_SD_PLAYER_SCALE);
    DlgLabel(g_hSettingsDlg, "(~1.75m = 0.01)", x + lw + 86, y + 2, 120, 18);
    y += line + 4;

    // Water level
    DlgLabel(g_hSettingsDlg, "Water Level Y:", x, y + 2, lw, 18);
    sprintf_s(b, "%.3f", g_WaterLevel);
    DlgEdit(g_hSettingsDlg, b, x + lw, y, 80, 22, IDC_SD_WATER_LEVEL);
    DlgLabel(g_hSettingsDlg, "(terrain Y below = water)", x + lw + 86, y + 2, 180, 18);
    y += line + 4;

    // Toggles
    DlgCheck(g_hSettingsDlg, "Autosave every 60s", x, y, 250, 22, IDC_SD_AUTOSAVE, g_AutosaveEnabled);
    y += line;
    DlgCheck(g_hSettingsDlg, "Tessellation LOD", x, y, 250, 22, IDC_SD_TESS, g_Tessellation);
    y += line;
    DlgCheck(g_hSettingsDlg, "Wireframe", x, y, 250, 22, IDC_SD_WIRE, g_Wireframe);
    y += line + 8;

    // Layer info
    DlgLabel(g_hSettingsDlg, "Paint Layers:", x, y, 200, 18); y += 20;
    for (int i = 0; i < kMaxLayers; ++i) {
        sprintf_s(b, "Layer %d:", i);
        DlgLabel(g_hSettingsDlg, b, x, y + 2, 55, 18);
        std::string lbl = g_LayerFile[i].empty() ? "<empty>" : g_LayerFile[i];
        DlgLabel(g_hSettingsDlg, lbl.c_str(), x + 58, y + 2, 150, 18);
        DlgLabel(g_hSettingsDlg, "Tile:", x + 215, y + 2, 30, 18);
        sprintf_s(b, "%g", g_LayerTile[i]);
        DlgEdit(g_hSettingsDlg, b, x + 248, y, 55, 22, IDC_SD_TILE0 + i);
        y += line;
    }
    y += 12;

    // OK / Cancel
    DlgButton(g_hSettingsDlg, "OK", dlgW / 2 - 110, y, 90, 28, IDC_SD_OK);
    DlgButton(g_hSettingsDlg, "Cancel", dlgW / 2 + 10, y, 90, 28, IDC_SD_CANCEL);

    ShowWindow(g_hSettingsDlg, SW_SHOW);
    UpdateWindow(g_hSettingsDlg);
}

static void BuildPanel()
{
    g_UIFont = CreateFontA(-11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, VARIABLE_PITCH, "Segoe UI");

    int x = 10, y = 6, w = 240, line = 21;

    // ---- Settings (top so it's always visible) ----
    MakeButton("Settings...", x, y, 230, 22, ID_SET_OPEN);
    y += 26;

    // ---- Map ----
    MakeGroup("Map", 5, y, 260, 248); int gy = y + 16;
    MakeText("Name", x, gy, 50, 16); g_hMapName = MakeEdit("untitled", x + 52, gy, w - 52, 20, ID_MAP_NAME); gy += line;
    MakeText("Saved", x, gy, 50, 16);
    g_hMapList = MakeCombo(x + 52, gy, w - 52, 200, ID_MAP_LIST); gy += line;

    MakeText("World", x, gy, 50, 16);
    g_hMapPreset = MakeCombo(x + 52, gy, w - 52, 200, ID_MAP_PRESET);
    SendMessageA(g_hMapPreset, CB_ADDSTRING, 0, (LPARAM)"-- World Size Preset --");
    SendMessageA(g_hMapPreset, CB_ADDSTRING, 0, (LPARAM)"256 x 256  m  (small)");
    SendMessageA(g_hMapPreset, CB_ADDSTRING, 0, (LPARAM)"512 x 512  m  (medium)");
    SendMessageA(g_hMapPreset, CB_ADDSTRING, 0, (LPARAM)"1024 x 1024 m  (large)");
    SendMessageA(g_hMapPreset, CB_ADDSTRING, 0, (LPARAM)"2048 x 2048 m  (huge)");
    SendMessageA(g_hMapPreset, CB_ADDSTRING, 0, (LPARAM)"4096 x 4096 m  (large island)");
    SendMessageA(g_hMapPreset, CB_SETCURSEL, 0, 0);
    gy += line;

    // Heightmap resolution (vertex grid). Decoupled from world size so the user
    // can keep a tight cell size on big maps and avoid the blocky raise look.
    MakeText("Res", x, gy, 50, 16);
    g_hMapResPreset = MakeCombo(x + 52, gy, w - 52, 200, ID_MAP_RES_PRESET);
    SendMessageA(g_hMapResPreset, CB_ADDSTRING, 0, (LPARAM)"513 x 513   (1/4 km cell @ 2km)");
    SendMessageA(g_hMapResPreset, CB_ADDSTRING, 0, (LPARAM)"1025 x 1025 (~2 m cell @ 2km)");
    SendMessageA(g_hMapResPreset, CB_ADDSTRING, 0, (LPARAM)"2049 x 2049 (~1 m cell @ 2km)");
    SendMessageA(g_hMapResPreset, CB_ADDSTRING, 0, (LPARAM)"4097 x 4097 (~0.5 m cell @ 2km)");
    SendMessageA(g_hMapResPreset, CB_SETCURSEL, g_MapResSel, 0);
    gy += line;

    MakeText("W",  x, gy + 2, 20, 16);
    g_hMapWSlider = MakeSlider(x + 20, gy, 130, 20, ID_MAP_W_SLIDER, 64, 4096, 256);
    g_hMapWEdit   = MakeEdit("256", x + 155, gy, 55, 20, ID_MAP_W_EDIT); gy += line - 2;

    MakeText("H", x, gy + 2, 20, 16);
    g_hMapHSlider = MakeSlider(x + 20, gy, 130, 20, ID_MAP_H_SLIDER, 64, 4096, 256);
    g_hMapHEdit   = MakeEdit("256", x + 155, gy, 55, 20, ID_MAP_H_EDIT); gy += line;

    g_hMapCellInfo = MakeText("Cell -- m", x, gy, w, 16); gy += line - 4;

    g_hBtnNew = MakeButton("Create", x, gy, 73, 22, ID_MAP_NEW);
    MakeButton("Save", x +  78, gy, 73, 22, ID_MAP_SAVE);
    MakeButton("Load", x + 156, gy, 74, 22, ID_MAP_LOAD);
    gy += 26;
    MakeButton("Random Survival Island", x, gy, 230, 22, ID_MAP_RANDOM_ISLAND);

    UpdateCellSizeInfo();

    y += 256;

    // ---- Brush ----
    MakeGroup("Brush", 5, y, 260, 548); gy = y + 16;

    // Active-tool label (kept in sync via RefreshToolOptionsUI()).
    g_hActiveToolLabel = MakeText("Active: Raise", x, gy, 230, 18); gy += 20;
    {
        // Bold-ish look using the default font (no extra HFONT to manage).
        // The label is already prominent because it sits at the top of the
        // group; refreshed text lets the user see tool changes immediately.
    }

    MakeButton("Raise [Q]",    x,       gy, 110, 22, ID_BRUSH_RAISE);
    MakeButton("Lower [W]",    x + 120, gy, 110, 22, ID_BRUSH_LOWER); gy += 25;
    MakeButton("Smooth [E]",   x,       gy, 110, 22, ID_BRUSH_SMOOTH);
    MakeButton("Lake [R]",     x + 120, gy, 110, 22, ID_BRUSH_LAKE); gy += 25;
    MakeButton("Mountain [T]", x,       gy, 110, 22, ID_BRUSH_MOUNTAIN);
    MakeButton("River [Y]",    x + 120, gy, 110, 22, ID_BRUSH_RIVER); gy += 25;
    MakeButton("Road [U]",     x,       gy, 110, 22, ID_BRUSH_ROAD);
    MakeButton("Plateau [P]",  x + 120, gy, 110, 22, ID_BRUSH_PLATEAU); gy += 25;
    MakeButton("Lift Plateau [L]", x,   gy, 230, 22, ID_BRUSH_PLATEAU_LIFT); gy += 26;
    MakeButton("Flatten [F]",  x,       gy, 110, 22, ID_BRUSH_FLATTEN);
    MakeButton("Noise [N]",    x + 120, gy, 110, 22, ID_BRUSH_NOISE); gy += 26;

    MakeText("Shape", x, gy + 2, 50, 16);
    g_hShapeCombo = MakeCombo(x + 52, gy, 168, 200, ID_BRUSH_SHAPE_COMBO);
    SendMessageA(g_hShapeCombo, CB_ADDSTRING, 0, (LPARAM)"Circle");
    SendMessageA(g_hShapeCombo, CB_ADDSTRING, 0, (LPARAM)"Square");
    SendMessageA(g_hShapeCombo, CB_ADDSTRING, 0, (LPARAM)"Diamond");
    SendMessageA(g_hShapeCombo, CB_ADDSTRING, 0, (LPARAM)"Ellipse");
    SendMessageA(g_hShapeCombo, CB_ADDSTRING, 0, (LPARAM)"Trapezoid");
    SendMessageA(g_hShapeCombo, CB_SETCURSEL, (WPARAM)g_BrushShape, 0);
    gy += 24;

    MakeText("Size",     x, gy + 2, 50, 16);
    g_hBrushSizeSlider = MakeSlider(x + 52, gy, 120, 20, ID_BRUSH_SIZE_SLIDER, 1, 128, g_BrushSize);
    g_hBrushSizeEdit   = MakeEdit("24", x + 177, gy, 53, 20, ID_BRUSH_SIZE_EDIT); gy += line;

    MakeText("Strength", x, gy + 2, 50, 16);
    g_hBrushStrSlider  = MakeSlider(x + 52, gy, 120, 20, ID_BRUSH_STRENGTH_SLIDER, 1, 100, (int)(g_BrushStrength * 100));
    g_hBrushStrEdit    = MakeEdit("0.60", x + 177, gy, 53, 20, ID_BRUSH_STRENGTH_EDIT); gy += line;

    MakeText("Target",   x, gy + 2, 50, 16);
    g_hBrushTgtSlider  = MakeSlider(x + 52, gy, 120, 20, ID_BRUSH_TARGET_SLIDER, -100, 100, 0);
    g_hBrushTgtEdit    = MakeEdit("0.0", x + 177, gy, 53, 20, ID_BRUSH_TARGET_EDIT); gy += line;

    MakeButton("Pick Target (ALT+Click)", x, gy, 230, 22, ID_BRUSH_PICK_TARGET); gy += 26;

    // ---- Tool Options (4 reusable rows, contents bound by RefreshToolOptionsUI) ----
    MakeText("Tool Options", x, gy, 120, 16); gy += 18;
    const int kOptIDs[4] = { ID_BRUSH_OPT_EDIT_A, ID_BRUSH_OPT_EDIT_B, ID_BRUSH_OPT_EDIT_C, ID_BRUSH_OPT_EDIT_D };
    for (int i = 0; i < 4; ++i) {
        g_hOptLabel[i] = MakeText("",   x,        gy + 2, 80, 16);
        g_hOptEdit[i]  = MakeEdit("0",  x + 84,   gy,    146, 20, kOptIDs[i]);
        gy += line;
    }

    // Brush groupbox is 548 tall (declared above). y MUST advance by at least
    // that much (+ a small gap) or the next group starts INSIDE the Brush box,
    // causing every group below to overlap with Brush's bottom half. This was
    // the real cause of the "iç içe girme" -- nothing to do with scroll/paint.
    y += 306;

    // ---- View ----
    MakeGroup("View", 5, y, 260, 244); gy = y + 16;
    g_hWireChk    = MakeCheck("Wireframe (F2)",        x, gy, 230, 20, ID_TOOL_WIRE, false); gy += 22;
    g_hMinimapChk = MakeCheck("Show Minimap",          x, gy, 230, 20, ID_TOOL_SHOW_MINIMAP, true); gy += 22;
    g_hTessChk    = MakeCheck("Tessellation LOD (F3)", x, gy, 230, 20, ID_TOOL_TESS, true); gy += 22;
    MakeCheck("Chunk Grid Overlay",                    x, gy, 230, 20, ID_TOOL_CHUNK_GRID, false); gy += 22;
    MakeText("Scale", x, gy + 2, 38, 16);
    {
        char b[32]; sprintf_s(b, "%.4f", g_PlayerScale);
        g_hPlayerScaleEdit = MakeEdit(b, x + 42, gy, 60, 20, ID_TOOL_PLAYER_SCALE_EDIT);
    }
    MakeText("(~1.75m=0.01)", x + 108, gy + 2, 110, 16); gy += 24;
    MakeButton("Reset Camera", x, gy, 111, 22, ID_TOOL_RESET_CAM);
    MakeButton("Fill With Grass", x + 119, gy, 111, 22, ID_TOOL_FILL_GRASS); gy += 25;
    MakeButton("Smooth All x4",      x,       gy, 111, 22, ID_TOOL_SMOOTH_ALL);
    MakeButton("Debug Height (F4)",  x + 119, gy, 111, 22, ID_TOOL_DEBUG_HEIGHT); gy += 25;
    MakeButton("Debug Slope (F5)",   x,       gy, 230, 22, ID_TOOL_DEBUG_SLOPE);

    y += 250;

    // ---- Terrain Texture (folder dropdown) ----
    MakeGroup("Terrain Texture", 5, y, 260, 124); gy = y + 16;
    MakeText("File", x, gy + 2, 26, 16);
    g_hTexCombo = MakeCombo(x + 28, gy, 148, 200, ID_TOOL_TEX_COMBO);
    MakeButton("Refresh", x + 182, gy, 58, 20, ID_TOOL_TEX_REFRESH);
    gy += line + 2;
    MakeText("Slot", x, gy + 2, 26, 16);
    g_hTexSlotCombo = MakeCombo(x + 28, gy, 110, 200, ID_TOOL_TEX_SLOT_COMBO);
    SendMessageA(g_hTexSlotCombo, CB_ADDSTRING, 0, (LPARAM)"0: <empty>");
    SendMessageA(g_hTexSlotCombo, CB_ADDSTRING, 0, (LPARAM)"1: <empty>");
    SendMessageA(g_hTexSlotCombo, CB_ADDSTRING, 0, (LPARAM)"2: <empty>");
    SendMessageA(g_hTexSlotCombo, CB_ADDSTRING, 0, (LPARAM)"3: <empty>");
    SendMessageA(g_hTexSlotCombo, CB_SETCURSEL, 0, 0);
    MakeButton("Assign", x + 144, gy, 50, 20, ID_TOOL_TEX_ASSIGN);
    MakeText("Tile:", x + 200, gy + 2, 28, 16);
    g_hTexTileEdit = MakeEdit("32", x + 228, gy, 32, 20, ID_TOOL_TEX_TILE_EDIT);
    gy += line + 2;
    MakeText("1. Pick file  2. Slot  3. Assign  4. Paint [G]", x, gy, 240, 16);

    y += 130;

    // ---- Actions ----
    MakeGroup("Actions", 5, y, 260, 66); gy = y + 16;
    MakeButton("Undo (Ctrl+Z)", x, gy, 111, 22, ID_ACT_UNDO);
    g_hAutosaveChk = MakeCheck("Autosave 60s", x + 119, gy, 111, 22, ID_ACT_AUTOSAVE_TOGGLE, true);

    y += 72;

    // ---- Export ----
    MakeGroup("Export", 5, y, 260, 110); gy = y + 16;
    MakeButton("R16 Heightmap",        x,       gy, 111, 22, ID_MAP_EXPORT_R16);
    MakeButton("Map Folder",           x + 119, gy, 111, 22, ID_MAP_EXPORT_PACK); gy += 25;
    MakeButton("Normals (.nrm)",       x,       gy, 111, 22, ID_MAP_EXPORT_NRM);
    MakeButton("Slope (.r8)",          x + 119, gy, 111, 22, ID_MAP_EXPORT_SLOPE); gy += 25;
    MakeButton("Load Splat (read-only)", x,     gy, 230, 22, ID_MAP_LOAD_SPLAT);

    y += 116;
    g_PanelContentH = y + 8; // total height of all panel content

    // Force every BS_GROUPBOX to the BOTTOM of the sibling z-order. Groupboxes
    // are created before their inner controls, but newly-created HWNDs go to the
    // TOP of the z-order, so a groupbox can end up painting over the buttons /
    // edits / sliders it visually wraps (especially during scroll repaints).
    // WS_CLIPSIBLINGS only protects siblings ABOVE the painter -- so we must
    // push the groupbox below its children explicitly.
    for (auto& c : g_PanelChildren) {
        if (!c.hw) continue;
        char cls[16] = {};
        GetClassNameA(c.hw, cls, 15);
        if (_stricmp(cls, "BUTTON") != 0) continue;
        LONG_PTR st = GetWindowLongPtrA(c.hw, GWL_STYLE);
        if ((st & BS_TYPEMASK) == BS_GROUPBOX) {
            SetWindowPos(c.hw, HWND_BOTTOM, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
    }

    UpdatePanelScrollInfo();
    UpdatePanelLayout();
}

// =====================================================================================
//  Canvas WndProc
// =====================================================================================
// Note: extern decl for ImGui_ImplWin32_WndProcHandler lives near the top of
// this file (alongside g_ImGuiReady). Every ImGui call below MUST be guarded
// by g_ImGuiReady because Win32 dispatches WM_NCCREATE/WM_CREATE/WM_SIZE
// synchronously from CreateWindow, well before InitImGui() runs.

static LRESULT CALLBACK CanvasProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (g_ImGuiReady && ImGui::GetCurrentContext()) {
        if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp))
            return true;

        ImGuiIO& io = ImGui::GetIO();
        if (io.WantCaptureMouse && (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST)) {
            return DefWindowProcA(hwnd, msg, wp, lp);
        }
        if (io.WantCaptureKeyboard && (msg >= WM_KEYFIRST && msg <= WM_KEYLAST)) {
            return DefWindowProcA(hwnd, msg, wp, lp);
        }
    }

    switch (msg) {
    case WM_SIZE: {
        g_CanvasW = LOWORD(lp); g_CanvasH = HIWORD(lp);
        g_GR.OnResize(g_CanvasW, g_CanvasH);
        return 0;
    }
    case WM_LBUTTONDOWN: {
        SetCapture(hwnd); SetFocus(g_hMain);
        g_LMouse = true;
        g_LastMouse = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        g_LastApplyValid = false; // start of a new brush stroke
        g_StrokePreview.clear();
        StrokeBoundsReset();
        if (RayPickTerrain(g_LastMouse.x, g_LastMouse.y, g_PickX, g_PickY)) {
            g_PickValid = true;
            // Set Spawn mode: capture position, snap to terrain surface, exit mode.
            if (g_SetSpawnMode) {
                g_SpawnSX      = (int)std::round(g_PickX);
                g_SpawnSZ      = (int)std::round(g_PickY);
                auto& m        = g_Gen.GetCurrentMap();
                g_SpawnSX      = std::clamp(g_SpawnSX, 0, m.Width  - 1);
                g_SpawnSZ      = std::clamp(g_SpawnSZ, 0, m.Height - 1);
                g_SpawnGroundY = m.Heightmap[(size_t)g_SpawnSZ * m.Width + g_SpawnSX];
                g_HasSpawnPoint = true;
                g_SetSpawnMode  = false;
                char st[128]; sprintf_s(st, "Spawn set at sample (%d, %d)  Y=%.2f", g_SpawnSX, g_SpawnSZ, g_SpawnGroundY);
                SetStatus(st);
                InvalidateRect(hwnd, nullptr, FALSE);
                if (GetCapture() == hwnd) ReleaseCapture();
                g_LMouse = false;
                return 0;
            }
            if (GetKeyState(VK_MENU) & 0x8000) {
                // ALT+click: pick target height
                auto& m = g_Gen.GetCurrentMap();
                g_BrushTarget = m.Sample((int)g_PickX, (int)g_PickY);
                char b[32]; sprintf_s(b, "%.2f", g_BrushTarget);


                SetStatus("Picked target height");
            } else {
                PushUndo();
                ApplyBrushAt(g_PickX, g_PickY);
            }
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_LBUTTONUP:   g_LMouse = false; g_LastApplyValid = false; g_StrokePreview.clear(); FinishStrokeAutoSmooth(); if (GetCapture() == hwnd) ReleaseCapture(); return 0;
    case WM_RBUTTONDOWN: SetCapture(hwnd); g_RMouse = true; g_LastMouse = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) }; return 0;
    case WM_RBUTTONUP:   g_RMouse = false; if (GetCapture() == hwnd) ReleaseCapture(); return 0;
    case WM_MBUTTONDOWN: SetCapture(hwnd); g_MMouse = true; g_LastMouse = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) }; return 0;
    case WM_MBUTTONUP:   g_MMouse = false; if (GetCapture() == hwnd) ReleaseCapture(); return 0;

    case WM_MOUSEMOVE: {
        POINT p{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        int dx = p.x - g_LastMouse.x, dy = p.y - g_LastMouse.y;
        g_LastMouse = p;
        bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        // Pan: middle mouse, or Shift+RMB (alt for 2-button mice).
        bool panning = g_MMouse || (g_RMouse && shift);
        if (panning) {
            // Screen-relative pan in the ground plane. Scale with distance so
            // pan feels constant regardless of zoom.
            float speed = g_Cam.Distance * 0.0018f;
            float cy = std::cos(g_Cam.Yaw), sy2 = std::sin(g_Cam.Yaw);
            // Camera right (XZ) and forward (XZ) in world space.
            float rx = -sy2, rz =  cy;
            float fx =  cy,  fz =  sy2;
            g_Cam.Target.x -= (dx * rx + dy * fx) * speed;
            g_Cam.Target.z -= (dx * rz + dy * fz) * speed;
        } else if (g_RMouse) {
            g_Cam.Yaw   += dx * 0.005f;
            g_Cam.Pitch -= dy * 0.005f;
            g_Cam.Pitch = std::clamp(g_Cam.Pitch, 0.05f, XM_PIDIV2 - 0.05f);
        }
        if (RayPickTerrain(p.x, p.y, g_PickX, g_PickY)) {
            g_PickValid = true;
            if (g_LMouse && !(GetKeyState(VK_MENU) & 0x8000)) ApplyBrushAt(g_PickX, g_PickY);
        } else {
            g_PickValid = false;
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_MOUSEWHEEL: {
        int delta = GET_WHEEL_DELTA_WPARAM(wp);
        bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        float zoomStep = ctrl ? 0.97f : 0.9f; // Ctrl+wheel = fine zoom
        float invStep  = ctrl ? 1.03f : 1.1f;
        g_Cam.Distance *= (delta > 0) ? zoomStep : invStep;
        g_Cam.Distance = std::clamp(g_Cam.Distance, 5.f, 6000.f);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps; BeginPaint(hwnd, &ps);

        if (g_ImGuiReady && ImGui::GetCurrentContext()) {
            ImGui_ImplDX11_NewFrame();
            ImGui_ImplWin32_NewFrame();
            ImGui::NewFrame();

            extern void DrawEditorUI();
            DrawEditorUI();

            ImGui::Render();
            g_GR.Render(ImGui::GetDrawData());

            // Drain any actions the UI deferred because they would have pumped
            // the message loop (and re-entered ImGui::NewFrame) if called
            // inline from their button handlers. Safe here: the frame is
            // already submitted.
            extern void RunDeferredEditorActions();
            RunDeferredEditorActions();
        } else {
            // Backend not up yet (early WM_PAINT during window creation).
            g_GR.Render(nullptr);
        }

        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

// =====================================================================================
//  Main WndProc
// =====================================================================================
static void OnHScroll(HWND hCtrl)
{
    int pos = (int)SendMessage(hCtrl, TBM_GETPOS, 0, 0);
    char b[32];
    if (hCtrl == g_hMapWSlider)        { sprintf_s(b, "%d", pos); SetWindowTextA(g_hMapWEdit, b); g_SizeChosen = true; UpdateNewButton(); UpdateCellSizeInfo(); }
    else if (hCtrl == g_hMapHSlider)   { sprintf_s(b, "%d", pos); SetWindowTextA(g_hMapHEdit, b); g_SizeChosen = true; UpdateNewButton(); UpdateCellSizeInfo(); }
    else if (hCtrl == g_hBrushSizeSlider) {
        g_BrushSize = pos; sprintf_s(b, "%d", pos); SetWindowTextA(g_hBrushSizeEdit, b);
    }
    else if (hCtrl == g_hBrushStrSlider) {
        g_BrushStrength = pos / 100.f; sprintf_s(b, "%.2f", g_BrushStrength); SetWindowTextA(g_hBrushStrEdit, b);
    }
    else if (hCtrl == g_hBrushTgtSlider) {

    }
}

static void HandleKey(WPARAM vk)
{
    switch (vk) {
    case 'Q': SetActiveBrush(BrushKind::Raise,    "Brush: Raise"); break;
    case 'W': SetActiveBrush(BrushKind::Lower,    "Brush: Lower"); break;
    case 'E': SetActiveBrush(BrushKind::Smooth,   "Brush: Smooth"); break;
    case 'R': SetActiveBrush(BrushKind::Lake,     "Brush: Lake"); break;
    case 'T': SetActiveBrush(BrushKind::Mountain, "Brush: Mountain"); break;
    case 'Y': SetActiveBrush(BrushKind::River,    "Brush: River"); break;
    case 'U': SetActiveBrush(BrushKind::Road,     "Brush: Road"); break;
    case 'P': SetActiveBrush(BrushKind::Plateau,    "Brush: Plateau (flatten to Target Y in current shape)"); break;
    case 'L': SetActiveBrush(BrushKind::PlateauLift, "Brush: Lift Plateau (cap shape to current peak + Target offset)"); break;
    case 'F': SetActiveBrush(BrushKind::Flatten,  "Brush: Flatten (blend toward Target Y)"); break;
    case 'N': SetActiveBrush(BrushKind::Noise,    "Brush: Noise (fbm displacement)"); break;
    case VK_F2: g_Wireframe = !g_Wireframe;
                SendMessage(g_hWireChk, BM_SETCHECK, g_Wireframe ? BST_CHECKED : BST_UNCHECKED, 0);
                InvalidateRect(g_hCanvas, nullptr, FALSE); break;
    case VK_F3: g_Tessellation = !g_Tessellation;
                SendMessage(g_hTessChk, BM_SETCHECK, g_Tessellation ? BST_CHECKED : BST_UNCHECKED, 0);
                InvalidateRect(g_hCanvas, nullptr, FALSE); break;
    case VK_F4:
        g_DebugMode = (g_DebugMode == 1) ? 0 : 1;
        SetStatus(g_DebugMode == 1 ? "Debug: height bands" : "Debug: off");
        InvalidateRect(g_hCanvas, nullptr, FALSE); break;
    case VK_F5:
        g_DebugMode = (g_DebugMode == 2) ? 0 : 2;
        SetStatus(g_DebugMode == 2 ? "Debug: slope shading" : "Debug: off");
        InvalidateRect(g_hCanvas, nullptr, FALSE); break;
    case 'Z':   if (GetKeyState(VK_CONTROL) & 0x8000) DoUndo(); break;
    }
}

static LRESULT CALLBACK MainProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (g_ImGuiReady && ImGui::GetCurrentContext()) {
        if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp))
            return true;
    }

    switch (msg) {
    case WM_SIZE: {
        int W = LOWORD(lp), H = HIWORD(lp);
        const int statusH = 22;
        if (g_hCanvas) MoveWindow(g_hCanvas, 0, 0, W, H - statusH, TRUE);
        if (g_hStatus) SendMessage(g_hStatus, WM_SIZE, 0, 0);
        return 0;
    }
    case WM_MOUSEWHEEL: {
        // WM_MOUSEWHEEL goes to the focused window, not the one under the cursor.
        // If the cursor is over the panel area, redirect to the panel so it can scroll.
        POINT pt;
        GetCursorPos(&pt);
        ScreenToClient(hwnd, &pt);
        const int panelW = 275;
        if (g_hPanel && pt.x >= 0 && pt.x < panelW)
            SendMessage(g_hPanel, WM_MOUSEWHEEL, wp, lp);
        return 0;
    }
    case WM_TIMER: {
        if (wp == IDT_FRAME) {
            TickCamera();
            InvalidateRect(g_hCanvas, nullptr, FALSE);
        } else if (wp == IDT_AUTOSAVE) {
            if (g_AutosaveEnabled && g_Gen.HasMap() && g_Gen.HasUnsavedChanges()) {
                g_Gen.SaveMap(true);
                SetStatus("Autosaved");
            }
        }
        return 0;
    }
    case WM_KEYDOWN: {
        if (g_ImGuiReady && ImGui::GetCurrentContext() &&
            ImGui::GetIO().WantCaptureKeyboard) return 0;
        HandleKey(wp); return 0;
    }

    case WM_HSCROLL: OnHScroll((HWND)lp); return 0;

    case WM_COMMAND: {
        WORD code = HIWORD(wp);
        WORD id   = LOWORD(wp);

        // Edits commit on focus loss
        if (code == EN_KILLFOCUS) {
            char b[64]; GetWindowTextA((HWND)lp, b, 64);
            if (id == ID_MAP_W_EDIT)        { int v = std::clamp(atoi(b), 64, 4096); SendMessage(g_hMapWSlider, TBM_SETPOS, TRUE, v); sprintf_s(b, "%d", v); SetWindowTextA(g_hMapWEdit, b); g_SizeChosen = true; UpdateNewButton(); UpdateCellSizeInfo(); }
            else if (id == ID_MAP_H_EDIT)   { int v = std::clamp(atoi(b), 64, 4096); SendMessage(g_hMapHSlider, TBM_SETPOS, TRUE, v); sprintf_s(b, "%d", v); SetWindowTextA(g_hMapHEdit, b); g_SizeChosen = true; UpdateNewButton(); UpdateCellSizeInfo(); }
            else if (id == ID_BRUSH_SIZE_EDIT)     { int v = std::clamp(atoi(b), 1, 128); g_BrushSize = v; SendMessage(g_hBrushSizeSlider, TBM_SETPOS, TRUE, v); SaveSettings(); }
            else if (id == ID_BRUSH_STRENGTH_EDIT) { float v = std::clamp((float)atof(b), 0.f, 1.f); g_BrushStrength = v; SendMessage(g_hBrushStrSlider, TBM_SETPOS, TRUE, (int)(v * 100)); SaveSettings(); }
            else if (id == ID_BRUSH_TARGET_EDIT)   { float v = std::clamp((float)atof(b), -10.f, 10.f); g_BrushTarget = v; SendMessage(g_hBrushTgtSlider, TBM_SETPOS, TRUE, (int)(v * 10)); }
            else if (id == ID_BRUSH_OPT_EDIT_A || id == ID_BRUSH_OPT_EDIT_B ||
                     id == ID_BRUSH_OPT_EDIT_C || id == ID_BRUSH_OPT_EDIT_D)
            {
                int idx = (id == ID_BRUSH_OPT_EDIT_A) ? 0 :
                          (id == ID_BRUSH_OPT_EDIT_B) ? 1 :
                          (id == ID_BRUSH_OPT_EDIT_C) ? 2 : 3;
                if (g_OptBindings[idx].Value) {
                    float v = std::clamp((float)atof(b), g_OptBindings[idx].Lo, g_OptBindings[idx].Hi);
                    *g_OptBindings[idx].Value = v;
                    char bb[32]; sprintf_s(bb, g_OptBindings[idx].Format, v);
                    SetWindowTextA(g_hOptEdit[idx], bb);
                }
            }
            else if (id == ID_TOOL_PLAYER_SCALE_EDIT) {
                float v = (float)atof(b);
                if (v > 0.00001f && v < 100.f) g_PlayerScale = v;
                char bb[32]; sprintf_s(bb, "%.4f", g_PlayerScale); SetWindowTextA(g_hPlayerScaleEdit, bb);
                SaveSettings();
            }
            else if (id == ID_TOOL_TEX_TILE_EDIT) {
                float v = std::clamp((float)atof(b), 0.5f, 1024.f);
                int slot = std::clamp(g_ActiveLayer, 0, kMaxLayers - 1);
                g_LayerTile[slot] = v;
                char bb[16]; sprintf_s(bb, "%g", v); SetWindowTextA(g_hTexTileEdit, bb);
            }
            return 0;
        }

        // Only handle button clicks below; ignore EN_SETFOCUS etc to avoid stealing focus
        if (code != BN_CLICKED && code != CBN_SELCHANGE) return 0;

        // Collapsible group header toggles.
        if (code == BN_CLICKED &&
            id >= ID_GROUP_TOGGLE_BASE &&
            id <  ID_GROUP_TOGGLE_BASE + (int)g_PanelGroups.size())
        {
            int gIdx = id - ID_GROUP_TOGGLE_BASE;
            g_PanelGroups[gIdx].expanded = !g_PanelGroups[gIdx].expanded;
            //RelayoutGroups();
            return 0;
        }

        switch (id) {
        case ID_MAP_NEW: {
            if (g_Gen.HasMap()) {
                DoUnloadMap();
            } else if (g_SizeChosen) {
                int W = (int)SendMessage(g_hMapWSlider, TBM_GETPOS, 0, 0);
                int H = (int)SendMessage(g_hMapHSlider, TBM_GETPOS, 0, 0);
                DoNewMap(W, H);
            } else {
                SetStatus("Choose Width/Height (or a Preset) before creating");
            }
        } break;
        case ID_MAP_PRESET: {
            if (code != CBN_SELCHANGE) break;
            int sel = (int)SendMessage(g_hMapPreset, CB_GETCURSEL, 0, 0);
            int sizes[] = { 0, 256, 512, 1024, 2048, 4096 };
            if (sel > 0 && sel < (int)(sizeof(sizes)/sizeof(sizes[0]))) {
                int s = sizes[sel];
                SendMessage(g_hMapWSlider, TBM_SETPOS, TRUE, s);
                SendMessage(g_hMapHSlider, TBM_SETPOS, TRUE, s);
                char b[16]; sprintf_s(b, "%d", s);
                SetWindowTextA(g_hMapWEdit, b);
                SetWindowTextA(g_hMapHEdit, b);
                g_SizeChosen = true;
                UpdateNewButton();
                UpdateCellSizeInfo();
                SetStatus("Size selected - click Create Map");
            } else {
                g_SizeChosen = false;
                UpdateNewButton();
            }
        } break;
        case ID_MAP_RES_PRESET: {
            if (code != CBN_SELCHANGE) break;
            int sel = (int)SendMessage(g_hMapResPreset, CB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < kMapResOptionCount) {
                g_MapResSel = sel;
                UpdateCellSizeInfo();
            }
        } break;
        case ID_MAP_RANDOM_ISLAND: {
            int W = 2048;
            int H = 2048;
            if (g_Gen.HasMap()) {
                auto& m = g_Gen.GetCurrentMap();
                W = std::clamp((int)std::round(m.Width * m.CellSize), 64, 4096);
                H = std::clamp((int)std::round(m.Height * m.CellSize), 64, 4096);
            } else if (g_SizeChosen) {
                W = (int)SendMessage(g_hMapWSlider, TBM_GETPOS, 0, 0);
                H = (int)SendMessage(g_hMapHSlider, TBM_GETPOS, 0, 0);
            } else {
                SendMessage(g_hMapWSlider, TBM_SETPOS, TRUE, W);
                SendMessage(g_hMapHSlider, TBM_SETPOS, TRUE, H);
                char b[16]; sprintf_s(b, "%d", W);
                SetWindowTextA(g_hMapWEdit, b);
                SetWindowTextA(g_hMapHEdit, b);
                g_SizeChosen = true;
                UpdateCellSizeInfo();
            }
            DoNewSurvivalIslandMap(W, H, IslandMakeSeedFromTick(), 0);
        } break;
        case ID_MAP_SAVE:        DoSaveMap(); break;
        case ID_MAP_LOAD:        DoLoadSelected(); break;
        case ID_MAP_LIST:        if (code == CBN_SELCHANGE) DoLoadSelected(); break;
        case ID_MAP_EXPORT_R16:  ExportR16(); break;
        case ID_MAP_EXPORT_PACK: ExportMapPack(); break;
        case ID_MAP_EXPORT_NRM:  ExportNormalsNRM(); break;
        case ID_MAP_EXPORT_SLOPE: ExportSlopeR8File(); break;
        case ID_MAP_LOAD_SPLAT:  DoLoadSplatDialog(); break;

        case ID_BRUSH_RAISE:    SetActiveBrush(BrushKind::Raise,    "Brush: Raise"); break;
        case ID_BRUSH_LOWER:    SetActiveBrush(BrushKind::Lower,    "Brush: Lower"); break;
        case ID_BRUSH_SMOOTH:   SetActiveBrush(BrushKind::Smooth,   "Brush: Smooth"); break;
        case ID_BRUSH_LAKE:     SetActiveBrush(BrushKind::Lake,     "Brush: Lake"); break;
        case ID_BRUSH_MOUNTAIN: SetActiveBrush(BrushKind::Mountain, "Brush: Mountain"); break;
        case ID_BRUSH_RIVER:    SetActiveBrush(BrushKind::River,    "Brush: River"); break;
        case ID_BRUSH_ROAD:     SetActiveBrush(BrushKind::Road,     "Brush: Road"); break;
        case ID_BRUSH_GRASS:        /* removed: texture painting moved into engine /paint */ break;
        case ID_BRUSH_GRASS_ERASE:  /* removed: texture painting moved into engine /paint */ break;
        case ID_BRUSH_PLATEAU:      SetActiveBrush(BrushKind::Plateau,     "Brush: Plateau (flatten to Target Y in current shape)"); break;
        case ID_BRUSH_PLATEAU_LIFT: SetActiveBrush(BrushKind::PlateauLift, "Brush: Lift Plateau (cap shape to current peak + Target offset)"); break;
        case ID_BRUSH_FLATTEN:      SetActiveBrush(BrushKind::Flatten, "Brush: Flatten (blend toward Target Y)"); break;
        case ID_BRUSH_NOISE:        SetActiveBrush(BrushKind::Noise,   "Brush: Noise (fbm displacement)"); break;
        case ID_BRUSH_SHAPE_COMBO:
            if (code == CBN_SELCHANGE) {
                int sel = (int)SendMessageA(g_hShapeCombo, CB_GETCURSEL, 0, 0);
                g_BrushShape = (BrushShape)std::clamp(sel, 0, 4);
                static const char* names[] = { "Circle", "Square", "Diamond", "Ellipse", "Trapezoid" };
                char st[64]; sprintf_s(st, "Brush shape: %s", names[(int)g_BrushShape]);
                SetStatus(st);
            }
            break;
        case ID_BRUSH_PICK_TARGET:
            SetStatus("ALT+Click on terrain to pick target height"); break;

        case ID_TOOL_WIRE:
            g_Wireframe = (SendMessage(g_hWireChk, BM_GETCHECK, 0, 0) == BST_CHECKED);
            InvalidateRect(g_hCanvas, nullptr, FALSE); break;
        case ID_TOOL_SHOW_MINIMAP:
            g_ShowMinimap = (SendMessage(g_hMinimapChk, BM_GETCHECK, 0, 0) == BST_CHECKED);
            break;
        case ID_TOOL_TESS:
            g_Tessellation = (SendMessage(g_hTessChk, BM_GETCHECK, 0, 0) == BST_CHECKED);
            InvalidateRect(g_hCanvas, nullptr, FALSE);
            break;
        case ID_TOOL_CHUNK_GRID: {
            HWND src = (HWND)lp;
            g_ChunkGrid = (SendMessage(src, BM_GETCHECK, 0, 0) == BST_CHECKED);
            SetStatus(g_ChunkGrid ? "Chunk grid: on" : "Chunk grid: off");
            InvalidateRect(g_hCanvas, nullptr, FALSE);
            break;
        }
        case ID_TOOL_SMOOTH_ALL:    DoSmoothAll(); break;
        case ID_TOOL_DEBUG_HEIGHT:
            g_DebugMode = (g_DebugMode == 1) ? 0 : 1;
            SetStatus(g_DebugMode == 1 ? "Debug: height bands" : "Debug: off");
            InvalidateRect(g_hCanvas, nullptr, FALSE); break;
        case ID_TOOL_DEBUG_SLOPE:
            g_DebugMode = (g_DebugMode == 2) ? 0 : 2;
            SetStatus(g_DebugMode == 2 ? "Debug: slope shading" : "Debug: off");
            InvalidateRect(g_hCanvas, nullptr, FALSE); break;
        case ID_TOOL_PLAYER_SCALE_EDIT:
            // value committed on focus loss in the EN_KILLFOCUS branch above
            break;
        case ID_TOOL_TEX_COMBO:
            if (code == CBN_SELCHANGE) {
                int sel = (int)SendMessageA(g_hTexCombo, CB_GETCURSEL, 0, 0);
                if (sel <= 0) {
                    g_SelectedTexName.clear();
                    SetStatus("Texture: none (height bands)");
                } else {
                    char buf[260]{}; SendMessageA(g_hTexCombo, CB_GETLBTEXT, sel, (LPARAM)buf);
                    g_SelectedTexName = buf;
                    SetStatus(("Texture: " + g_SelectedTexName).c_str());
                }
            }
            break;
        case ID_TOOL_TEX_REFRESH:
            ScanTextures();
            SetStatus("Texture list refreshed");
            break;
        case ID_TOOL_TEX_SLOT_COMBO:
            if (code == CBN_SELCHANGE) {
                int sel = (int)SendMessageA(g_hTexSlotCombo, CB_GETCURSEL, 0, 0);
                g_ActiveLayer = std::clamp(sel, 0, kMaxLayers - 1);
                // Reflect this slot's tile in the edit field.
                char b[16]; sprintf_s(b, "%g", g_LayerTile[g_ActiveLayer]);
                if (g_hTexTileEdit) SetWindowTextA(g_hTexTileEdit, b);
                char st[96]; sprintf_s(st, "Active layer: %d (%s)", g_ActiveLayer,
                    g_LayerHasTex[g_ActiveLayer] ? g_LayerFile[g_ActiveLayer].c_str() : "<empty>");
                SetStatus(st);
            }
            break;
        case ID_TOOL_TEX_ASSIGN: {
            extern void DoAssignLayer(int activeLayer, const std::string& selectedTexName);
            DoAssignLayer(g_ActiveLayer, g_SelectedTexName);
        } break;
        case ID_TOOL_RESET_CAM: ResetCamera(); break;

        case ID_TOOL_FILL_GRASS: {
            extern void DoFillGrass();
            DoFillGrass();
        } break;

        case ID_ACT_UNDO: DoUndo(); break;
        case ID_ACT_AUTOSAVE_TOGGLE:
            g_AutosaveEnabled = (SendMessage(g_hAutosaveChk, BM_GETCHECK, 0, 0) == BST_CHECKED);
            SaveSettings();
            break;
        case ID_SET_OPEN: ShowSettingsDialog(); break;
        }
        return 0;
    }
    case WM_DESTROY: SaveSettings(); PostQuitMessage(0); return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

// =====================================================================================
//  Panel subclass: forward WM_COMMAND / WM_HSCROLL / WM_VSCROLL / WM_NOTIFY to main
//  (STATIC's default WndProc swallows these, so buttons & sliders would do nothing)
// =====================================================================================
static WNDPROC g_PanelOldProc = nullptr;

// Content-window WndProc. The content HWND owns every UI control, so child
// notifications (WM_COMMAND/WM_HSCROLL/WM_NOTIFY) come HERE first -- forward
// them up to the main window where the existing handlers live. Mouse wheel
// goes back to g_hPanel so it can scroll. Background fill matches the panel.
static LRESULT CALLBACK PanelContentProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_ERASEBKGND) {
        HDC hdc = (HDC)w;
        RECT rc; GetClientRect(h, &rc);
        FillRect(hdc, &rc, (HBRUSH)(COLOR_BTNFACE + 1));
        return 1;
    }
    if (m == WM_MOUSEWHEEL) {
        return SendMessage(g_hPanel, WM_MOUSEWHEEL, w, l);
    }
    if (m == WM_COMMAND || m == WM_HSCROLL || m == WM_VSCROLL || m == WM_NOTIFY) {
        return SendMessage(g_hMain, m, w, l);
    }
    return DefWindowProcA(h, m, w, l);
}

// Scroll panel content. We CANNOT use ScrollWindowEx(SW_SCROLLCHILDREN) here:
// that API only moves children whose rect intersects the scroll rectangle
// (the parent's client area). Our content is much taller than the viewport,
// so any child whose rect lies fully below the viewport would NOT get moved
// by the OS, get "stuck" at its original Y, and overlap with everything that
// scrolled up around it -- exactly the iÃ§ iÃ§e-girme bug the user is seeing.
//
// Instead, reposition every child explicitly via UpdatePanelLayout, which uses
// each child's stored absolute (scroll=0) coordinate minus the new scroll
// offset. This handles every child uniformly regardless of viewport position.
static void DoScrollPanel(int newScroll)
{
    if (!g_hPanel) return;

    RECT cr;
    GetClientRect(g_hPanel, &cr);

    const int panelH = cr.bottom - cr.top;
    const int maxScroll = std::max(0, g_PanelContentH - panelH);

    newScroll = std::clamp(newScroll, 0, maxScroll);

    if (newScroll == g_PanelScrollY)
        return;

    g_PanelScrollY = newScroll;
    UpdatePanelLayout();
}

// Refresh the scrollbar range/page after a resize or initial setup.
static void UpdatePanelScrollInfo()
{
    if (!g_hPanel) return;

    RECT cr;
    GetClientRect(g_hPanel, &cr);

    const int pageH = std::max<int>(1, (int)(cr.bottom - cr.top));
    const int contentH = std::max(pageH, g_PanelContentH);

    SCROLLINFO si{};
    si.cbSize = sizeof(si);
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = 0;
    si.nMax = contentH - 1;
    si.nPage = (UINT)pageH;
    si.nPos = g_PanelScrollY;

    SetScrollInfo(g_hPanel, SB_VERT, &si, TRUE);
}

static LRESULT CALLBACK PanelProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    // The panel HWND uses the built-in STATIC class, whose default WndProc does NOT
    // paint a background. Combined with WS_CLIPCHILDREN that left "ghost" pixels of
    // previously-positioned labels/buttons after a wheel scroll - the area uncovered
    // by moving a child stayed unpainted, so old text appeared to overlap new
    // controls. Erase explicitly with the standard 3D face brush so the panel
    // background is cleared every paint cycle.
    if (m == WM_ERASEBKGND) {
        HDC hdc = (HDC)w;
        RECT rc; GetClientRect(h, &rc);
        FillRect(hdc, &rc, (HBRUSH)(COLOR_BTNFACE + 1));
        return 1;
    }
    // Panel resize: update scrollbar range, re-clamp scroll, and reflow children so
    // labels never end up below the new viewport with stale positions.
    if (m == WM_SIZE) {
        RECT cr; GetClientRect(h, &cr);
        int maxScroll = (g_PanelContentH - cr.bottom > 0) ? (g_PanelContentH - cr.bottom) : 0;
        if (g_PanelScrollY > maxScroll) g_PanelScrollY = maxScroll;
        if (g_PanelScrollY < 0)         g_PanelScrollY = 0;
        UpdatePanelScrollInfo();
        UpdatePanelLayout();
        return 0;
    }
    // Mouse wheel: scroll panel content
    if (m == WM_MOUSEWHEEL) {
        int delta = GET_WHEEL_DELTA_WPARAM(w);
        DoScrollPanel(g_PanelScrollY - delta / 2);
        return 0;
    }
    // Panel's own vertical scrollbar (lParam == 0 means no child control)
    if (m == WM_VSCROLL && l == 0) {
        RECT cr; GetClientRect(h, &cr);
        int panelH = cr.bottom;
        int newScroll = g_PanelScrollY;
        switch (LOWORD(w)) {
        case SB_LINEUP:        newScroll -= 20;      break;
        case SB_LINEDOWN:      newScroll += 20;      break;
        case SB_PAGEUP:        newScroll -= panelH;  break;
        case SB_PAGEDOWN:      newScroll += panelH;  break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION: {
            SCROLLINFO si{ sizeof(si), SIF_TRACKPOS };
            GetScrollInfo(h, SB_VERT, &si);
            newScroll = si.nTrackPos;
            break;
        }
        }
        DoScrollPanel(newScroll);
        return 0;
    }
    if (m == WM_COMMAND || m == WM_HSCROLL || m == WM_VSCROLL || m == WM_NOTIFY)
        return SendMessage(g_hMain, m, w, l);
    return CallWindowProcA(g_PanelOldProc, h, m, w, l);
}

void DoAssignLayer(int activeLayer, const std::string& selectedTexName)
{
    if (selectedTexName.empty()) { SetStatus("Pick a file in 'File' first"); return; }
    if (g_SplatLocked) { SetStatus("Splat locked: external splatmap loaded (read-only)."); return; }
    std::string fullPath = g_TextureDir + "\\" + selectedTexName;
    int slot = std::clamp(activeLayer, 0, kMaxLayers - 1);

    if (g_LayerHasTex[slot] && g_LayerFile[slot] != selectedTexName && !g_GrassMask.empty()) {
        const size_t sliceBytes = (size_t)g_GrassW * g_GrassH * 4;
        int sBlock = slot / 4, sChan = slot % 4;
        size_t pixels = (size_t)g_GrassW * g_GrassH;
        uint8_t* srcBase = g_GrassMask.data() + sBlock * sliceBytes + sChan;
        bool hasPaint = false;
        for (size_t i = 0; i < pixels; ++i) {
            if (srcBase[i * 4] != 0) { hasPaint = true; break; }
        }
        if (hasPaint) {
            int dst = -1;
            for (int s = 0; s < kMaxLayers; ++s) {
                if (s == slot) continue;
                if (!g_LayerHasTex[s]) { dst = s; break; }
            }
            if (dst < 0) {
                SetStatus("All 10 slots in use. Free a slot before reassigning a painted one.");
                return;
            }
            g_GR.LayerTex[dst] = g_GR.LayerTex[slot];
            g_GR.LayerSRV[dst] = g_GR.LayerSRV[slot];
            g_LayerCpu[dst]    = std::move(g_LayerCpu[slot]);
            g_LayerCpuW[dst]   = g_LayerCpuW[slot];
            g_LayerCpuH[dst]   = g_LayerCpuH[slot];
            g_LayerHasTex[dst] = true;
            g_LayerFile[dst]   = g_LayerFile[slot];
            g_LayerTile[dst]   = g_LayerTile[slot];

            g_GR.LayerTex[slot].Reset();
            g_GR.LayerSRV[slot] = g_GR.DummyWhiteSRV;
            g_LayerCpu[slot].clear();
            g_LayerCpuW[slot] = g_LayerCpuH[slot] = 0;
            g_LayerHasTex[slot] = false;
            g_LayerFile[slot].clear();

            int dBlock = dst / 4, dChan = dst % 4;
            uint8_t* dstBase = g_GrassMask.data() + dBlock * sliceBytes + dChan;
            for (size_t i = 0; i < pixels; ++i) {
                dstBase[i * 4] = srcBase[i * 4];
                srcBase[i * 4] = 0;
            }
            GrassDirtyAdd(0, 0, g_GrassW, g_GrassH);
            g_GR.UploadFullSplat();

            std::string dlabel = std::to_string(dst) + ": " + g_LayerFile[dst];
            SendMessageA(g_hTexSlotCombo, CB_DELETESTRING, dst, 0);
            SendMessageA(g_hTexSlotCombo, CB_INSERTSTRING, dst, (LPARAM)dlabel.c_str());
        }
    }

    extern bool LoadLayerTextureBGRA8(const std::string& path, int slot);
    if (LoadLayerTextureBGRA8(fullPath, slot)) {
        g_LayerFile[slot] = selectedTexName;
        std::string label = std::to_string(slot) + ": " + selectedTexName;
        SendMessageA(g_hTexSlotCombo, CB_DELETESTRING, slot, 0);
        SendMessageA(g_hTexSlotCombo, CB_INSERTSTRING, slot, (LPARAM)label.c_str());
        SendMessageA(g_hTexSlotCombo, CB_SETCURSEL, slot, 0);
        char st[160]; sprintf_s(st, "Assigned '%s' to layer %d. Press G to paint.", selectedTexName.c_str(), slot);
        SetStatus(st);
    } else {
        SetStatus(("Failed to load texture: " + selectedTexName).c_str());
    }
}

void DoFillGrass()
{
    if (!g_Gen.HasMap()) { SetStatus("Create a map first."); return; }
    if (g_SplatLocked) { SetStatus("Splat locked: external splatmap loaded (read-only)."); return; }
    auto& m = g_Gen.GetCurrentMapMutable();
    int W = m.Width, H = m.Height;
    if (g_GrassW != W || g_GrassH != H || (int)g_GrassMask.size() != W * H * kSplatCount * 4) {
        g_GrassMask.assign((size_t)W * H * kSplatCount * 4, 0);
        g_GrassW = W; g_GrassH = H;
    }

    int grassSlot = 0;
    std::string grassFile;
    for (auto& n : g_TexNames) {
        std::string low = n;
        for (auto& c : low) c = (char)std::tolower((unsigned char)c);
        if (low.find("grass") != std::string::npos) { grassFile = n; break; }
    }

    if (!grassFile.empty()) {
        int targetSlot = 0;
        for (int s = 0; s < kMaxLayers; ++s)
            if (g_LayerFile[s] == grassFile) { targetSlot = s; break; }
        std::string fullPath = g_TextureDir + "\\" + grassFile;
        if (g_LayerFile[targetSlot] != grassFile) {
            extern bool LoadLayerTextureBGRA8(const std::string& path, int slot);
            if (LoadLayerTextureBGRA8(fullPath, targetSlot)) {
                g_LayerFile[targetSlot] = grassFile;
                std::string label = std::to_string(targetSlot) + ": " + grassFile;
                if (g_hTexSlotCombo) {
                    SendMessageA(g_hTexSlotCombo, CB_DELETESTRING, targetSlot, 0);
                    SendMessageA(g_hTexSlotCombo, CB_INSERTSTRING, targetSlot, (LPARAM)label.c_str());
                    SendMessageA(g_hTexSlotCombo, CB_SETCURSEL, targetSlot, 0);
                }
            }
        }
        grassSlot = targetSlot;
    }

    std::fill(g_GrassMask.begin(), g_GrassMask.end(), (uint8_t)0);
    const size_t sliceBytes = (size_t)W * H * 4;
    int gsBlock = grassSlot / 4, gsChan = grassSlot % 4;
    for (int i = 0; i < W * H; ++i) {
        g_GrassMask[gsBlock * sliceBytes + (size_t)i * 4 + gsChan] = 255;
    }
    GrassDirtyAdd(0, 0, W, H);
    g_GR.UploadFullSplat();
    InvalidateRect(g_hCanvas, nullptr, FALSE);

    if (grassFile.empty())
        SetStatus("Filled with grass (no grass texture found - using fallback green).");
    else {
        char st[160]; sprintf_s(st, "Filled ground with grass texture '%s' on layer %d.", grassFile.c_str(), grassSlot);
        SetStatus(st);
    }
}

#include "DrawEditorUI.inl"

// =====================================================================================
//  ImGui init / shutdown helpers
// =====================================================================================
// Both gated by g_ImGuiReady so every WndProc / paint path can safely no-op
// when called before init or after shutdown (CreateWindow dispatches messages
// synchronously, so guards are required).
static bool InitImGui()
{
    if (g_ImGuiReady) return true;
    IMGUI_CHECKVERSION();
    ImGuiContext* ctx = ImGui::CreateContext();
    if (!ctx) return false;
    ImGui::SetCurrentContext(ctx);
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
#ifdef ImGuiConfigFlags_DockingEnable
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
#endif
    ImGui::StyleColorsDark();
    if (!ImGui_ImplWin32_Init(g_hMain)) return false;
    if (!ImGui_ImplDX11_Init(g_GR.Dev.Get(), g_GR.Ctx.Get())) return false;
    g_ImGuiReady = true;
    return true;
}

static void ShutdownImGui()
{
    if (!g_ImGuiReady) return;
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    g_ImGuiReady = false;
}

// =====================================================================================
//  WinMain
// =====================================================================================
int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int)
{
    g_hInst = hInst;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_BAR_CLASSES | ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);

    // Register classes
    WNDCLASSA wc{}; wc.lpfnWndProc = MainProc; wc.hInstance = hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = "HomecMain";
    RegisterClassA(&wc);

    WNDCLASSA wcc{}; wcc.lpfnWndProc = CanvasProc; wcc.hInstance = hInst;
    wcc.hCursor = LoadCursor(nullptr, IDC_CROSS);
    wcc.hbrBackground = nullptr;
    wcc.style = CS_HREDRAW | CS_VREDRAW | CS_OWNDC;
    wcc.lpszClassName = "HomecCanvas";
    RegisterClassA(&wcc);

    WNDCLASSA wpc{}; wpc.lpfnWndProc = PanelContentProc; wpc.hInstance = hInst;
    wpc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wpc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wpc.lpszClassName = "HomecPanelContent";
    RegisterClassA(&wpc);

    // Borderless fullscreen on the primary monitor.
    HMONITOR hMon = MonitorFromPoint(POINT{0,0}, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{}; mi.cbSize = sizeof(mi);
    int winX = CW_USEDEFAULT, winY = CW_USEDEFAULT, winW = 1400, winH = 900;
    if (GetMonitorInfoA(hMon, &mi)) {
        winX = mi.rcMonitor.left;
        winY = mi.rcMonitor.top;
        winW = mi.rcMonitor.right  - mi.rcMonitor.left;
        winH = mi.rcMonitor.bottom - mi.rcMonitor.top;
    }
    g_hMain = CreateWindowExA(0, "HomecMain", "Homec Terrain Editor (GPU)",
        WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, winX, winY, winW, winH,
        nullptr, nullptr, hInst, nullptr);
    if (!g_hMain) return 1;

    g_hCanvas = CreateWindowA("HomecCanvas", "", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
        0, 0, 800, 800, g_hMain, (HMENU)(intptr_t)ID_CANVAS, hInst, nullptr);

    g_hStatus = CreateWindowA(STATUSCLASSNAMEA, "", WS_CHILD | WS_VISIBLE,
        0, 0, 0, 0, g_hMain, (HMENU)(intptr_t)998, hInst, nullptr);

    // Locate Textures folder
    g_TextureDir = FindTextureDir();
    ScanTextures();

    // Load persistent settings (export dir, brush defaults, etc.)
    g_SettingsPath = SettingsFilePath();
    LoadSettings();

    if (!g_GR.Init(g_hCanvas)) {
        MessageBoxA(g_hMain, "Failed to initialize D3D11.", "Error", MB_ICONERROR);
        return 2;
    }

    if (!InitImGui()) {
        MessageBoxA(g_hMain, "Failed to initialize ImGui.", "Error", MB_ICONERROR);
        return 3;
    }

    // Generator init - DO NOT auto-create. User must pick size + Create.
    g_MapsDir = DefaultMapsDir();
    g_Gen.Initialize(g_MapsDir, 32);
    // RefreshMapListUI();
    // LockSizeControls(false);
    // UpdateNewButton();
    SetStatus("Pick a Preset (or set Width/Height) and click Create Map");

    SetTimer(g_hMain, IDT_FRAME, 16, nullptr);          // ~60 FPS camera tick + redraw
    SetTimer(g_hMain, IDT_AUTOSAVE, 60 * 1000, nullptr);

    ShowWindow(g_hMain, SW_SHOW);
    UpdateWindow(g_hMain);
    // Force layout now that all children exist (initial WM_SIZE fired before BuildPanel).
    {
        RECT rc; GetClientRect(g_hMain, &rc);
        SendMessage(g_hMain, WM_SIZE, 0, MAKELPARAM(rc.right, rc.bottom));
    }

    MSG msg;
    while (GetMessageA(&msg, nullptr, 0, 0)) {
        if ((msg.message == WM_KEYDOWN) && msg.hwnd != nullptr) {
            // Forward keys to main proc no matter what is focused
            SendMessage(g_hMain, WM_KEYDOWN, msg.wParam, msg.lParam);
        }
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    ShutdownImGui();
    return (int)msg.wParam;
}

// Container-window scroll: the single g_hPanelContent HWND holds every panel
// control. Scrolling is just moving that one window up/down -- the OS moves
// all of its children atomically as a single bitblt, so per-child paint
// races are mathematically impossible. No DeferWindowPos loop, no
// pre-Invalidate dance, no z-order surprises.
//
// SWP_NOCOPYBITS: ask Windows to NOT bitblt the old pixels to the new
// position. Bitblt + child controls (BUTTON/STATIC/EDIT) sometimes leaves
// half-drawn glyphs or stale text where the OS thought it could just copy
// pixels. By forcing a full invalidate-then-paint cycle the artifact area
// is repainted from scratch through every child's own WndProc.
void UpdatePanelLayout()
{
    if (!g_hPanel || !g_hPanelContent) return;

    RECT cr;
    GetClientRect(g_hPanel, &cr);

    const int viewportW = std::max<int>(1, (int)(cr.right  - cr.left));
    const int viewportH = std::max<int>(1, (int)(cr.bottom - cr.top));
    const int contentH  = std::max(viewportH, g_PanelContentH);
    const int maxScroll = std::max<int>(0, contentH - viewportH);

    g_PanelScrollY = std::clamp(g_PanelScrollY, 0, maxScroll);

    SetWindowPos(g_hPanelContent, nullptr,
                 0, -g_PanelScrollY, viewportW, contentH,
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);

    // Force a clean repaint of the entire scroll viewport: erase the panel
    // background first (so any uncovered strip is wiped to COLOR_BTNFACE),
    // then redraw the content + every child from scratch.
    InvalidateRect(g_hPanel, nullptr, TRUE);
    RedrawWindow(g_hPanelContent, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);

    UpdatePanelScrollInfo();
}

// Walk the registered groups in order and recompute each group's logical Y
// (stored in g_PanelChildren so UpdatePanelLayout still works as-is). Collapsed
// groups occupy only PanelGroup::collapsedH and their content is hidden, so the
// groups below shift up. Called after MakeGroup registration completes and
// whenever the user toggles a header.
void RelayoutGroups()
{
    if (g_PanelGroups.empty()) return;

    // Preserve the original gap between groups (e.g. y += 208 for a 200-tall group => 8px gap).
    constexpr int kGap = 8;

    int curY = g_PanelGroups.front().origY;
    for (auto& g : g_PanelGroups)
    {
        const int useH = g.expanded ? g.expandedH : PanelGroup::collapsedH;

        // Update the group box + toggle entries inside g_PanelChildren.
        for (auto& c : g_PanelChildren)
        {
            if (c.hw == g.box)    { c.oy = curY;     c.oh = useH; }
            if (c.hw == g.toggle) { c.oy = curY - 2; }
        }
        // Update each child of this group.
        for (size_t k = 0; k < g.childIdx.size(); ++k)
        {
            auto& c = g_PanelChildren[g.childIdx[k]];
            c.oy = curY + g.childOffY[k];
            ShowWindow(c.hw, g.expanded ? SW_SHOW : SW_HIDE);
        }
        SetWindowTextA(g.toggle, g.expanded ? "-" : "+");

        curY += useH + kGap;
    }

    g_PanelContentH = curY;

    // Re-clamp scroll if content shrank below current scroll position.
    RECT cr; GetClientRect(g_hPanel, &cr);
    int maxScroll = (g_PanelContentH - cr.bottom > 0) ? (g_PanelContentH - cr.bottom) : 0;
    if (g_PanelScrollY > maxScroll) g_PanelScrollY = maxScroll;

    UpdatePanelScrollInfo();
    UpdatePanelLayout();
}
