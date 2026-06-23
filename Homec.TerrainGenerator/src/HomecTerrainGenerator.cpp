#include "Homec/TerrainGenerator/HomecTerrainGenerator.h"

#include <nlohmann/json.hpp>

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>

using json = nlohmann::json;
using namespace Homec::TerrainGenerator;
namespace fs = std::filesystem;

namespace
{
    constexpr const char* kMapExtension = ".map";

    inline void DbgLog(const std::string& msg)
    {
        OutputDebugStringA(("[HomecTerrainGenerator] " + msg + "\n").c_str());
    }

    inline std::uint64_t ChunkKey(int cx, int cy)
    {
        // Pack two 32-bit signed values into a 64-bit unsigned key.
        const std::uint64_t ux = static_cast<std::uint64_t>(static_cast<std::uint32_t>(cx));
        const std::uint64_t uy = static_cast<std::uint64_t>(static_cast<std::uint32_t>(cy));
        return (uy << 32) | ux;
    }
}

HomecTerrainGenerator::HomecTerrainGenerator()  = default;
HomecTerrainGenerator::~HomecTerrainGenerator() = default;

// ---- Initialisation --------------------------------------------------------

void HomecTerrainGenerator::Initialize(const std::string& mapsDirectory, int chunkSize)
{
    m_MapsDirectory = mapsDirectory;
    m_ChunkSize     = (chunkSize > 0) ? chunkSize : 32;

    EnsureMapsDirectory();
    RefreshMapList();
    DbgLog("Initialized with maps dir = " + m_MapsDirectory);
}

bool HomecTerrainGenerator::EnsureMapsDirectory() const
{
    if (m_MapsDirectory.empty())
        return false;
    try
    {
        if (!fs::exists(m_MapsDirectory))
            fs::create_directories(m_MapsDirectory);
        return true;
    }
    catch (const std::exception& e)
    {
        DbgLog(std::string("Could not create maps dir: ") + e.what());
        return false;
    }
}

std::string HomecTerrainGenerator::MapFilePath(const std::string& name) const
{
    fs::path p = fs::path(m_MapsDirectory) / (name + kMapExtension);
    return p.string();
}

// ---- Multi-map system ------------------------------------------------------

void HomecTerrainGenerator::RefreshMapList()
{
    m_AvailableMaps.clear();
    if (m_MapsDirectory.empty() || !fs::exists(m_MapsDirectory))
        return;

    try
    {
        for (const auto& entry : fs::directory_iterator(m_MapsDirectory))
        {
            if (!entry.is_regular_file()) continue;
            if (entry.path().extension() != kMapExtension) continue;
            m_AvailableMaps.push_back(entry.path().stem().string());
        }
        std::sort(m_AvailableMaps.begin(), m_AvailableMaps.end());
    }
    catch (const std::exception& e)
    {
        DbgLog(std::string("RefreshMapList failed: ") + e.what());
    }
}

void HomecTerrainGenerator::NewMap(const std::string& name,
                                   int width, int height,
                                   float cellSize, float baseHeight)
{
    if (m_HasMap)
        Unload();

    m_Map = {};
    m_Map.Name       = name;
    m_Map.Width      = std::max(2, width);
    m_Map.Height     = std::max(2, height);
    m_Map.CellSize   = (cellSize > 0.0f) ? cellSize : 1.0f;
    m_Map.BaseHeight = baseHeight;
    m_Map.Heightmap.assign(static_cast<size_t>(m_Map.Width) * m_Map.Height, baseHeight);
    m_Map.Objects.clear();

    m_HasMap = true;
    m_Dirty  = true;
    m_LastError.clear();

    MarkAllDirty();

    if (m_OnLoaded) m_OnLoaded(m_Map);
    DbgLog("New map created: " + name);
    if (m_Map.CellSize > 2.0f)
    {
        DbgLog("Warning: Terrain cell size is high (" + std::to_string(m_Map.CellSize) +
               " m). Raise brush may look blocky. Use higher heightmap resolution or enable stronger smoothing.");
    }
}

