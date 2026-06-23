#include <Homec/Engine/SelectionCircle.h>
#include <Homec/Renderer/DX11Renderer.h>
#include <cmath>
#include <algorithm>

using namespace DirectX;

namespace Homec::Engine
{

// ---- 3D → 2D screen projection ----

XMFLOAT2 SelectionCircle::WorldToScreen(const XMFLOAT3& worldPos,
                                         const XMMATRIX& viewProj,
                                         int vpW, int vpH)
{
    XMVECTOR pos = XMLoadFloat3(&worldPos);
    XMVECTOR projected = XMVector3TransformCoord(pos, viewProj);
    XMFLOAT3 ndc;
    XMStoreFloat3(&ndc, projected);
    return {
        (ndc.x * 0.5f + 0.5f) * (float)vpW,
        (-ndc.y * 0.5f + 0.5f) * (float)vpH
    };
}

// ---- Update ----

void SelectionCircle::Update(float deltaTime)
{
    m_TotalTime += deltaTime;
}

// ---- Single draw (with optional batch management) ----

void SelectionCircle::Draw(const XMMATRIX& viewProj, bool manageBatch)
{
    if (!IsVisible() || !m_Renderer) return;

    if (manageBatch)
        m_Renderer->BeginUI();

    DrawCircleInternal(viewProj);

    if (manageBatch)
        m_Renderer->EndUI();
}

// ---- Batch draw (multiple circles, single BeginUI/EndUI) ----

void SelectionCircle::DrawBatch(Homec::Renderer::DX11Renderer* renderer,
                                const XMMATRIX& viewProj,
                                SelectionCircle* circles, int count)
{
    if (!renderer || count <= 0) return;

    bool anyVisible = false;
    for (int i = 0; i < count; i++)
    {
        if (circles[i].IsVisible())
        {
            anyVisible = true;
            break;
        }
    }
    if (!anyVisible) return;

    renderer->BeginUI();

    for (int i = 0; i < count; i++)
    {
        if (circles[i].IsVisible() && circles[i].m_Renderer)
            circles[i].DrawCircleInternal(viewProj);
    }

    renderer->EndUI();
}

// ---- Core rendering logic ----

void SelectionCircle::DrawCircleInternal(const XMMATRIX& viewProj)
{
    float h = m_Intensity;
    float cr = m_Settings.Color.x;
    float cg = m_Settings.Color.y;
    float cb = m_Settings.Color.z;

    XMFLOAT3 gp = m_Position;
    gp.y += 0.02f;  // small Y offset to avoid z-fighting with ground

    // Breathing animation
    float breathScale = 1.0f + m_Settings.PulseAmplitude *
        sinf(m_TotalTime * m_Settings.PulseSpeed);
    float R = m_Settings.Radius * breathScale;

    const int   SEG = 48;
    const float TWO_PI = 6.2831853f;

    // -------- Project center --------
    XMVECTOR centerClip = XMVector4Transform(
        XMVectorSet(gp.x, gp.y, gp.z, 1.0f), viewProj);
    float cw = XMVectorGetW(centerClip);
    if (cw < 0.01f) return;

    float cx = ( XMVectorGetX(centerClip) / cw * 0.5f + 0.5f) * (float)m_ViewportW;
    float cy = (-XMVectorGetY(centerClip) / cw * 0.5f + 0.5f) * (float)m_ViewportH;

    // -------- Project outer ring on XZ ground plane --------
    // All points share the same Y as entity feet → circle lies flat on the ground
    XMFLOAT2 outer[SEG];
    for (int i = 0; i < SEG; i++)
    {
        float angle = TWO_PI * (float)i / (float)SEG;
        float wx = gp.x + cosf(angle) * R;
        float wz = gp.z + sinf(angle) * R;

        XMVECTOR clip = XMVector4Transform(
            XMVectorSet(wx, gp.y, wz, 1.0f), viewProj);
        float w = XMVectorGetW(clip);
        if (w < 0.01f) { outer[i] = { cx, cy }; continue; }
        outer[i] = {
            ( XMVectorGetX(clip) / w * 0.5f + 0.5f) * (float)m_ViewportW,
            (-XMVectorGetY(clip) / w * 0.5f + 0.5f) * (float)m_ViewportH
        };
    }

    // Sanity check: skip if projected circle is too small / too large
    float dx0 = outer[0].x - cx, dy0 = outer[0].y - cy;
    float screenR = sqrtf(dx0 * dx0 + dy0 * dy0);
    if (screenR < 3.0f || screenR > 800.0f) return;

    // -------- Helpers --------
    // Interpolate between center and outer edge → concentric ground rings
    // s=0 → center, s=1 → outer edge
    auto groundPt = [&](int i, float s) -> XMFLOAT2 {
        return {
            cx + (outer[i].x - cx) * s,
            cy + (outer[i].y - cy) * s
        };
    };

    // Draw a ground-projected ring at given radius scale using line segments
    auto drawRing = [&](float scale, float r, float g, float b, float a, float thick) {
        if (a < 0.002f) return;
        for (int i = 0; i < SEG; i++)
        {
            int ni = (i + 1) % SEG;
            XMFLOAT2 p0 = groundPt(i, scale);
            XMFLOAT2 p1 = groundPt(ni, scale);
            m_Renderer->DrawLineUI(p0.x, p0.y, p1.x, p1.y, r, g, b, a, thick);
        }
    };

    // -------- 1) Soft outer glow — thick, transparent concentric rings --------
    for (int g = 0; g < 4; g++)
    {
        float t = (float)g / 3.0f;
        float scale = 1.25f - t * 0.25f;
        float a = h * 0.04f * (1.0f - t * 0.5f);
        drawRing(scale, cr, cg, cb, a, 5.0f - t * 2.5f);
    }

    // -------- 2) Ring glow layers — peak glow at ~55% radius --------
    int glowLayers = (std::min)(m_Settings.GlowLayers, 10);
    for (int g = 0; g < glowLayers; g++)
    {
        float t = (float)g / (float)(glowLayers - 1);
        float ringScale = 0.4f + 0.6f * t;

        float peakCenter = 0.55f;
        float dist = fabsf(t - peakCenter);
        float alphaFade = (std::max)(0.0f, 1.0f - dist * dist * 8.0f);
        float alpha = h * 0.10f * alphaFade;
        if (alpha < 0.002f) continue;

        float thickness = 2.5f * alphaFade + 0.5f;

        float wb = (1.0f - t) * 0.3f;
        float lr = cr + (1.0f - cr) * wb;
        float lg = cg + (1.0f - cg) * wb;
        float lb = cb + (1.0f - cb) * wb;

        drawRing(ringScale, lr, lg, lb, alpha, thickness);
    }

    // -------- 3) Crisp outline rings --------
    int ringCount = m_Settings.RingCount;
    for (int ri = 0; ri < ringCount; ri++)
    {
        float t = (float)ri / (float)((std::max)(1, ringCount - 1));
        float ringScale = 0.70f + 0.30f * t;
        float ringAlpha = h * (0.50f - t * 0.20f);
        float thickness = 1.8f - t * 0.6f;
        if (thickness < 0.5f) thickness = 0.5f;

        drawRing(ringScale, cr, cg, cb, ringAlpha, thickness);
    }

    // -------- 4) Rotating dashes — projected from XZ world plane --------
    float rotAngle = m_TotalTime * m_Settings.RotationSpeed;
    int dashCount = m_Settings.DashCount;
    float dashArc = TWO_PI / (float)dashCount * 0.35f;

    for (int d = 0; d < dashCount; d++)
    {
        float baseAngle = rotAngle + (float)d / (float)dashCount * TWO_PI;
        float shimmer = 0.7f + 0.3f * sinf(m_TotalTime * 4.0f + (float)d * 1.1f);
        float dashAlpha = h * 0.40f * shimmer;

        float da0 = baseAngle;
        float da1 = baseAngle + dashArc;
        const int dashSegs = 4;
        for (int s = 0; s < dashSegs; s++)
        {
            float sa = da0 + (da1 - da0) * (float)s / (float)dashSegs;
            float sb = da0 + (da1 - da0) * (float)(s + 1) / (float)dashSegs;

            XMFLOAT3 wp0 = { gp.x + cosf(sa) * R, gp.y, gp.z + sinf(sa) * R };
            XMFLOAT3 wp1 = { gp.x + cosf(sb) * R, gp.y, gp.z + sinf(sb) * R };
            XMFLOAT2 sp0 = WorldToScreen(wp0, viewProj, m_ViewportW, m_ViewportH);
            XMFLOAT2 sp1 = WorldToScreen(wp1, viewProj, m_ViewportW, m_ViewportH);

            m_Renderer->DrawLineUI(sp0.x, sp0.y, sp1.x, sp1.y,
                cr, cg, cb, dashAlpha, 2.0f);
        }
    }

    // -------- 5) Center glow — small projected dot --------
    if (m_Settings.EnableCenterGlow)
    {
        float dotAlpha = h * 0.08f * (0.8f + 0.2f * sinf(m_TotalTime * 4.0f));
        XMFLOAT2 edgePt = groundPt(0, 0.08f);
        float dotR = sqrtf((edgePt.x - cx) * (edgePt.x - cx) +
                           (edgePt.y - cy) * (edgePt.y - cy));
        if (dotR < 1.5f) dotR = 1.5f;
        m_Renderer->DrawFilledEllipseUI(cx, cy, dotR, dotR,
            1.0f, 1.0f, 0.9f, dotAlpha);
    }
}

} // namespace Homec::Engine
