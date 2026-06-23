#pragma once
#include <xaudio2.h>
#include <string>
#include "Component.h"

namespace Homec::Engine
{
    class AudioComponent : public Component
    {
    public:
        AudioComponent() = default;
        ~AudioComponent();

        // Ayarlar
        std::string SoundName;
        bool  IsLooping = false;
        float Volume    = 1.0f;

        // Kontrol
        void Play();
        void Stop();
        void Pause();
        void Resume();

        bool IsPlaying() const { return m_IsPlaying; }

    private:
        IXAudio2SourceVoice* m_Voice = nullptr;
        bool m_IsPlaying = false;
        bool m_IsPaused  = false;

        void EnsureVoice();
    };
}
