#pragma once
#include <xaudio2.h>
#include <string>
#include <unordered_map>
#include <vector>

namespace Homec::Engine
{
    struct AudioClip
    {
        WAVEFORMATEX Format = {};
        std::vector<BYTE> Data;
    };

    class AudioSystem
    {
    public:
        static bool Initialize();
        static void Shutdown();

        // WAV dosyası yükle (isimle erişim için)
        static bool LoadSound(const std::string& name, const std::wstring& filePath);

        // Yüklü clip'e erişim
        static AudioClip* GetClip(const std::string& name);

        // Source voice oluştur (AudioComponent kullanır)
        static IXAudio2SourceVoice* CreateSourceVoice(const WAVEFORMATEX& format);

        static IXAudio2* GetEngine() { return s_XAudio2; }

        // Tum sesleri durdur (harita degisimi icin)
        static void StopAll();

        // Master volume control (0.0 - 1.0)
        static void  SetMasterVolume(float volume01);
        static float GetMasterVolume();

    private:
        static IXAudio2* s_XAudio2;
        static IXAudio2MasteringVoice* s_MasterVoice;
        static std::unordered_map<std::string, AudioClip> s_Clips;

        // Basit WAV dosyası parse
        static bool LoadWav(const std::wstring& filePath, AudioClip& outClip);

        // Media Foundation ile MP3/WMA/AAC decode → PCM
        static bool LoadCompressed(const std::wstring& filePath, AudioClip& outClip);
    };
}
