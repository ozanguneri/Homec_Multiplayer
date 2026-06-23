#include "Homec/TerrainGenerator/TerrainBrushTools.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>

using namespace Homec::TerrainGenerator;
using DirectX::XMFLOAT2;

// =====================================================================================
//  Internal helpers: noise + shape mask + a snapshot/blend utility used by every
//  height-modifying tool so the brush footprint shape is honoured uniformly.
//  These are all stateless / deterministic.
// =====================================================================================
namespace
{
    inline float HashF(int x, int y)
    {
        std::uint32_t h = (std::uint32_t)(x * 374761393) ^ (std::uint32_t)(y * 668265263);
        h = (h ^ (h >> 13)) * 1274126177u;
        return (h & 0xFFFF) / 65535.0f;
    }
    inline float SmoothLerp(float a, float b, float t) { return a + (b - a) * (t * t * (3.f - 2.f * t)); }

    // Configurable radial falloff (1 at centre, 0 at edge) used by Raise/Lower.
    // Smoothstep is the default; Gaussian gives an even softer dome; Linear is
    // there for backwards compatibility; Constant is the legacy hard-edge
    // behaviour we explicitly do NOT want.
    inline float FalloffWeight(float distance, float radius, TerrainFalloffType type)
    {
        if (radius <= 0.f) return 0.f;
        float t = distance / radius;
        if (t < 0.f) t = 0.f;
        if (t > 1.f) return 0.f;
        switch (type)
        {
        case TerrainFalloffType::Gaussian:
        {
            // exp(-k t^2) normalised so weight(0)=1 and weight(1)≈0.
            constexpr float k = 4.0f;
            float g = std::exp(-k * t * t);
            float gEdge = std::exp(-k);
            float w = (g - gEdge) / std::max(1e-6f, 1.f - gEdge);
            return w < 0.f ? 0.f : w;
        }
        case TerrainFalloffType::Linear:    return 1.f - t;
        case TerrainFalloffType::Constant:  return 1.f;
        case TerrainFalloffType::Smoothstep:
        default:                            return 1.f - t * t * (3.f - 2.f * t);
        }
    }

    float ValueNoise2(float x, float y)
    {
        int xi = (int)std::floor(x), yi = (int)std::floor(y);
        float xf = x - xi, yf = y - yi;
        float a = HashF(xi,     yi),     b = HashF(xi + 1, yi);
        float c = HashF(xi,     yi + 1), d = HashF(xi + 1, yi + 1);
        return SmoothLerp(SmoothLerp(a, b, xf), SmoothLerp(c, d, xf), yf);
    }

    inline void ClipRect(const TerrainMap& m, int cx, int cy, int rad,
                         int& x0, int& y0, int& x1, int& y1)
    {
        x0 = std::max(0,            cx - rad);
        y0 = std::max(0,            cy - rad);
        x1 = std::min(m.Width  - 1, cx + rad);
        y1 = std::min(m.Height - 1, cy + rad);
    }

    // Snapshot heights inside [x0..x1] x [y0..y1], run a circular brush callback,
    // then blend the new heights back toward the originals using the chosen shape
    // mask. Lets every brush honour the dropdown shape without each tool having
    // to know about it.
    template <typename Fn>
    void RunMaskedHeightEdit(HomecTerrainGenerator& gen,
                             int cx, int cy, int radius,
                             TerrainBrushShape shape,
                             Fn&& runCircularBrush)
    {
        if (!gen.HasMap() || radius <= 0) return;
        auto& m = gen.GetCurrentMapMutable();

        int x0, y0, x1, y1; ClipRect(m, cx, cy, radius, x0, y0, x1, y1);
        if (x1 < x0 || y1 < y0) return;

        // Circle has no per-pixel mask cost, just run the brush.
        if (shape == TerrainBrushShape::Circle)
        {
            runCircularBrush();
            gen.ClampHeightRect(x0, y0, x1, y1);
            return;
        }

        const int bw = x1 - x0 + 1, bh = y1 - y0 + 1;
        std::vector<float> orig((size_t)bw * bh);
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
                orig[(size_t)(y - y0) * bw + (x - x0)] = m.Heightmap[(size_t)y * m.Width + x];

        runCircularBrush();

        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
            {
                float dx = (float)(x - cx), dy = (float)(y - cy);
                float w  = BrushTools::ShapeWeight(dx, dy, (float)radius, shape);
                float o  = orig[(size_t)(y - y0) * bw + (x - x0)];
                float& h = m.Heightmap[(size_t)y * m.Width + x];
                h = o + (h - o) * w;
            }

        gen.ClampHeightRect(x0, y0, x1, y1);
    }
}

// =====================================================================================
//  Public stateless helpers
// =====================================================================================

float BrushTools::ShapeWeight(float dx, float dy, float r, TerrainBrushShape shape)
{
    if (r <= 0.f) return 0.f;
    float ax = std::fabs(dx), ay = std::fabs(dy);
    float sd; // signed distance: <=0 inside, >0 outside, in pixel units.
    switch (shape)
    {
    case TerrainBrushShape::Square:   sd = std::max(ax, ay) - r; break;
    case TerrainBrushShape::Diamond:  sd = (ax + ay) - r;        break;
    case TerrainBrushShape::Ellipse:
    {
        float ry = r * 0.6f;
        float ux = dx / r, uy = dy / std::max(0.0001f, ry);
        float k  = std::sqrt(ux * ux + uy * uy);
        sd = (k - 1.f) * r;
        break;
    }
    case TerrainBrushShape::Trapezoid:
    {
        if (ay > r) { sd = ay - r; break; }
        float t = (dy + r) / (2.f * r);
        t = std::clamp(t, 0.f, 1.f);
        float halfW = r * (0.45f + 0.55f * t);
        sd = std::max(ax - halfW, ay - r);
        break;
    }
    case TerrainBrushShape::Circle:
    default:                          sd = std::sqrt(dx * dx + dy * dy) - r; break;
    }
    float edge = std::max(1.f, r * 0.08f);
    float t = -sd / edge;
    if (t <= 0.f) return 0.f;
    if (t >= 1.f) return 1.f;
    return t * t * (3.f - 2.f * t);
}