bool HomecTerrainGenerator::SaveMap(bool forceOverwrite)
{
    if (!m_HasMap)
    {
        m_LastError = "No map loaded.";
        return false;
    }
    if (m_Map.Name.empty())
    {
        m_LastError = "Map name is empty.";
        return false;
    }
    if (!EnsureMapsDirectory())
    {
        m_LastError = "Maps directory unavailable.";
        return false;
    }

    const std::string path = MapFilePath(m_Map.Name);

    if (!forceOverwrite && fs::exists(path))
    {
        m_UIState.ConfirmOverwrite = true;
        m_UIState.StatusMessage    = "File exists. Confirm overwrite.";
        m_LastError                = "Overwrite confirmation required.";
        return false;
    }

    try
    {
        json j;
        j["mapName"]    = m_Map.Name;
        j["width"]      = m_Map.Width;
        j["height"]     = m_Map.Height;
        j["cellSize"]   = m_Map.CellSize;
        j["baseHeight"] = m_Map.BaseHeight;
        j["heightmap"]  = m_Map.Heightmap;

        json arr = json::array();
        for (const auto& o : m_Map.Objects)
        {
            arr.push_back({
                { "type",     o.Type },
                { "position", { o.Position.x, o.Position.y, o.Position.z } },
                { "rotation", { o.Rotation.x, o.Rotation.y, o.Rotation.z } },
                { "scale",    { o.Scale.x,    o.Scale.y,    o.Scale.z    } },
            });
        }
        j["objects"] = std::move(arr);

        std::ofstream f(path);
        if (!f.is_open())
        {
            m_LastError = "Could not open file for writing: " + path;
            return false;
        }
        f << j.dump(2);

        m_Dirty = false;
        m_UIState.ConfirmOverwrite = false;
        m_UIState.StatusMessage    = "Saved: " + m_Map.Name;
        m_LastError.clear();
        RefreshMapList();
        DbgLog("Saved map " + m_Map.Name + " -> " + path);
        return true;
    }
    catch (const std::exception& e)
    {
        m_LastError = std::string("Save failed: ") + e.what();
        DbgLog(m_LastError);
        return false;
    }
}

bool HomecTerrainGenerator::LoadMap(const std::string& name)
{
    if (name.empty())
    {
        m_LastError = "Empty map name.";
        return false;
    }

    const std::string path = MapFilePath(name);
    if (!fs::exists(path))
    {
        m_LastError = "Map file not found: " + path;
        DbgLog(m_LastError);
        return false;
    }

    // Unload previous BEFORE reading new file so memory pressure stays low.
    if (m_HasMap)
        Unload();

    try
    {
        std::ifstream f(path);
        if (!f.is_open())
        {
            m_LastError = "Could not open: " + path;
            return false;
        }
        json j = json::parse(f);

        TerrainMap tm;
        tm.Name       = j.value("mapName",   name);
        tm.Width      = j.value("width",     256);
        tm.Height     = j.value("height",    256);
        tm.CellSize   = j.value("cellSize",  1.0f);
        tm.BaseHeight = j.value("baseHeight", 0.0f);

        const size_t expected = static_cast<size_t>(tm.Width) * tm.Height;
        if (j.contains("heightmap") && j["heightmap"].is_array())
        {
            tm.Heightmap = j["heightmap"].get<std::vector<float>>();
        }
        if (tm.Heightmap.size() != expected)
        {
            // Corrupt or partial file → fall back to flat baseline rather than crash.
            DbgLog("Heightmap size mismatch, padding/truncating to expected size.");
            tm.Heightmap.resize(expected, tm.BaseHeight);
        }

        if (j.contains("objects") && j["objects"].is_array())
        {
            for (const auto& o : j["objects"])
            {
                PlacedObject po;
                po.Type = o.value("type", std::string{});
                if (o.contains("position") && o["position"].is_array() && o["position"].size() == 3)
                {
                    po.Position.x = o["position"][0].get<float>();
                    po.Position.y = o["position"][1].get<float>();
                    po.Position.z = o["position"][2].get<float>();
                }
                if (o.contains("rotation") && o["rotation"].is_array() && o["rotation"].size() == 3)
                {
                    po.Rotation.x = o["rotation"][0].get<float>();
                    po.Rotation.y = o["rotation"][1].get<float>();
                    po.Rotation.z = o["rotation"][2].get<float>();
                }
                if (o.contains("scale") && o["scale"].is_array() && o["scale"].size() == 3)
                {
                    po.Scale.x = o["scale"][0].get<float>();
                    po.Scale.y = o["scale"][1].get<float>();
                    po.Scale.z = o["scale"][2].get<float>();
                }
                tm.Objects.push_back(po);
            }
        }

        m_Map    = std::move(tm);
        m_HasMap = true;
        m_Dirty  = false;
        m_LastError.clear();
        m_UIState.StatusMessage = "Loaded: " + m_Map.Name;
        MarkAllDirty();

        if (m_OnLoaded) m_OnLoaded(m_Map);
        DbgLog("Loaded map " + m_Map.Name + " from " + path);
        if (m_Map.CellSize > 2.0f)
        {
            DbgLog("Warning: Terrain cell size is high (" + std::to_string(m_Map.CellSize) +
                   " m). Raise brush may look blocky. Use higher heightmap resolution or enable stronger smoothing.");
        }
        return true;
    }
    catch (const std::exception& e)
    {
        m_LastError = std::string("Load failed (corrupt file?): ") + e.what();
        DbgLog(m_LastError);
        // Leave generator in a clean state.
        Unload();
        return false;
    }
}

