#pragma once

#include <DirectXMath.h>

#include <cstdint>
#include <string>
#include <vector>
#include <unordered_set>
#include <functional>

// Static-library module: no DLL boundary, so the API macro is a no-op.
#ifndef HOMEC_TERRAINGEN_API
#define HOMEC_TERRAINGEN_API
#endif

namespace Homec::TerrainGenerator
{
    // ---- Object placement ----------------------------------------------------
    //
    // Stored per-map. Kept as a POD-ish struct on purpose so the data layer is
    // serialization-friendly and can be streamed to/from the MMO server later.
    struct HOMEC_TERRAINGEN_API PlacedObject
    {
        std::string         Type;                 // logical asset id (e.g. "tree_pine_01")
        DirectX::XMFLOAT3   Position { 0, 0, 0 };
        DirectX::XMFLOAT3   Rotation { 0, 0, 0 }; // euler radians
        DirectX::XMFLOAT3   Scale    { 1, 1, 1 };
    };

    // ---- Terrain chunk -------------------------------------------------------
    struct HOMEC_TERRAINGEN_API TerrainChunk
    {
        int X = 0;       // chunk grid coords
        int Y = 0;
        bool Dirty = true;
    };

    // ---- Terrain map data ----------------------------------------------------
    //
    // Pure data container. No GPU resources here so the same struct can live on
    // a headless server.
    struct HOMEC_TERRAINGEN_API TerrainMap
    {
        std::string         Name;            // unique map name (file stem)
        int                 Width  = 256;    // heightmap samples (X)
        int                 Height = 256;    // heightmap samples (Y/Z)
        float               CellSize = 1.0f; // world units per sample
        float               BaseHeight = 0.0f;
        std::vector<float>  Heightmap;       // size = Width * Height (row-major, x-major)

        std::vector<PlacedObject> Objects;

        // Helpers
        inline int  Index(int x, int y) const { return y * Width + x; }
        inline bool InBounds(int x, int y) const
        {
            return x >= 0 && y >= 0 && x < Width && y < Height;
        }
        inline float Sample(int x, int y) const
        {
            return InBounds(x, y) ? Heightmap[Index(x, y)] : BaseHeight;
        }

        // Bilinear height sample in *sample space* (continuous grid coords).
        // Use this whenever a brush, character placement or world-to-grid
        // transform produces fractional grid coordinates - sampling with the
        // nearest vertex on big maps (high CellSize) was a major contributor
        // to the visible "stepped" raise artefact.
        inline float SampleBilinear(float gx, float gy) const
        {
            if (Width <= 0 || Height <= 0 || Heightmap.empty()) return BaseHeight;
            if (gx < 0.f) gx = 0.f; if (gx > (float)(Width  - 1)) gx = (float)(Width  - 1);
            if (gy < 0.f) gy = 0.f; if (gy > (float)(Height - 1)) gy = (float)(Height - 1);
            int x0 = (int)gx, y0 = (int)gy;
            int x1 = (x0 + 1 < Width)  ? x0 + 1 : x0;
            int y1 = (y0 + 1 < Height) ? y0 + 1 : y0;
            float fx = gx - (float)x0, fy = gy - (float)y0;
            float h00 = Heightmap[Index(x0, y0)];
            float h10 = Heightmap[Index(x1, y0)];
            float h01 = Heightmap[Index(x0, y1)];
            float h11 = Heightmap[Index(x1, y1)];
            float h0 = h00 + (h10 - h00) * fx;
            float h1 = h01 + (h11 - h01) * fx;
            return h0 + (h1 - h0) * fy;
        }
    };

    // ---- HomecTerrainGenerator ----------------------------------------------
    //
    // Lightweight in-engine terrain editor + multi-map manager.
    //
    // Responsibilities:
    //   * Owns the currently edited TerrainMap.
    //   * Local edit ops: raise/lower/smooth/flatten + base height.
    //   * Chunk-based dirty tracking for fast partial mesh rebuilds.
    //   * Multi-map IO: scan /Maps/, new/save/load/switch, JSON .map files.
    //   * Object placement stored per-map.
    //
    // Intentionally has no DX11 / UI dependencies so the same logic can be
    // reused by an offline tool, server-side world streamer, or any UI backend
    // (custom UISystem, ImGui, etc).
    class HOMEC_TERRAINGEN_API HomecTerrainGenerator
    {
    public:
        HomecTerrainGenerator();
        ~HomecTerrainGenerator();

        HomecTerrainGenerator(const HomecTerrainGenerator&) = delete;
        HomecTerrainGenerator& operator=(const HomecTerrainGenerator&) = delete;

        // ---- Initialisation -------------------------------------------------

        // mapsDirectory: absolute or relative path to the /Maps/ folder.
        // chunkSize    : samples per chunk side (e.g. 32). Used for dirty rects.
        void Initialize(const std::string& mapsDirectory, int chunkSize = 32);

        const std::string& GetMapsDirectory() const { return m_MapsDirectory; }
        int   GetChunkSize() const { return m_ChunkSize; }

        // ---- Multi-map system -----------------------------------------------

        // Refresh m_AvailableMaps from disk.
        void RefreshMapList();
        const std::vector<std::string>& GetAvailableMaps() const { return m_AvailableMaps; }

        // Create a flat map and make it current (in-memory only, not yet saved).
        void NewMap(const std::string& name,
                    int width = 256, int height = 256,
                    float cellSize = 1.0f, float baseHeight = 0.0f);

        // Save current map. If a file with the same name exists and
        // forceOverwrite is false, returns false and sets HasOverwriteConflict.
        bool SaveMap(bool forceOverwrite = false);