float BrushTools::RadialFalloff(float d, float r, float sharpness)
{
    if (r <= 0.f) return 0.f;
    float u = std::clamp(d / r, 0.f, 1.f);
    // soft cosine fade
    float soft = 0.5f + 0.5f * std::cos(u * 3.14159265f);
    // hard quadratic step
    float hard = 1.f - u * u;
    float s = std::clamp(sharpness, 0.f, 1.f);
    return soft * (1.f - s) + hard * s;
}

float BrushTools::Fbm2(float x, float y, int octaves)
{
    float amp = 1.f, freq = 1.f, sum = 0.f, norm = 0.f;
    for (int i = 0; i < octaves; ++i)
    {
        sum  += amp * ValueNoise2(x * freq, y * freq);
        norm += amp;
        amp  *= 0.5f;
        freq *= 2.0f;
    }
    return sum / std::max(1e-6f, norm);
}

BrushPreviewState BrushTools::MakePreview(const TerrainBrushParams& p,
                                          float cursorX, float cursorY,
                                          bool valid)
{
    BrushPreviewState s;
    if (!valid) return s;
    s.Tool        = p.Tool;
    s.Shape       = p.Shape;
    s.CenterX     = cursorX;
    s.CenterY     = cursorY;
    s.OuterRadius = (float)p.Radius;
    // Inner ring depth depends on the tool's natural falloff band.
    float inner = 0.55f * p.Radius;
    switch (p.Tool)
    {
    case TerrainToolType::Road:        inner = 0.50f * p.Radius * std::clamp(p.RoadWidth,  0.1f, 4.f); break;
    case TerrainToolType::River:       inner = 0.50f * p.Radius * std::clamp(p.RiverWidth, 0.1f, 4.f); break;
    case TerrainToolType::Lake:        inner = 0.55f * p.Radius * std::clamp(p.LakeRadius, 0.1f, 4.f); break;
    case TerrainToolType::Plateau:
    case TerrainToolType::LiftPlateau: inner = (1.0f - std::clamp(p.PlateauEdgeSoftness, 0.f, 0.95f)) * p.Radius; break;
    default: break;
    }
    s.InnerRadius  = std::clamp(inner, 1.f, (float)p.Radius);
    s.Strength     = p.Strength;
    s.TargetHeight = p.TargetHeight;
    s.HasTarget    = (p.Tool == TerrainToolType::Flatten ||
                      p.Tool == TerrainToolType::Plateau ||
                      p.Tool == TerrainToolType::LiftPlateau ||
                      p.Tool == TerrainToolType::Lake);
    s.HasStroke    = (p.StrokePoints.size() >= 2) &&
                     (p.Tool == TerrainToolType::Road || p.Tool == TerrainToolType::River);
    s.StrokePoints = s.HasStroke ? &p.StrokePoints : nullptr;
    return s;
}

// =====================================================================================
//  Per-tool implementations.
//
//  Naming convention: each Apply* writes heights via the generator's primitives
//  *or* directly into the map (when the math doesn't decompose into a single
//  primitive). In the latter case the function calls gen.MarkRegionDirty() +
//  gen.ClampHeightRect() at the end so chunk uploads + safety clamping stay
//  consistent.
// =====================================================================================

// ---- Raise / Lower / Smooth / Flatten -------------------------------------
//
// Raise/Lower drive the heightmap directly here (rather than calling the
// generator primitive) so the brush respects the configurable FalloffType,
// uses a smooth (no hard edge) profile by default, and can run a small,
// strictly-local auto-smoothing pass right after the lift to dissolve any
// 1-pixel spikes that would otherwise read as visible "stairs" on big maps
// where the brush covers many world-units worth of vertices per dab.

