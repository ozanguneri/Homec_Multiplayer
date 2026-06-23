#include "Homec/Engine/AudioComponent.h"
#include "Homec/Engine/AudioSystem.h"
#include <Windows.h>

using namespace Homec::Engine;

AudioComponent::~AudioComponent()
{
    if (m_Voice)
    {
        m_Voice->Stop();
        m_Voice->DestroyVoice();
        m_Voice = nullptr;
    }
}

void AudioComponent::EnsureVoice()
{
    if (m_Voice) return;

    auto* clip = AudioSystem::GetClip(SoundName);
    if (!clip) return;

    m_Voice = AudioSystem::CreateSourceVoice(clip->Format);
}

void AudioComponent::Play()
{
    OutputDebugStringA(("[AudioComponent] Play: " + SoundName + "\n").c_str());

    auto* clip = AudioSystem::GetClip(SoundName);
    if (!clip)
    {
        OutputDebugStringA(("[AudioComponent] Clip bulunamadi: " + SoundName + "\n").c_str());
        return;
    }

    EnsureVoice();
    if (!m_Voice)
    {
        OutputDebugStringA("[AudioComponent] SourceVoice olusturulamadi!\n");
        return;
    }

    // Mevcut buffer'ı temizle
    m_Voice->Stop();
    m_Voice->FlushSourceBuffers();

    // Buffer hazırla
    XAUDIO2_BUFFER buffer = {};
    buffer.AudioBytes = static_cast<UINT32>(clip->Data.size());
    buffer.pAudioData = clip->Data.data();
    buffer.Flags      = XAUDIO2_END_OF_STREAM;

    if (IsLooping)
        buffer.LoopCount = XAUDIO2_LOOP_INFINITE;

    HRESULT hr = m_Voice->SubmitSourceBuffer(&buffer);
    if (FAILED(hr))
    {
        OutputDebugStringA("[AudioComponent] SubmitSourceBuffer basarisiz!\n");
        return;
    }

    m_Voice->SetVolume(Volume);
    m_Voice->Start();
    m_IsPlaying = true;
    m_IsPaused = false;

    OutputDebugStringA(("[AudioComponent] Ses caliniyor: " + SoundName + "\n").c_str());
}

void AudioComponent::Stop()
{
    if (m_Voice)
    {
        m_Voice->Stop();
        m_Voice->FlushSourceBuffers();
    }
    m_IsPlaying = false;
    m_IsPaused = false;
}

void AudioComponent::Pause()
{
    if (m_Voice && m_IsPlaying && !m_IsPaused)
    {
        m_Voice->Stop();
        m_IsPaused = true;
    }
}

void AudioComponent::Resume()
{
    if (m_Voice && m_IsPaused)
    {
        m_Voice->Start();
        m_IsPaused = false;
    }
}