        // Load a map from disk. Unloads the previous one first.
        bool LoadMap(const std::string& name);

        // Convenience: explicit "switch" wrapper, identical semantics to LoadMap
        // but emphasises that previous terrain + objects are released.
        bool SwitchMap(const std::string& name) { return LoadMap(name); }

        // Drop the in-memory map (terrain + objects), keeping config.
        void Unload();

        bool        HasMap() const { return m_HasMap; }
        const TerrainMap& GetCurrentMap() const { return m_Map; }
        TerrainMap& GetCurrentMapMutable()      { return m_Map; }
        const std::string& GetCurrentMapName() const { return m_Map.Name; }

        bool HasUnsavedChanges() const { return m_Dirty; }

        const std::string& GetLastError() const { return m_LastError; }

        // ---- Editing --------------------------------------------------------

        // All edit ops are local (centerX/centerY in sample space) and only
        // touch chunks that intersect the affected rect.
        void RaiseArea  (int cx, int cy, int radius, float strength);
        void LowerArea  (int cx, int cy, int radius, float strength);
        void SmoothArea (int cx, int cy, int radius, float strength);
        void FlattenArea(int cx, int cy, int radius, float targetHeight, float strength);

        // Reset every sample to baseHeight.
        void SetBaseHeight(float baseHeight, bool resetSurface = false);

        // ---- Height safety / clamping --------------------------------------
        //
        // Optional global limits applied to all built-in edit ops and exposed
        // to the higher-level tool layer (TerrainBrushTools). Disabled by
        // default for backwards compatibility; call SetHeightLimits() once on
        // startup to enable. Tools should always call ClampHeightRect() after
        // writing raw heights so a single aggressive stroke can never NaN or
        // spike the map.
        void  SetHeightLimits(float minH, float maxH, bool enabled = true);
        bool  HasHeightLimits() const { return m_HeightLimitsEnabled; }
        float MinHeight()       const { return m_MinHeight; }
        float MaxHeight()       const { return m_MaxHeight; }

        // Clamp/sanitize every sample inside the rect (safe to call after any
        // direct heightmap write). Replaces NaN/Inf with BaseHeight and clamps
        // to [MinHeight, MaxHeight] when limits are enabled.
        void  ClampHeightRect(int x0, int y0, int x1, int y1);

        // ---- Tool-layer integration ----------------------------------------
        //
        // The higher-level TerrainBrushTools layer writes heights directly
        // into the map (for tools whose math doesn't decompose into a single
        // primitive) and then calls these to mark chunks dirty + flag unsaved
        // changes - keeping the chunk-upload + safety contract uniform.
        void  MarkRegionDirty(int x0, int y0, int x1, int y1);
        void  MarkUnsaved() { m_Dirty = true; }

        // ---- Objects --------------------------------------------------------

        void AddObject(const PlacedObject& obj);
        bool RemoveObjectAt(size_t index);
        const std::vector<PlacedObject>& GetObjects() const { return m_Map.Objects; }

        // ---- Chunks ---------------------------------------------------------

        // Returns chunks that have been modified since the last call to
        // ClearDirtyChunks. Renderers should rebuild only these.
        std::vector<TerrainChunk> GetDirtyChunks() const;
        void ClearDirtyChunks();

        // ---- Editor UI state ------------------------------------------------
        //
        // Backend-agnostic state object so the editor panel can be drawn by
        // either the engine's UISystem or an ImGui layer. The host UI just:
        //   1. Reads available maps + current map name.
        //   2. Writes UIState.NameInput / SelectedMapIndex.
        //   3. Calls New/Save/Load on this generator when buttons are pressed.
        //   4. If SaveMap() returns false because of overwrite conflict, shows
        //      a confirm dialog and re-calls SaveMap(true) on confirmation.
        struct EditorUIState
        {
            std::string NameInput;          // user-entered map name
            int         SelectedMapIndex = -1;
            bool        ConfirmOverwrite = false;   // raised by SaveMap on conflict
            std::string StatusMessage;
        };
        EditorUIState& UIState() { return m_UIState; }
        const EditorUIState& UIState() const { return m_UIState; }

        // ---- Hooks ----------------------------------------------------------
        //
        // Called whenever a map is loaded / unloaded so external systems
        // (Scene, RenderComponent, server streamer) can react.
        using MapEventCb = std::function<void(const TerrainMap&)>;
        void SetOnMapLoaded  (MapEventCb cb) { m_OnLoaded   = std::move(cb); }
        void SetOnMapUnloaded(MapEventCb cb) { m_OnUnloaded = std::move(cb); }

    private:
        // Mark every chunk overlapping [x0..x1] x [y0..y1] (sample space) dirty.
        void MarkRectDirty(int x0, int y0, int x1, int y1);
        void MarkChunkDirty(int cx, int cy);
        void MarkAllDirty();

        std::string MapFilePath(const std::string& name) const;
        bool        EnsureMapsDirectory() const;

        // ---- State ----
        std::string m_MapsDirectory;
        int         m_ChunkSize = 32;

        TerrainMap  m_Map;
        bool        m_HasMap = false;
        bool        m_Dirty  = false;     // unsaved changes
        std::string m_LastError;

        // dirty chunk set, keyed by (cy * stride + cx) for cheap hashing
        std::unordered_set<std::uint64_t> m_DirtyChunks;

        std::vector<std::string> m_AvailableMaps;

        EditorUIState m_UIState;

        MapEventCb m_OnLoaded;
        MapEventCb m_OnUnloaded;

        // Optional global height clamp (off by default).
        bool  m_HeightLimitsEnabled = false;
        float m_MinHeight = -1e6f;
        float m_MaxHeight =  1e6f;
    };
}