namespace
{
    void RaiseLowerCore(HomecTerrainGenerator& gen, int cx, int cy,
                        const TerrainBrushParams& p, float signedStrength)
    {
        if (!gen.HasMap() || p.Radius <= 0) return;
        auto& m = gen.GetCurrentMapMutable();

        const int radius = p.Radius;
        int x0, y0, x1, y1; ClipRect(m, cx, cy, radius, x0, y0, x1, y1);
        if (x1 < x0 || y1 < y0) return;

        const float r  = (float)radius;
        const float r2 = r * r;
        const TerrainFalloffType ft = p.FalloffType;

        // 1) Smooth additive lift.
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
            {
                float dx = (float)(x - cx), dy = (float)(y - cy);
                float d2 = dx * dx + dy * dy;
                if (d2 > r2) continue;
                float falloff = FalloffWeight(std::sqrt(d2), r, ft);
                if (falloff <= 0.f) continue;
                m.Heightmap[(size_t)y * m.Width + x] += signedStrength * falloff;
            }

        // 2) Optional local auto-smoothing inside the same footprint.
        //    Lerp toward the 4-neighbour average, weighted by the brush
        //    falloff so the centre is smoothed slightly more than the rim
        //    and the rim itself blends seamlessly into the surrounding
        //    untouched terrain. This is what kills the "blocky / stepped"
        //    look on high-cellSize maps.
        if (p.AutoSmoothEnabled && p.SmoothStrength > 0.f && p.SmoothIterations > 0)
        {
            const int bw = x1 - x0 + 1, bh = y1 - y0 + 1;
            std::vector<float> snap((size_t)bw * bh);
            const float s  = std::clamp(p.SmoothStrength, 0.f, 1.f);
            const int   it = std::clamp(p.SmoothIterations, 1, 8);
            for (int pass = 0; pass < it; ++pass)
            {
                for (int y = y0; y <= y1; ++y)
                    for (int x = x0; x <= x1; ++x)
                        snap[(size_t)(y - y0) * bw + (x - x0)] = m.Heightmap[(size_t)y * m.Width + x];

                auto sampleSnap = [&](int sx, int sy) -> float
                {
                    if (sx < x0 || sy < y0 || sx > x1 || sy > y1)
                    {
                        int cxc = std::clamp(sx, 0, m.Width  - 1);
                        int cyc = std::clamp(sy, 0, m.Height - 1);
                        return m.Heightmap[(size_t)cyc * m.Width + cxc];
                    }
                    return snap[(size_t)(sy - y0) * bw + (sx - x0)];
                };

                for (int y = y0; y <= y1; ++y)
                    for (int x = x0; x <= x1; ++x)
                    {
                        float dx = (float)(x - cx), dy = (float)(y - cy);
                        float d2 = dx * dx + dy * dy;
                        if (d2 > r2) continue;
                        float falloff = FalloffWeight(std::sqrt(d2), r, ft);
                        if (falloff <= 0.f) continue;

                        float avg = 0.25f * (sampleSnap(x - 1, y) + sampleSnap(x + 1, y) +
                                             sampleSnap(x, y - 1) + sampleSnap(x, y + 1));
                        float& h = m.Heightmap[(size_t)y * m.Width + x];
                        float w  = s * falloff;          // hafif yumuşatma
                        h = h + (avg - h) * w;
                    }
            }
        }

        gen.MarkRegionDirty(x0, y0, x1, y1);
        gen.ClampHeightRect(x0, y0, x1, y1);
    }
}

void BrushTools::ApplyRaise(HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p)
{
    RunMaskedHeightEdit(gen, cx, cy, p.Radius, p.Shape,
        [&] { RaiseLowerCore(gen, cx, cy, p,  p.Strength); });
}

void BrushTools::ApplyLower(HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p)
{
    RunMaskedHeightEdit(gen, cx, cy, p.Radius, p.Shape,
        [&] { RaiseLowerCore(gen, cx, cy, p, -p.Strength); });
}

void BrushTools::ApplySmooth(HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p)
{
    RunMaskedHeightEdit(gen, cx, cy, p.Radius, p.Shape,
        [&] { gen.SmoothArea(cx, cy, p.Radius, p.Strength); });
}

void BrushTools::ApplyFlatten(HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p)
{
    RunMaskedHeightEdit(gen, cx, cy, p.Radius, p.Shape,
        [&] { gen.FlattenArea(cx, cy, p.Radius, p.TargetHeight, p.Strength); });
}

// ---- Noise -----------------------------------------------------------------
//
// Controlled multi-octave fbm displacement. amplitude * radius * strength, so
// the slider numbers don't depend on map units. Always clamped at the end so a
// user-typo on amplitude can't NaN the map.

void BrushTools::ApplyNoise(HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p)
{
    RunMaskedHeightEdit(gen, cx, cy, p.Radius, p.Shape, [&]
    {
        if (!gen.HasMap()) return;
        auto& m = gen.GetCurrentMapMutable();
        int x0, y0, x1, y1; ClipRect(m, cx, cy, p.Radius, x0, y0, x1, y1);
        if (x1 < x0 || y1 < y0) return;

        const float seed = (float)((cx * 73856093) ^ (cy * 19349663) ^ (int)p.NoiseSeed) * 0.0001f;
        const float amp  = p.Strength * std::max(1.f, (float)p.Radius) * std::max(0.f, p.NoiseAmplitude);
        const float freq = std::max(1e-4f, p.NoiseFrequency);
        const float r2   = (float)p.Radius * p.Radius;

        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
            {
                float dx = (float)(x - cx), dy = (float)(y - cy);
                if (dx * dx + dy * dy > r2) continue;
                float n = Fbm2((x + seed) * freq, (y + seed) * freq, 4) * 2.f - 1.f;
                m.Heightmap[(size_t)y * m.Width + x] += n * amp;
            }
        gen.MarkRegionDirty(x0, y0, x1, y1);
    });
}

// ---- Mountain --------------------------------------------------------------
//
// Domain-warped multi-octave ridged noise on top of an irregular dome. Builds
// upward mass with a real peak/crest line - NOT just a noisy raise. Math is
// preserved verbatim from the working editor implementation so existing maps
// keep matching, just lifted out of main.cpp.

