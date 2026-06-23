#pragma once

#include "Homec/TerrainGenerator/HomecTerrainGenerator.h"

#include <DirectXMath.h>

#include <cstdint>
#include <vector>

// =====================================================================================
//  TerrainBrushTools
// =====================================================================================
//
//  Higher-level, semantically-distinct terrain editing tools that sit on top of
//  HomecTerrainGenerator.
//
//  Why a separate layer:
//   * HomecTerrainGenerator owns map data, IO and the low-level edit primitives
//     (raise / lower / smooth / flatten + dirty tracking). It is intentionally
//     tiny and reusable on a headless server.
//   * Tools like Mountain / Plateau / Road / River / Lake / Noise have a lot of
//     domain logic (noise, falloff curves, channel carving, basin profiles).
//     Putting them on the generator would bloat the data layer and re-mix
//     concerns we just split.
//   * An editor (or, later, an asset cooker) instantiates one HomecTerrainGenerator
//     and calls BrushTools::Apply(generator, params). Each tool has its own
//     deterministic semantics, so two clicks of the same tool always look like
//     "the same thing" - no more Road-acts-like-River regressions.
//
//  This layer:
//   * Has NO DX11 / Win32 / UI dependencies (mirrors HomecTerrainGenerator).
//   * Always honours the brush-shape mask.
//   * Always calls back into the generator for chunk-dirty marking + height
//     clamping, so the editor and any future server-side world cooker stay in
//     sync.
//
// =====================================================================================

namespace Homec::TerrainGenerator
{
    // ---- Tool identity --------------------------------------------------------
    //
    // The single source of truth for "which tool is the user holding". The
    // editor is free to mirror this into its own enum if it wants short
    // labels, but the dispatch in BrushTools::Apply() switches on this.
    enum class TerrainToolType : std::uint8_t
    {
        Raise = 0,
        Lower,
        Smooth,
        Flatten,
        Noise,
        Mountain,
        Plateau,
        LiftPlateau,
        Road,
        River,
        Lake,
        Erode,     // Talus / thermal-erosion: moves material from steep cells
                   // to their lowest neighbour. Naturalises rough sculpts.
        Terrace,   // Quantises height into stepped contours - paddy-field /
                   // mountain-trail look.
        Ridge,     // Carves a linear crest line along the stroke (or a single
                   // dab). Mirror of River but additive.
        Count
    };

    // ---- Brush footprint shape ------------------------------------------------
    enum class TerrainBrushShape : std::uint8_t
    {
        Circle = 0,
        Square,
        Diamond,
        Ellipse,
        Trapezoid,
        Count
    };

    // ---- Radial falloff curve -------------------------------------------------
    //
    // Selects how Raise/Lower (and any other tool that uses RadialFalloff)
    // weight the brush by distance from the centre. Default is Smoothstep,
    // which has zero derivative at both centre and edge, eliminating the
    // visible disc-shaped lip the old parabolic profile produced on big
    // maps with high cell size.
    enum class TerrainFalloffType : std::uint8_t
    {
        Smoothstep = 0, // 1 - smoothstep(d/r)              (default, naturalest)
        Gaussian,       // exp(-k * (d/r)^2)
        Linear,         // 1 - d/r
        Constant        // 1 inside / 0 outside (legacy hard-edge, debug only)
    };

    // ---- Brush parameters -----------------------------------------------------
    //
    // One struct, all tools. Each tool ignores fields it does not care about so
    // the editor can keep a single set of widgets and only enable the relevant
    // ones depending on the active tool.
    struct TerrainBrushParams
    {
        TerrainToolType   Tool      = TerrainToolType::Raise;
        TerrainBrushShape Shape     = TerrainBrushShape::Circle;

        // Footprint / intensity (used by every tool).
        int               Radius    = 30;       // samples
        float             Strength  = 2.0f;     // world units / dab (Raise/Lower)
        float             Falloff   = 0.55f;    // 0..1, 1 = sharp edge, 0 = ultra-soft

        // Radial falloff curve used by Raise/Lower (and other smooth tools).
        TerrainFalloffType FalloffType = TerrainFalloffType::Smoothstep;

        // Per-stroke / per-dab auto-smoothing applied locally to the brush
        // footprint after Raise/Lower so high-frequency 1-pixel spikes never
        // build up. Only the area touched by the brush (plus a small halo) is
        // touched; the rest of the map is untouched.
        bool              AutoSmoothEnabled = true;
        float             SmoothStrength    = 0.20f; // typical 0.15 .. 0.25
        int               SmoothIterations  = 1;     // 1 is normally enough

        // Flatten / Lift / Plateau target.
        float             TargetHeight = 0.0f;

        // Noise.
        float             NoiseAmplitude = 0.18f; // multiplied by radius
        float             NoiseFrequency = 0.06f;
        std::uint32_t     NoiseSeed      = 0;

        // Mountain.
        float             MountainPeakStrength = 1.35f; // multiplier on (radius * strength)
        float             MountainFalloffCurve = 1.55f; // exponent on radial t