void HomecTerrainGenerator::Unload()
{
    if (!m_HasMap)
        return;

    if (m_OnUnloaded) m_OnUnloaded(m_Map);

    m_Map = {};
    m_HasMap = false;
    m_Dirty  = false;
    m_DirtyChunks.clear();
    DbgLog("Map unloaded.");
}

// ---- Editing ---------------------------------------------------------------

void HomecTerrainGenerator::RaiseArea(int cx, int cy, int radius, float strength)
{
    if (!m_HasMap || radius <= 0) return;
    const int x0 = std::max(0, cx - radius);
    const int y0 = std::max(0, cy - radius);
    const int x1 = std::min(m_Map.Width  - 1, cx + radius);
    const int y1 = std::min(m_Map.Height - 1, cy + radius);
    const float r  = static_cast<float>(radius);
    const float r2 = r * r;

    // Smoothstep falloff (1 at centre, 0 at edge, with zero derivative at both
    // endpoints). Compared with the old parabolic 1 - d²/r² this removes the
    // visible disc-shaped lip at the brush boundary that produced the
    // "blocky / stepped" tops users were seeing on big maps where the brush
    // covers many world-units worth of vertices per dab.
    for (int y = y0; y <= y1; ++y)
    for (int x = x0; x <= x1; ++x)
    {
        const float dx = static_cast<float>(x - cx);
        const float dy = static_cast<float>(y - cy);
        const float d2 = dx * dx + dy * dy;
        if (d2 > r2) continue;
        float t = std::sqrt(d2) / r;            // 0 at centre .. 1 at edge
        if (t > 1.0f) t = 1.0f;
        const float falloff = 1.0f - t * t * (3.0f - 2.0f * t);
        m_Map.Heightmap[m_Map.Index(x, y)] += strength * falloff;
    }

    MarkRectDirty(x0, y0, x1, y1);
    m_Dirty = true;
}

void HomecTerrainGenerator::LowerArea(int cx, int cy, int radius, float strength)
{
    RaiseArea(cx, cy, radius, -strength);
}