void BrushTools::ApplyMountain(HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p)
{
    if (!gen.HasMap() || p.Radius <= 0) return;
    auto& m = gen.GetCurrentMapMutable();
    const int radius = p.Radius;
    const int rPad   = radius + std::max(3, radius / 3);
    int x0, y0, x1, y1; ClipRect(m, cx, cy, rPad, x0, y0, x1, y1);
    if (x1 < x0 || y1 < y0) return;

    const float seedX = (float)(cx * 13 + cy * 7);
    const float seedY = (float)(cx * 5  - cy * 11);
    const float peakHeight = p.Strength * radius * std::max(0.05f, p.MountainPeakStrength);

    const float spineAng = (Fbm2(seedX * 0.013f, seedY * 0.017f, 2) * 2.f - 1.f) * 3.14159f;
    const float spineCos = std::cos(spineAng), spineSin = std::sin(spineAng);
    const float curve    = std::max(0.4f, p.MountainFalloffCurve);

    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x)
        {
            float dx = (float)(x - cx), dy = (float)(y - cy);
            float d  = std::sqrt(dx * dx + dy * dy);

            float wx = Fbm2((x + seedX) * 0.012f,         (y + seedY) * 0.012f,         3) * 2.f - 1.f;
            float wy = Fbm2((x + seedX + 91.3f) * 0.012f, (y + seedY - 47.7f) * 0.012f, 3) * 2.f - 1.f;
            float warpAmp = (float)radius * 0.45f;
            float sx = (x + seedX) + wx * warpAmp;
            float sy = (y + seedY) + wy * warpAmp;

            float maskN = Fbm2(sx * 0.02f, sy * 0.02f, 3);
            float effR  = (float)radius * (0.65f + 0.65f * maskN);

            if (d > effR)
            {
                float over = d - effR, reach = (float)radius * 0.45f;
                if (over > reach) continue;
                float foot  = 1.f - over / reach; foot *= foot;
                float scree = Fbm2(sx * 0.22f, sy * 0.22f, 2);
                float lift  = peakHeight * 0.10f * foot * (0.4f + 0.8f * scree) * (0.4f + 0.7f * maskN);
                m.Heightmap[(size_t)y * m.Width + x] += lift;
                continue;
            }

            float t = 1.f - d / std::max(1.f, effR);
            float n1 = Fbm2(sx * 0.022f, sy * 0.022f, 4);
            float n2 = Fbm2(sx * 0.060f, sy * 0.060f, 3);
            float n3 = Fbm2(sx * 0.150f, sy * 0.150f, 2);
            float n4 = Fbm2(sx * 0.380f, sy * 0.380f, 2);
            float r1 = std::pow(1.f - std::fabs(n1 * 2.f - 1.f), 2.4f);
            float r2 = std::pow(1.f - std::fabs(n2 * 2.f - 1.f), 2.0f) * 0.55f;
            float r3 = std::pow(1.f - std::fabs(n3 * 2.f - 1.f), 1.7f) * 0.30f;
            float r4 = std::pow(1.f - std::fabs(n4 * 2.f - 1.f), 1.5f) * 0.15f;
            float ridge = (r1 + r2 + r3 + r4) / 2.0f;

            float along = (dx * spineCos + dy * spineSin) / std::max(1.f, (float)radius);
            float perp  = (-dx * spineSin + dy * spineCos) / std::max(1.f, (float)radius);
            float spineBoost = std::exp(-perp * perp * 1.8f) * (1.f - std::min(1.f, std::fabs(along) * 0.85f));

            float ang  = std::atan2(dy, dx);
            float aMod = 1.f + 0.18f * std::sin(ang * 3.f + maskN * 6.283f);
            float shape = std::pow(t, curve * aMod) * (0.7f + 0.6f * spineBoost);

            float bumps = ridge * (0.35f + 0.85f * t);
            float bump  = peakHeight * shape * (0.45f + 0.75f * bumps);
            float sloped = (1.f - t) * t;
            float micro  = (Fbm2(sx * 0.45f, sy * 0.45f, 3) - 0.5f) * 2.f;
            bump += peakHeight * 0.09f * sloped * micro;
            if (t > 0.55f)
            {
                float top = (t - 0.55f) / 0.45f;
                bump += peakHeight * 0.20f * top * top * std::pow(ridge, 2.5f);
            }
            m.Heightmap[(size_t)y * m.Width + x] += bump;
        }
    gen.MarkRegionDirty(x0, y0, x1, y1);
    gen.ClampHeightRect(x0, y0, x1, y1);
}

// ---- Plateau ---------------------------------------------------------------
//
// Flattens the footprint to ONE shared height (the centre pixel by default)
// with soft, configurable edges. Edge softness is a fraction of the radius
// over which weight ramps up to full.

void BrushTools::ApplyPlateau(HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p)
{
    if (!gen.HasMap() || p.Radius <= 0) return;
    auto& m = gen.GetCurrentMapMutable();
    int x0, y0, x1, y1; ClipRect(m, cx, cy, p.Radius, x0, y0, x1, y1);
    if (x1 < x0 || y1 < y0) return;

    const float target = m.Heightmap[(size_t)cy * m.Width + cx];
    const float s      = std::clamp(p.Strength, 0.02f, 1.f);
    const float core   = 1.0f - std::clamp(p.PlateauEdgeSoftness, 0.f, 0.95f);

    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x)
        {
            float dx = (float)(x - cx), dy = (float)(y - cy);
            float w = ShapeWeight(dx, dy, (float)p.Radius, p.Shape);
            if (w <= 0.f) continue;
            float blend = (w >= core) ? s : s * (w / core);
            float& h = m.Heightmap[(size_t)y * m.Width + x];
            h = h + (target - h) * blend;
        }
    gen.MarkRegionDirty(x0, y0, x1, y1);
    gen.ClampHeightRect(x0, y0, x1, y1);
}

// ---- LiftPlateau -----------------------------------------------------------
//
// Two-pass: scan footprint to find the current peak, then raise everything
// inside toward (peak + TargetHeight). Raise-only so it never drills.

