#include "Homec/Engine/LoadingManager.h"

#include <algorithm>
#include <cmath>

namespace Homec { namespace Engine {

    static float Clamp01(float v)
    {
        if (v < 0.0f) return 0.0f;
        if (v > 1.0f) return 1.0f;
        return v;
    }

    static float Lerp(float a, float b, float t)
    {
        return a + (b - a) * t;
    }

    void LoadingManager::Begin(int totalSteps)
    {
        m_Active          = true;
        m_TotalSteps      = totalSteps;
        m_CompletedSteps  = 0;
        m_RealProgress    = 0.0f;
        m_FakeProgress    = 0.0f;
        m_DisplayProgress = 0.0f;
        m_Elapsed         = 0.0f;
        m_Status.clear();
        m_PrevStatus.clear();
        m_StageProgress   = 0.0f;
        m_StageCompleting = false;
    }

    void LoadingManager::End()
    {
        m_Active = false;
    }

    void LoadingManager::CompleteStep(const std::string& label)
    {
        if (m_TotalSteps <= 0)
            return;

        m_CompletedSteps = std::min(m_CompletedSteps + 1, m_TotalSteps);
        float r = static_cast<float>(m_CompletedSteps) /
                  static_cast<float>(m_TotalSteps);
        SetRealProgress(r);
        if (!label.empty())
            m_Status = label;
    }

    void LoadingManager::SetRealProgress(float p)
    {
        p = Clamp01(p);
        // Monotonic: never go backward.
        if (p > m_RealProgress)
            m_RealProgress = p;
    }

    void LoadingManager::SetStatus(const std::string& text)
    {
        // Stage change: reset the bar back to 0 so each phase (terrain,
        // character, objects, portal, bgm...) gets its own 0 -> 100
        // animation cycle exactly as the user requested.
        if (!text.empty() && text != m_Status)
        {
            m_PrevStatus      = m_Status;
            m_Status          = text;
            m_StageProgress   = 0.0f;
            m_DisplayProgress = 0.0f;
        }
    }

    void LoadingManager::Tick(float deltaTime)
    {
        if (!m_Active)
            return;

        if (deltaTime < 0.0f) deltaTime = 0.0f;
        if (deltaTime > 0.1f) deltaTime = 0.1f; // clamp large hitches
        m_Elapsed += deltaTime;

        // Per-stage bar: every status label animates its own 0 -> 100 over
        // `m_StageDuration` seconds. When the bar reaches 100% the next
        // real stage is allowed to run (see ShouldAdvanceReal) which then
        // pushes a new status and resets the bar to 0.
        float stageStep = (m_StageDuration > 0.0001f)
            ? deltaTime / m_StageDuration
            : 1.0f;
        m_StageProgress += stageStep;
        if (m_StageProgress > 1.0f) m_StageProgress = 1.0f;
        if (m_StageProgress < 0.0f) m_StageProgress = 0.0f;

        // Smoothly follow stage progress (small ease for a nicer feel).
        float target = m_StageProgress;
        float t = 1.0f - std::exp(-deltaTime * m_EaseSpeed);
        m_DisplayProgress = Lerp(m_DisplayProgress, target, t);

        if (m_DisplayProgress < 0.0f) m_DisplayProgress = 0.0f;
        if (m_DisplayProgress > 1.0f) m_DisplayProgress = 1.0f;
    }

    int LoadingManager::GetDisplayPercent() const
    {
        int p = static_cast<int>(m_DisplayProgress * 100.0f + 0.5f);
        if (p < 0)   p = 0;
        if (p > 100) p = 100;
        return p;
    }

    bool LoadingManager::IsFinished() const
    {
        // Real pipeline must be done AND the final stage bar must have
        // reached 100% (so the user sees a full 0 -> 100 fill for the last
        // label too). Minimum total duration is still respected.
        return m_RealProgress   >= 1.0f
            && m_Elapsed        >= m_MinDuration
            && m_DisplayProgress >= 0.995f
            && m_StageProgress  >= 0.999f;
    }

    bool LoadingManager::ShouldAdvanceReal(float /*slack*/) const
    {
        // The next real stage is only allowed to run once the current
        // stage bar has animated all the way to 100%. That way every
        // status label gets its own visible 0 -> 100 cycle.
        return m_StageProgress >= 0.999f;
    }

}} // namespace Homec::Engine