void HomecTerrainGenerator::SmoothArea(int cx, int cy, int radius, float strength)
{
    if (!m_HasMap || radius <= 0) return;
    const int x0 = std::max(0, cx - radius);
    const int y0 = std::max(0, cy - radius);
    const int x1 = std::min(m_Map.Width  - 1, cx + radius);
    const int y1 = std::min(m_Map.Height - 1, cy + radius);
    const float r2 = static_cast<float>(radius * radius);
    const float t  = std::clamp(strength, 0.0f, 1.0f);

    // Snapshot the affected window so we average from stable values.
    std::vector<float> src;
    src.reserve((x1 - x0 + 1) * (y1 - y0 + 1));
    for (int y = y0; y <= y1; ++y)
    for (int x = x0; x <= x1; ++x)
        src.push_back(m_Map.Heightmap[m_Map.Index(x, y)]);

    auto srcAt = [&](int x, int y) -> float
    {
        if (x < x0 || y < y0 || x > x1 || y > y1)
            return m_Map.Heightmap[m_Map.Index(
                std::clamp(x, 0, m_Map.Width  - 1),
                std::clamp(y, 0, m_Map.Height - 1))];
        return src[(y - y0) * (x1 - x0 + 1) + (x - x0)];
    };

    for (int y = y0; y <= y1; ++y)
    for (int x = x0; x <= x1; ++x)
    {
        const float dx = static_cast<float>(x - cx);
        const float dy = static_cast<float>(y - cy);
        const float d2 = dx * dx + dy * dy;
        if (d2 > r2) continue;

        // 3x3 box average.
        float sum = 0.0f;
        int   n   = 0;
        for (int oy = -1; oy <= 1; ++oy)
        for (int ox = -1; ox <= 1; ++ox)
        {
            sum += srcAt(x + ox, y + oy);
            ++n;
        }
        const float avg     = sum / n;
        float t01 = std::sqrt(d2) / static_cast<float>(radius);
        if (t01 > 1.0f) t01 = 1.0f;
        const float falloff = 1.0f - t01 * t01 * (3.0f - 2.0f * t01);
        const float w       = t * falloff;

        float& h = m_Map.Heightmap[m_Map.Index(x, y)];
        h = h * (1.0f - w) + avg * w;
    }

    MarkRectDirty(x0, y0, x1, y1);
    m_Dirty = true;
}

void HomecTerrainGenerator::FlattenArea(int cx, int cy, int radius,
                                        float targetHeight, float strength)
{
    if (!m_HasMap || radius <= 0) return;
    const int x0 = std::max(0, cx - radius);
    const int y0 = std::max(0, cy - radius);
    const int x1 = std::min(m_Map.Width  - 1, cx + radius);
    const int y1 = std::min(m_Map.Height - 1, cy + radius);
    const float r2 = static_cast<float>(radius * radius);
    const float t  = std::clamp(strength, 0.0f, 1.0f);

    for (int y = y0; y <= y1; ++y)
    for (int x = x0; x <= x1; ++x)
    {
        const float dx = static_cast<float>(x - cx);
        const float dy = static_cast<float>(y - cy);
        const float d2 = dx * dx + dy * dy;
        if (d2 > r2) continue;
        float t01 = std::sqrt(d2) / static_cast<float>(radius);
        if (t01 > 1.0f) t01 = 1.0f;
        const float w = t * (1.0f - t01 * t01 * (3.0f - 2.0f * t01));
        float& h = m_Map.Heightmap[m_Map.Index(x, y)];
        h = h * (1.0f - w) + targetHeight * w;
    }

    MarkRectDirty(x0, y0, x1, y1);
    m_Dirty = true;
}

void HomecTerrainGenerator::SetBaseHeight(float baseHeight, bool resetSurface)
{
    if (!m_HasMap) return;
    m_Map.BaseHeight = baseHeight;
    if (resetSurface)
    {
        std::fill(m_Map.Heightmap.begin(), m_Map.Heightmap.end(), baseHeight);
        MarkAllDirty();
    }
    m_Dirty = true;
}

// ---- Height limits / sanitisation -----------------------------------------