void BrushTools::ApplyLiftPlateau(HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p)
{
    if (!gen.HasMap() || p.Radius <= 0) return;
    auto& m = gen.GetCurrentMapMutable();
    int x0, y0, x1, y1; ClipRect(m, cx, cy, p.Radius, x0, y0, x1, y1);
    if (x1 < x0 || y1 < y0) return;

    float maxH = -FLT_MAX; bool any = false;
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x)
        {
            float dx = (float)(x - cx), dy = (float)(y - cy);
            if (ShapeWeight(dx, dy, (float)p.Radius, p.Shape) <= 0.f) continue;
            float h = m.Heightmap[(size_t)y * m.Width + x];
            if (h > maxH) maxH = h;
            any = true;
        }
    if (!any) return;

    const float target = maxH + p.TargetHeight;
    const float s      = std::clamp(p.Strength, 0.02f, 1.f);
    const float core   = 1.0f - std::clamp(p.PlateauEdgeSoftness, 0.f, 0.95f);

    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x)
        {
            float dx = (float)(x - cx), dy = (float)(y - cy);
            float w = ShapeWeight(dx, dy, (float)p.Radius, p.Shape);
            if (w <= 0.f) continue;
            float blend = (w >= core) ? s : s * (w / core);
            float& h = m.Heightmap[(size_t)y * m.Width + x];
            float newH = h + (target - h) * blend;
            if (newH > h) h = newH; // raise only
        }
    gen.MarkRegionDirty(x0, y0, x1, y1);
    gen.ClampHeightRect(x0, y0, x1, y1);
}

// ---- Lake ------------------------------------------------------------------
//
// Wide, smooth bowl/basin depression. Distinct from River (narrow channel) and
// Flatten (no shape). The depth profile is smoothstep so the centre is the
// deepest point and edges feather out to zero.

void BrushTools::ApplyLake(HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p)
{
    if (!gen.HasMap() || p.Radius <= 0) return;
    auto& m = gen.GetCurrentMapMutable();
    const int   r     = std::max(1, (int)std::round(p.Radius * std::max(0.1f, p.LakeRadius)));
    const float depth = p.Strength * r * std::max(0.f, p.LakeDepth);
    const float edge  = std::clamp(p.LakeBasinSoftness, 0.0f, 0.95f);

    int x0, y0, x1, y1; ClipRect(m, cx, cy, r, x0, y0, x1, y1);
    if (x1 < x0 || y1 < y0) return;

    // Auto-target = lowest height inside the footprint - depth, so the bowl
    // ALWAYS sits below the surrounding ground regardless of where the user
    // clicks. (TargetHeight, when set, overrides this.)
    float floorH;
    {
        float minH = FLT_MAX;
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
            {
                float h = m.Heightmap[(size_t)y * m.Width + x];
                if (h < minH) minH = h;
            }
        floorH = minH - depth;
        if (p.TargetHeight != 0.0f) floorH = p.TargetHeight; // explicit override
    }

    const float r2 = (float)r * r;
    const float coreEnd = 1.0f - edge; // u below this -> full bowl, above -> feather

    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x)
        {
            float dx = (float)(x - cx), dy = (float)(y - cy);
            float d2 = dx * dx + dy * dy;
            if (d2 > r2) continue;
            float u = std::sqrt(d2) / (float)r;        // 0 centre .. 1 edge
            // Smoothstep bowl: deepest at centre, smoothly back to surface at edge.
            float bowl;
            if (u <= coreEnd) bowl = 1.f;
            else
            {
                float t = (u - coreEnd) / std::max(1e-4f, edge); // 0..1 in feather band
                t = std::clamp(t, 0.f, 1.f);
                bowl = 1.f - (t * t * (3.f - 2.f * t));
            }
            // Mix shape mask so non-circular footprints behave as expected.
            float w = ShapeWeight(dx, dy, (float)r, p.Shape);
            float blend = std::clamp(p.Strength, 0.f, 1.f) * w * bowl;
            float& h = m.Heightmap[(size_t)y * m.Width + x];
            // Lower-only: never raise terrain above original.
            float target = std::min(h, floorH + (h - floorH) * (1.f - bowl));
            h = h + (target - h) * blend;
        }
    gen.MarkRegionDirty(x0, y0, x1, y1);
    gen.ClampHeightRect(x0, y0, x1, y1);
}

// ---- Road ------------------------------------------------------------------
//
// A drivable path: flattens the footprint to the centreline height with soft
// shoulders. Always preserves height (never digs below terrain), so it cannot
// be confused with River/Lake. Stamps along the stroke if provided.

namespace
{
    void StampRoadDab(HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p)
    {
        if (!gen.HasMap()) return;
        auto& m = gen.GetCurrentMapMutable();
        int W = m.Width, H = m.Height;
        int scx = std::clamp(cx, 0, W - 1);
        int scy = std::clamp(cy, 0, H - 1);
        const int   r     = std::max(1, (int)std::round(p.Radius * std::max(0.1f, p.RoadWidth)));
        const float tgt0  = m.Heightmap[(size_t)scy * W + scx];
        const float tgt   = std::max(tgt0, p.RoadMinHeight);
        const float s     = std::clamp(p.Strength * std::max(0.f, p.RoadFlattenStrength), 0.f, 1.f);
        const float edge  = std::clamp(p.RoadEdgeSoftness, 0.f, 0.95f);
        const float core  = 1.0f - edge;

        int x0, y0, x1, y1; ClipRect(m, cx, cy, r, x0, y0, x1, y1);
        if (x1 < x0 || y1 < y0) return;

        const float r2 = (float)r * r;
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
            {
                float dx = (float)(x - cx), dy = (float)(y - cy);
                float d2 = dx * dx + dy * dy;
                if (d2 > r2) continue;
                float u = std::sqrt(d2) / (float)r;     // 0..1
                // Profile: 1 inside core, smoothstep down to 0 across [core..1].
                float prof;
                if (u <= core) prof = 1.f;
                else
                {
                    float t = (u - core) / std::max(1e-4f, edge);
                    t = std::clamp(t, 0.f, 1.f);
                    prof = 1.f - (t * t * (3.f - 2.f * t));
                }
                float wShape = BrushTools::ShapeWeight(dx, dy, (float)r, p.Shape);
                float blend  = s * prof * wShape;
                float& h = m.Heightmap[(size_t)y * W + x];
                // Road preserves height: only blend toward target, never below it.
                float newH = h + (tgt - h) * blend;
                if (newH < p.RoadMinHeight) newH = p.RoadMinHeight;
                h = newH;
            }
        gen.MarkRegionDirty(x0, y0, x1, y1);
        gen.ClampHeightRect(x0, y0, x1, y1);
    }
}

