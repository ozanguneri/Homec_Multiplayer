#pragma once

#include <string>

namespace Homec { namespace Engine {

    // Hybrid loading screen UX driver.
    //
    // Real asset loading (models, textures, shaders, terrain, animations) is
    // performed by the individual systems (e.g. MapManager state machine).
    // Those systems push their progress into this manager via SetRealProgress
    // or CompleteStep. The manager then produces a smooth, monotonic,
    // minimum-duration "displayProgress" suitable for a progress bar.
    //
    // Guarantees:
    //   * displayProgress starts at 0 and never decreases
    //   * displayProgress fills smoothly even if real progress jumps to 1.0
    //   * total perceived loading time is at least kMinDurationSeconds
    //   * a short ease-out finish animates the last ~10% to 100%
    class LoadingManager
    {
    public:
        LoadingManager() = default;

        // Start a new loading session. totalSteps is optional; when > 0 you
        // can drive realProgress via CompleteStep() instead of SetRealProgress.
        void Begin(int totalSteps = 0);

        // Mark the session as stopped. Does not reset progress values so the
        // UI can still render the last frame (100%).
        void End();

        // Report granular step completion (optional). Requires totalSteps > 0.
        void CompleteStep(const std::string& label = {});

        // Report aggregated real progress [0..1].
        void SetRealProgress(float p);

        // Update the visible status text (e.g. "Loading shaders...").
        void SetStatus(const std::string& text);

        // Advance display progress. Call once per frame while loading.
        void Tick(float deltaTime);

        // UI accessors
        bool   IsActive() const        { return m_Active; }
        float  GetRealProgress() const { return m_RealProgress; }
        float  GetDisplayProgress() const { return m_DisplayProgress; }
        int    GetDisplayPercent() const;
        const std::string& GetStatus() const { return m_Status; }
        float  GetElapsed() const      { return m_Elapsed; }

        // True once realProgress == 1, minimum duration elapsed, and the
        // display bar has reached 100%. The caller should then End() and
        // transition to the next scene.
        bool   IsFinished() const;

        // Tuning knobs (safe to change at runtime).
        void   SetMinDuration(float seconds) { m_MinDuration = seconds; }
        void   SetFillRate(float perSecond)  { m_FillRate    = perSecond; }
        void   SetEaseSpeed(float s)         { m_EaseSpeed   = s; }
        void   SetStageDuration(float s)     { m_StageDuration = s; }

        // Throttling helper: returns true if the real-loading pipeline is
        // allowed to advance another step this frame. Used to keep the
        // displayed bar in sync with actual stage labels so every phase name
        // (terrain, character, objects, portal, bgm, ...) is visible for a
        // readable moment even if the backing work is instant.
        bool   ShouldAdvanceReal(float slack = 0.03f) const;

    private:
        bool        m_Active         = false;
        int         m_TotalSteps     = 0;
        int         m_CompletedSteps = 0;
        float       m_RealProgress   = 0.0f;
        float       m_FakeProgress   = 0.0f; // grows at a bounded rate
        float       m_DisplayProgress= 0.0f; // visible bar value
        float       m_Elapsed        = 0.0f;
        std::string m_Status;
        std::string m_PrevStatus;       // last status text, used to detect stage changes
        float       m_StageProgress  = 0.0f; // 0..1 progress of current stage label
        bool        m_StageCompleting = false; // real load done, finishing last bar

        // Tuning
        float m_MinDuration   = 2.5f;  // minimum total loading screen time
        float m_FillRate      = 0.35f; // legacy (unused in per-stage mode)
        float m_EaseSpeed     = 2.5f;  // catch-up / ease-out speed
        float m_StageDuration = 0.8f;  // seconds each stage takes to fill 0 -> 100
    };

}} // namespace Homec::Engine