void HomecTerrainGenerator::SetHeightLimits(float minH, float maxH, bool enabled)
{
    if (minH > maxH) std::swap(minH, maxH);
    m_MinHeight = minH;
    m_MaxHeight = maxH;
    m_HeightLimitsEnabled = enabled;
}

void HomecTerrainGenerator::ClampHeightRect(int x0, int y0, int x1, int y1)
{
    if (!m_HasMap) return;
    x0 = std::max(0, x0);
    y0 = std::max(0, y0);
    x1 = std::min(m_Map.Width  - 1, x1);
    y1 = std::min(m_Map.Height - 1, y1);
    if (x1 < x0 || y1 < y0) return;

    const bool clamp = m_HeightLimitsEnabled;
    const float lo = m_MinHeight, hi = m_MaxHeight, base = m_Map.BaseHeight;

    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x)
        {
            float& h = m_Map.Heightmap[m_Map.Index(x, y)];
            if (!std::isfinite(h)) { h = base; continue; }
            if (clamp) h = std::clamp(h, lo, hi);
        }
}

void HomecTerrainGenerator::MarkRegionDirty(int x0, int y0, int x1, int y1)
{
    if (!m_HasMap) return;
    x0 = std::max(0, x0);
    y0 = std::max(0, y0);
    x1 = std::min(m_Map.Width  - 1, x1);
    y1 = std::min(m_Map.Height - 1, y1);
    if (x1 < x0 || y1 < y0) return;
    MarkRectDirty(x0, y0, x1, y1);
    m_Dirty = true;
}

// ---- Objects ---------------------------------------------------------------

void HomecTerrainGenerator::AddObject(const PlacedObject& obj)
{
    if (!m_HasMap) return;
    m_Map.Objects.push_back(obj);
    m_Dirty = true;
}

bool HomecTerrainGenerator::RemoveObjectAt(size_t index)
{
    if (!m_HasMap || index >= m_Map.Objects.size()) return false;
    m_Map.Objects.erase(m_Map.Objects.begin() + index);
    m_Dirty = true;
    return true;
}

// ---- Chunks ----------------------------------------------------------------

void HomecTerrainGenerator::MarkChunkDirty(int cx, int cy)
{
    m_DirtyChunks.insert(ChunkKey(cx, cy));
}

void HomecTerrainGenerator::MarkRectDirty(int x0, int y0, int x1, int y1)
{
    if (!m_HasMap || m_ChunkSize <= 0) return;
    const int cx0 = x0 / m_ChunkSize;
    const int cy0 = y0 / m_ChunkSize;
    const int cx1 = x1 / m_ChunkSize;
    const int cy1 = y1 / m_ChunkSize;
    for (int cy = cy0; cy <= cy1; ++cy)
        for (int cx = cx0; cx <= cx1; ++cx)
            MarkChunkDirty(cx, cy);
}

void HomecTerrainGenerator::MarkAllDirty()
{
    if (!m_HasMap || m_ChunkSize <= 0) return;
    const int chunksX = (m_Map.Width  + m_ChunkSize - 1) / m_ChunkSize;
    const int chunksY = (m_Map.Height + m_ChunkSize - 1) / m_ChunkSize;
    for (int cy = 0; cy < chunksY; ++cy)
        for (int cx = 0; cx < chunksX; ++cx)
            MarkChunkDirty(cx, cy);
}

std::vector<TerrainChunk> HomecTerrainGenerator::GetDirtyChunks() const
{
    std::vector<TerrainChunk> out;
    out.reserve(m_DirtyChunks.size());
    for (auto key : m_DirtyChunks)
    {
        TerrainChunk c;
        c.X = static_cast<int>(static_cast<std::int32_t>(key & 0xFFFFFFFFu));
        c.Y = static_cast<int>(static_cast<std::int32_t>(key >> 32));
        c.Dirty = true;
        out.push_back(c);
    }
    return out;
}

void HomecTerrainGenerator::ClearDirtyChunks()
{
    m_DirtyChunks.clear();
}