void BrushTools::ApplyRoad(HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p)
{
    if (p.StrokePoints.size() < 2)
    {
        StampRoadDab(gen, cx, cy, p);
        return;
    }
    // Stamp dabs at sub-radius spacing along the stroke for a continuous path.
    const float spacing = std::max(1.0f, p.Radius * std::max(0.1f, p.RoadWidth) * 0.35f);
    for (size_t i = 1; i < p.StrokePoints.size(); ++i)
    {
        const auto& a = p.StrokePoints[i - 1];
        const auto& b = p.StrokePoints[i];
        float dx = b.x - a.x, dy = b.y - a.y;
        float len = std::sqrt(dx * dx + dy * dy);
        int steps = std::max(1, (int)std::ceil(len / spacing));
        for (int s = 0; s <= steps; ++s)
        {
            float t = (float)s / (float)steps;
            int sx = (int)std::round(a.x + dx * t);
            int sy = (int)std::round(a.y + dy * t);
            StampRoadDab(gen, sx, sy, p);
        }
    }
}

// ---- River -----------------------------------------------------------------
//
// Carves a narrow U-shaped channel: lower centre, smooth banks, no raised
// mounds. Stroke-aware with light meander so dragged paths wiggle naturally.

namespace
{
    void CarveRiverSegment(HomecTerrainGenerator& gen,
                           float x0f, float y0f, float x1f, float y1f,
                           const TerrainBrushParams& p)
    {
        if (!gen.HasMap()) return;
        auto& m = gen.GetCurrentMapMutable();
        int W = m.Width, H = m.Height;
        const int radius = std::max(1, (int)std::round(p.Radius * std::max(0.1f, p.RiverWidth)));
        const float depth = p.Strength * std::max(2.f, (float)p.Radius * std::max(0.f, p.RiverDepth));

        float dx = x1f - x0f, dy = y1f - y0f;
        float len = std::sqrt(dx * dx + dy * dy);
        int steps = std::max(1, (int)std::ceil(len * 1.5f));

        float invLen = (len > 1e-3f) ? (1.f / len) : 0.f;
        float px = -dy * invLen, py = dx * invLen;

        const float bankSoft = std::clamp(p.RiverBankSoftness, 0.05f, 0.95f);

        int markX0 = INT32_MAX, markY0 = INT32_MAX, markX1 = -1, markY1 = -1;

        for (int s = 0; s <= steps; ++s)
        {
            float t = (steps == 0) ? 0.f : (float)s / (float)steps;
            float baseX = x0f + dx * t, baseY = y0f + dy * t;

            float meander = BrushTools::Fbm2(baseX * 0.025f, baseY * 0.025f, 3) * 2.f - 1.f;
            float wob     = meander * (float)radius * 0.5f;
            float cxF = baseX + px * wob, cyF = baseY + py * wob;

            float widthN = BrushTools::Fbm2(baseX * 0.04f + 31.7f, baseY * 0.04f - 19.1f, 2);
            float depthN = BrushTools::Fbm2(baseX * 0.05f - 11.3f, baseY * 0.05f + 27.9f, 2);
            float effR   = (float)radius * (0.85f + 0.30f * widthN);
            float effRb  = effR + std::max(2.f, effR * (0.4f + 0.8f * bankSoft));
            float effDep = depth * (0.80f + 0.40f * depthN);

            int icx = (int)cxF, icy = (int)cyF;
            int win = (int)std::ceil(effRb) + 1;
            int xa = std::max(0, icx - win), xb = std::min(W - 1, icx + win);
            int ya = std::max(0, icy - win), yb = std::min(H - 1, icy + win);

            for (int y = ya; y <= yb; ++y)
                for (int x = xa; x <= xb; ++x)
                {
                    float ddx = (float)x - cxF, ddy = (float)y - cyF;
                    float d   = std::sqrt(ddx * ddx + ddy * ddy);
                    if (d > effRb) continue;
                    float& h = m.Heightmap[(size_t)y * W + x];
                    if (d <= effR)
                    {
                        float u  = d / std::max(1.f, effR);
                        float pr = u * u * (3.f - 2.f * u); // smoothstep
                        float carve  = (1.f - pr) * effDep;
                        float target = h - carve;
                        h = h * (1.f - p.Strength * 0.6f) + target * (p.Strength * 0.6f);
                    }
                    else
                    {
                        // Bank zone: pull the bank height gently toward the channel
                        // rim so we get a smooth slope instead of a cliff.
                        float u    = (d - effR) / std::max(1e-4f, effRb - effR); // 0..1
                        float bank = 1.f - (u * u * (3.f - 2.f * u));
                        float rim  = h - effDep * 0.15f * bank;
                        h = h + (rim - h) * (p.Strength * 0.20f * bankSoft);
                    }
                }

            markX0 = std::min(markX0, xa); markY0 = std::min(markY0, ya);
            markX1 = std::max(markX1, xb); markY1 = std::max(markY1, yb);
        }
        if (markX1 >= markX0 && markY1 >= markY0)
        {
            gen.MarkRegionDirty(markX0, markY0, markX1, markY1);
            gen.ClampHeightRect(markX0, markY0, markX1, markY1);
        }
    }
}