        // Plateau / LiftPlateau.
        float             PlateauEdgeSoftness = 0.20f; // 0..1 fraction of footprint that fades

        // Road.
        float             RoadWidth          = 1.0f;   // multiplier on Radius
        float             RoadFlattenStrength = 1.0f;  // multiplier on Strength
        float             RoadEdgeSoftness   = 0.40f;  // 0..1
        float             RoadMinHeight      = -1e6f;  // optional floor (e.g. water level)

        // River.
        float             RiverWidth        = 0.85f;   // multiplier on Radius
        float             RiverDepth        = 0.55f;   // multiplier on Radius
        float             RiverBankSoftness = 0.40f;   // 0..1

        // Lake (distinct from Flatten: a real bowl/depression).
        float             LakeRadius        = 1.0f;    // multiplier on Radius
        float             LakeDepth         = 0.40f;   // multiplier on Radius
        float             LakeBasinSoftness = 0.55f;   // 0..1, edge feathering

        // Erode (talus / thermal). Each iteration moves a fraction of the
        // height delta from cells whose slope-to-neighbour exceeds TalusAngle
        // toward that neighbour. A few iterations smooth jagged ridges into
        // realistic scree slopes without flattening the silhouette.
        int               ErodeIterations  = 6;        // 1..32
        float             TalusAngle       = 0.35f;    // tan(angle), 0..1
        float             ErodeRate        = 0.50f;    // 0..1 fraction moved/iter

        // Terrace (stepped contours). Quantises heights inside footprint into
        // bands of TerraceStep world units and softens the top/bottom of each
        // riser by TerraceSharpness (0=flat ramps, 1=hard cliffs).
        float             TerraceStep      = 1.0f;
        float             TerraceSharpness = 0.70f;

        // Ridge: linear crest stamped along the stroke (or a single bump if
        // no stroke). RidgeHeight is added at the centreline; the falloff is
        // controlled by RidgeWidth (multiplier on Radius perpendicular).
        float             RidgeHeight      = 1.20f;    // multiplier on Strength*Radius
        float             RidgeWidth       = 0.65f;    // multiplier on Radius
        float             RidgeRoughness   = 0.30f;    // 0..1 ridged-noise mix on the crest

        // Stroke points for Road/River. Sample-space (continuous), not pixels.
        // If empty the tool falls back to a single stamp at (cx,cy).
        std::vector<DirectX::XMFLOAT2> StrokePoints;
    };

    // ---- Brush preview contract ----------------------------------------------
    //
    // What the editor renderer needs to draw a faithful preview ring without
    // guessing tool semantics. Built from TerrainBrushParams + cursor.
    struct BrushPreviewState
    {
        TerrainToolType   Tool      = TerrainToolType::Raise;
        TerrainBrushShape Shape     = TerrainBrushShape::Circle;
        float             CenterX   = 0.0f;     // sample space
        float             CenterY   = 0.0f;
        float             OuterRadius = 0.0f;   // primary ring (footprint)
        float             InnerRadius = 0.0f;   // falloff core
        float             Strength    = 0.0f;
        float             TargetHeight = 0.0f;
        bool              HasTarget  = false;
        bool              HasStroke  = false;
        const std::vector<DirectX::XMFLOAT2>* StrokePoints = nullptr;
    };

    // ---- Free helpers (deterministic, stateless) -----------------------------
    namespace BrushTools
    {
        // Per-pixel weight inside the chosen footprint. Returns 1 fully inside,
        // 0 outside, with a small smooth edge band.
        float ShapeWeight(float dx, float dy, float radius, TerrainBrushShape shape);

        // Standard radial falloff in [0,1], 1 at centre, 0 at radius. The
        // 'sharpness' parameter pulls the curve toward a hard step (1) or a
        // very soft cosine-shaped fade (0).
        float RadialFalloff(float distance, float radius, float sharpness);

        // Deterministic value-noise FBM (independent of editor's noise globals
        // so two builds produce identical maps).
        float Fbm2(float x, float y, int octaves);

        // Build a preview state from current params + cursor (no side-effects).
        BrushPreviewState MakePreview(const TerrainBrushParams& p,
                                      float cursorX, float cursorY,
                                      bool valid);

        // ---- Per-tool entry points (one per semantic tool) ------------------
        void ApplyRaise      (HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p);
        void ApplyLower      (HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p);
        void ApplySmooth     (HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p);
        void ApplyFlatten    (HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p);
        void ApplyNoise      (HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p);
        void ApplyMountain   (HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p);
        void ApplyPlateau    (HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p);
        void ApplyLiftPlateau(HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p);
        void ApplyLake       (HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p);

        // Road / River are stroke-aware: if the params carry >=2 stroke points
        // the tool stamps along the path; otherwise it stamps a single dab.
        void ApplyRoad       (HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p);
        void ApplyRiver      (HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p);

        // Higher-quality sculpting tools added for AAA reference workflow.
        void ApplyErode      (HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p);
        void ApplyTerrace    (HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p);
        void ApplyRidge      (HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p);

        // Top-level dispatcher. Use this from the editor so adding a new tool
        // is a one-place change.
        void Apply(HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p);
    }
}