void BrushTools::ApplyRiver(HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p)
{
    if (p.StrokePoints.size() < 2)
    {
        // Single dab: degenerate segment carves a small puddle-like channel.
        CarveRiverSegment(gen, (float)cx, (float)cy, (float)cx, (float)cy, p);
        return;
    }
    for (size_t i = 1; i < p.StrokePoints.size(); ++i)
    {
        const auto& a = p.StrokePoints[i - 1];
        const auto& b = p.StrokePoints[i];
        CarveRiverSegment(gen, a.x, a.y, b.x, b.y, p);
    }
}

// ---- Top-level dispatcher --------------------------------------------------

void BrushTools::Apply(HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p)
{
    if (!gen.HasMap() || p.Radius <= 0) return;
    switch (p.Tool)
    {
    case TerrainToolType::Raise:        ApplyRaise       (gen, cx, cy, p); break;
    case TerrainToolType::Lower:        ApplyLower       (gen, cx, cy, p); break;
    case TerrainToolType::Smooth:       ApplySmooth      (gen, cx, cy, p); break;
    case TerrainToolType::Flatten:      ApplyFlatten     (gen, cx, cy, p); break;
    case TerrainToolType::Noise:        ApplyNoise       (gen, cx, cy, p); break;
    case TerrainToolType::Mountain:     ApplyMountain    (gen, cx, cy, p); break;
    case TerrainToolType::Plateau:      ApplyPlateau     (gen, cx, cy, p); break;
    case TerrainToolType::LiftPlateau:  ApplyLiftPlateau (gen, cx, cy, p); break;
    case TerrainToolType::Road:         ApplyRoad        (gen, cx, cy, p); break;
    case TerrainToolType::River:        ApplyRiver       (gen, cx, cy, p); break;
    case TerrainToolType::Lake:         ApplyLake        (gen, cx, cy, p); break;
    case TerrainToolType::Erode:        ApplyErode       (gen, cx, cy, p); break;
    case TerrainToolType::Terrace:      ApplyTerrace     (gen, cx, cy, p); break;
    case TerrainToolType::Ridge:        ApplyRidge       (gen, cx, cy, p); break;
    default: break;
    }
}

// ---- Erode (talus / thermal) ----------------------------------------------
//
// Naturalises rough sculpts: each iteration, every cell whose slope to its
// lowest neighbour exceeds TalusAngle moves a fraction of the excess to that
// neighbour. After a handful of iterations jagged ridges become believable
// scree. Footprint mask + strength still apply so the user can target areas.

void BrushTools::ApplyErode(HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p)
{
    if (!gen.HasMap() || p.Radius <= 0) return;
    auto& m = gen.GetCurrentMapMutable();
    int x0, y0, x1, y1; ClipRect(m, cx, cy, p.Radius + 1, x0, y0, x1, y1);
    if (x1 <= x0 || y1 <= y0) return;

    const int   iters    = std::clamp(p.ErodeIterations, 1, 64);
    const float talus    = std::max(0.001f, p.TalusAngle * std::max(1e-4f, m.CellSize));
    const float rate     = std::clamp(p.ErodeRate, 0.0f, 1.0f) * std::clamp(p.Strength, 0.0f, 1.0f);
    const float invR     = 1.0f / std::max(1.0f, (float)p.Radius);

    // Per-pixel weight (footprint mask) precomputed for speed.
    const int bw = x1 - x0 + 1, bh = y1 - y0 + 1;
    std::vector<float> mask((size_t)bw * bh);
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x)
        {
            float dx = (float)(x - cx), dy = (float)(y - cy);
            mask[(size_t)(y - y0) * bw + (x - x0)] =
                ShapeWeight(dx, dy, (float)p.Radius, p.Shape);
        }

    static const int nOffX[8] = { -1, 1, 0, 0, -1, 1, -1, 1 };
    static const int nOffY[8] = {  0, 0,-1, 1, -1,-1,  1, 1 };
    static const float nLen[8] = { 1, 1, 1, 1, 1.41421356f, 1.41421356f, 1.41421356f, 1.41421356f };

    for (int it = 0; it < iters; ++it)
    {
        for (int y = std::max(1, y0); y <= std::min(m.Height - 2, y1); ++y)
            for (int x = std::max(1, x0); x <= std::min(m.Width - 2, x1); ++x)
            {
                float w = mask[(size_t)(y - y0) * bw + (x - x0)];
                if (w <= 0.f) continue;
                float h = m.Heightmap[(size_t)y * m.Width + x];
                // Find lowest neighbour and the height delta vs. the talus
                // threshold. Move (delta - talus) * rate * weight downhill.
                int   lowI = -1;
                float lowH = h;
                float lowL = 1.f;
                for (int k = 0; k < 8; ++k)
                {
                    int nx = x + nOffX[k], ny = y + nOffY[k];
                    float nh = m.Heightmap[(size_t)ny * m.Width + nx];
                    if (nh < lowH) { lowH = nh; lowI = k; lowL = nLen[k]; }
                }
                if (lowI < 0) continue;
                float delta = h - lowH;
                float thr   = talus * lowL;
                if (delta <= thr) continue;
                float move = (delta - thr) * 0.5f * rate * w;
                m.Heightmap[(size_t)y * m.Width + x]                                       -= move;
                m.Heightmap[(size_t)(y + nOffY[lowI]) * m.Width + (x + nOffX[lowI])]      += move;
            }
    }
    gen.MarkRegionDirty(x0, y0, x1, y1);
    gen.ClampHeightRect(x0, y0, x1, y1);
    (void)invR;
}

// ---- Terrace ---------------------------------------------------------------
//
// Quantises heights into stepped contours of TerraceStep world units. The
// transition between bands is shaped by TerraceSharpness (0=smooth ramps,
// 1=hard cliffs). Footprint mask blends the terraced result back over the
// original so edits feather naturally.

void BrushTools::ApplyTerrace(HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p)
{
    if (!gen.HasMap() || p.Radius <= 0) return;
    auto& m = gen.GetCurrentMapMutable();
    int x0, y0, x1, y1; ClipRect(m, cx, cy, p.Radius, x0, y0, x1, y1);
    if (x1 < x0 || y1 < y0) return;

    const float step = std::max(0.05f, p.TerraceStep);
    const float sharp = std::clamp(p.TerraceSharpness, 0.f, 1.f);
    const float s    = std::clamp(p.Strength, 0.f, 1.f);

    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x)
        {
            float dx = (float)(x - cx), dy = (float)(y - cy);
            float w  = ShapeWeight(dx, dy, (float)p.Radius, p.Shape);
            if (w <= 0.f) continue;
            float& h = m.Heightmap[(size_t)y * m.Width + x];
            float band  = std::floor(h / step);
            float frac  = h / step - band;
            // Smoothstep gives ramps; mix toward step (1.0) for cliffs.
            float smooth = frac * frac * (3.f - 2.f * frac);
            float mixed  = smooth + (frac >= 0.5f ? (1.f - smooth) * sharp : -smooth * sharp);
            float quant  = (band + std::clamp(mixed, 0.f, 1.f)) * step;
            h = h + (quant - h) * (s * w);
        }
    gen.MarkRegionDirty(x0, y0, x1, y1);
    gen.ClampHeightRect(x0, y0, x1, y1);
}

// ---- Ridge -----------------------------------------------------------------
//
// Mirror of River: stamps an additive linear crest along the stroke (or a
// single radial bump if no stroke). Adds a touch of ridged-noise across the
// crest for natural variation; perpendicular falloff uses smoothstep.

namespace
{
    void StampRidgeSegment(HomecTerrainGenerator& gen,
                           float x0f, float y0f, float x1f, float y1f,
                           const TerrainBrushParams& p)
    {
        if (!gen.HasMap()) return;
        auto& m = gen.GetCurrentMapMutable();
        int W = m.Width, H = m.Height;
        const int   crossR = std::max(1, (int)std::round(p.Radius * std::max(0.1f, p.RidgeWidth)));
        const float peak   = std::clamp(p.Strength, 0.f, 1.f) *
                             std::max(1.f, (float)p.Radius) *
                             std::max(0.f, p.RidgeHeight) * 0.25f;
        const float rough  = std::clamp(p.RidgeRoughness, 0.f, 1.f);

        float dx = x1f - x0f, dy = y1f - y0f;
        float len = std::sqrt(dx * dx + dy * dy);
        int steps = std::max(1, (int)std::ceil(len * 1.2f));
        float invLen = (len > 1e-3f) ? (1.f / len) : 0.f;
        float px = -dy * invLen, py = dx * invLen;

        int markX0 = INT32_MAX, markY0 = INT32_MAX, markX1 = -1, markY1 = -1;

        for (int s = 0; s <= steps; ++s)
        {
            float t = (steps == 0) ? 0.f : (float)s / (float)steps;
            float baseX = x0f + dx * t, baseY = y0f + dy * t;

            // Slight along-stroke jitter so the crest doesn't look surveyed.
            float jit = BrushTools::Fbm2(baseX * 0.04f, baseY * 0.04f, 2) * 2.f - 1.f;
            float wob = jit * (float)crossR * 0.15f;
            float cxF = baseX + px * wob, cyF = baseY + py * wob;

            int icx = (int)cxF, icy = (int)cyF;
            int win = crossR + 1;
            int xa = std::max(0, icx - win), xb = std::min(W - 1, icx + win);
            int ya = std::max(0, icy - win), yb = std::min(H - 1, icy + win);

            for (int y = ya; y <= yb; ++y)
                for (int x = xa; x <= xb; ++x)
                {
                    float ddx = (float)x - cxF, ddy = (float)y - cyF;
                    float d   = std::sqrt(ddx * ddx + ddy * ddy);
                    if (d > crossR) continue;
                    float u = d / (float)crossR;             // 0 centre .. 1 edge
                    float prof = 1.f - (u * u * (3.f - 2.f * u));
                    // Ridged noise across the crest line for realism.
                    float n = BrushTools::Fbm2((x + 13.7f) * 0.07f,
                                               (y - 9.31f) * 0.07f, 3);
                    float ridge = 1.f - std::fabs(n * 2.f - 1.f);
                    float lift  = peak * prof * ((1.f - rough) + rough * ridge);
                    m.Heightmap[(size_t)y * W + x] += lift;
                }

            markX0 = std::min(markX0, xa); markY0 = std::min(markY0, ya);
            markX1 = std::max(markX1, xb); markY1 = std::max(markY1, yb);
        }
        if (markX1 >= markX0 && markY1 >= markY0)
        {
            gen.MarkRegionDirty(markX0, markY0, markX1, markY1);
            gen.ClampHeightRect(markX0, markY0, markX1, markY1);
        }
    }
}

void BrushTools::ApplyRidge(HomecTerrainGenerator& gen, int cx, int cy, const TerrainBrushParams& p)
{
    if (p.StrokePoints.size() < 2)
    {
        StampRidgeSegment(gen, (float)cx, (float)cy, (float)cx, (float)cy, p);
        return;
    }
    for (size_t i = 1; i < p.StrokePoints.size(); ++i)
    {
        const auto& a = p.StrokePoints[i - 1];
        const auto& b = p.StrokePoints[i];
        StampRidgeSegment(gen, a.x, a.y, b.x, b.y, p);
    }
}
