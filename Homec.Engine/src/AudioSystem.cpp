#include "Homec/Engine/AudioSystem.h"
#include <Windows.h>
#include <fstream>
#include <algorithm>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#pragma comment(lib, "xaudio2.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")

using namespace Homec::Engine;

IXAudio2*                                       AudioSystem::s_XAudio2      = nullptr;
IXAudio2MasteringVoice*                         AudioSystem::s_MasterVoice  = nullptr;
std::unordered_map<std::string, AudioClip>      AudioSystem::s_Clips;

bool AudioSystem::Initialize()
{
    OutputDebugStringA("[AudioSystem] Initialize basladi...\n");

    // Media Foundation baslatma (MP3 decode icin)
    HRESULT hr = MFStartup(MF_VERSION);
    if (FAILED(hr))
        OutputDebugStringA("[AudioSystem] MFStartup basarisiz! MP3 destegi calismayabilir.\n");
    else
        OutputDebugStringA("[AudioSystem] Media Foundation baslatildi.\n");

    hr = XAudio2Create(&s_XAudio2, 0, XAUDIO2_DEFAULT_PROCESSOR);
    if (FAILED(hr))
    {
        OutputDebugStringA("[AudioSystem] XAudio2Create basarisiz!\n");
        return false;
    }

    hr = s_XAudio2->CreateMasteringVoice(&s_MasterVoice);
    if (FAILED(hr))
    {
        OutputDebugStringA("[AudioSystem] MasteringVoice olusturulamadi!\n");
        s_XAudio2->Release();
        s_XAudio2 = nullptr;
        return false;
    }

    OutputDebugStringA("[AudioSystem] Basariyla baslatildi.\n");
    return true;
}

void AudioSystem::Shutdown()
{
    s_Clips.clear();

    if (s_MasterVoice)
    {
        s_MasterVoice->DestroyVoice();
        s_MasterVoice = nullptr;
    }

    if (s_XAudio2)
    {
        s_XAudio2->Release();
        s_XAudio2 = nullptr;
    }

    MFShutdown();

    OutputDebugStringA("[AudioSystem] Kapatildi.\n");
}

void AudioSystem::StopAll()
{
    // XAudio2 engine'i varsa tum islem kuyruklarini durdur ve temizle
    if (s_XAudio2)
    {
        s_XAudio2->StopEngine();
        s_XAudio2->StartEngine();
    }
    OutputDebugStringA("[AudioSystem] Tum sesler durduruldu.\n");
}

void AudioSystem::SetMasterVolume(float volume01)
{
    if (volume01 < 0.0f) volume01 = 0.0f;
    if (volume01 > 1.0f) volume01 = 1.0f;
    if (s_MasterVoice)
        s_MasterVoice->SetVolume(volume01);
}

float AudioSystem::GetMasterVolume()
{
    float vol = 1.0f;
    if (s_MasterVoice)
        s_MasterVoice->GetVolume(&vol);
    return vol;
}

bool AudioSystem::LoadSound(const std::string& name, const std::wstring& filePath)
{
    OutputDebugStringA(("[AudioSystem] LoadSound: " + name + "\n").c_str());

    AudioClip clip;

    // Dosya var mi kontrol
    DWORD attr = GetFileAttributesW(filePath.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES)
    {
        OutputDebugStringA(("[AudioSystem] Dosya bulunamadi: " + name + "\n").c_str());
        return false;
    }

    // Uzantiyi belirle
    std::wstring ext = filePath.substr(filePath.find_last_of(L'.'));
    std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);

    bool ok = false;
    if (ext == L".wav")
        ok = LoadWav(filePath, clip);
    else if (ext == L".mp3" || ext == L".wma" || ext == L".aac" || ext == L".flac")
        ok = LoadCompressed(filePath, clip);
    else
    {
        OutputDebugStringA(("[AudioSystem] Desteklenmeyen format: " + name + "\n").c_str());
        return false;
    }

    if (!ok)
    {
        OutputDebugStringA(("[AudioSystem] Decode basarisiz: " + name + "\n").c_str());
        return false;
    }

    s_Clips[name] = std::move(clip);
    OutputDebugStringA(("[AudioSystem] Ses yuklendi: " + name + " (" + std::to_string(s_Clips[name].Data.size()) + " bytes)\n").c_str());
    return true;
}

AudioClip* AudioSystem::GetClip(const std::string& name)
{
    auto it = s_Clips.find(name);
    if (it != s_Clips.end())
        return &it->second;
    return nullptr;
}

IXAudio2SourceVoice* AudioSystem::CreateSourceVoice(const WAVEFORMATEX& format)
{
    if (!s_XAudio2) return nullptr;

    IXAudio2SourceVoice* voice = nullptr;
    HRESULT hr = s_XAudio2->CreateSourceVoice(&voice, &format);
    if (FAILED(hr))
    {
        OutputDebugStringA("[AudioSystem] SourceVoice olusturulamadi!\n");
        return nullptr;
    }
    return voice;
}

// --- Basit RIFF/WAV parser ---
bool AudioSystem::LoadWav(const std::wstring& filePath, AudioClip& outClip)
{
    std::ifstream file(filePath, std::ios::binary);
    if (!file.is_open())
    {
        OutputDebugStringA("[AudioSystem] WAV dosyasi acilamadi!\n");
        return false;
    }

    // RIFF header
    char riffHeader[4];
    file.read(riffHeader, 4);
    if (std::strncmp(riffHeader, "RIFF", 4) != 0)
        return false;

    uint32_t fileSize = 0;
    file.read(reinterpret_cast<char*>(&fileSize), 4);

    char waveHeader[4];
    file.read(waveHeader, 4);
    if (std::strncmp(waveHeader, "WAVE", 4) != 0)
        return false;

    // Chunk okuma
    bool fmtFound = false;
    bool dataFound = false;

    while (file.good() && !(fmtFound && dataFound))
    {
        char chunkId[4];
        file.read(chunkId, 4);
        if (!file.good()) break;

        uint32_t chunkSize = 0;
        file.read(reinterpret_cast<char*>(&chunkSize), 4);
        if (!file.good()) break;

        if (std::strncmp(chunkId, "fmt ", 4) == 0)
        {
            // Format chunk — en az 16 byte
            uint16_t audioFormat = 0, numChannels = 0, blockAlign = 0, bitsPerSample = 0;
            uint32_t sampleRate = 0, byteRate = 0;

            file.read(reinterpret_cast<char*>(&audioFormat), 2);
            file.read(reinterpret_cast<char*>(&numChannels), 2);
            file.read(reinterpret_cast<char*>(&sampleRate), 4);
            file.read(reinterpret_cast<char*>(&byteRate), 4);
            file.read(reinterpret_cast<char*>(&blockAlign), 2);
            file.read(reinterpret_cast<char*>(&bitsPerSample), 2);

            outClip.Format.wFormatTag      = audioFormat;
            outClip.Format.nChannels       = numChannels;
            outClip.Format.nSamplesPerSec  = sampleRate;
            outClip.Format.nAvgBytesPerSec = byteRate;
            outClip.Format.nBlockAlign     = blockAlign;
            outClip.Format.wBitsPerSample  = bitsPerSample;
            outClip.Format.cbSize          = 0;

            // Kalan ekstra byte'ları atla
            if (chunkSize > 16)
                file.seekg(chunkSize - 16, std::ios::cur);

            fmtFound = true;
        }
        else if (std::strncmp(chunkId, "data", 4) == 0)
        {
            outClip.Data.resize(chunkSize);
            file.read(reinterpret_cast<char*>(outClip.Data.data()), chunkSize);
            dataFound = true;
        }
        else
        {
            // Bilinmeyen chunk — atla
            file.seekg(chunkSize, std::ios::cur);
        }
    }

    return fmtFound && dataFound && !outClip.Data.empty();
}

// --- Media Foundation MP3/WMA/AAC/FLAC → PCM decoder ---
bool AudioSystem::LoadCompressed(const std::wstring& filePath, AudioClip& outClip)
{
    IMFSourceReader* reader = nullptr;
    HRESULT hr = MFCreateSourceReaderFromURL(filePath.c_str(), nullptr, &reader);
    if (FAILED(hr))
    {
        OutputDebugStringA("[AudioSystem] MF SourceReader olusturulamadi!\n");
        return false;
    }

    // Decode hedefi: PCM
    IMFMediaType* pcmType = nullptr;
    MFCreateMediaType(&pcmType);
    pcmType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    pcmType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
    pcmType->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    pcmType->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
    pcmType->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 44100);

    hr = reader->SetCurrentMediaType(
        static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM),
        nullptr, pcmType);
    pcmType->Release();

    if (FAILED(hr))
    {
        OutputDebugStringA("[AudioSystem] PCM media type atanamadi!\n");
        reader->Release();
        return false;
    }

    // Gercek output formatini al
    IMFMediaType* outputType = nullptr;
    hr = reader->GetCurrentMediaType(
        static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM),
        &outputType);
    if (FAILED(hr))
    {
        reader->Release();
        return false;
    }

    UINT32 channels = 0, sampleRate = 0, bitsPerSample = 0;
    outputType->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels);
    outputType->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &sampleRate);
    outputType->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &bitsPerSample);
    outputType->Release();

    UINT32 blockAlign = channels * (bitsPerSample / 8);

    outClip.Format.wFormatTag      = WAVE_FORMAT_PCM;
    outClip.Format.nChannels       = static_cast<WORD>(channels);
    outClip.Format.nSamplesPerSec  = sampleRate;
    outClip.Format.wBitsPerSample  = static_cast<WORD>(bitsPerSample);
    outClip.Format.nBlockAlign     = static_cast<WORD>(blockAlign);
    outClip.Format.nAvgBytesPerSec = sampleRate * blockAlign;
    outClip.Format.cbSize          = 0;

    // PCM verisini oku
    outClip.Data.clear();

    while (true)
    {
        DWORD flags = 0;
        IMFSample* sample = nullptr;

        hr = reader->ReadSample(
            static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM),
            0, nullptr, &flags, nullptr, &sample);

        if (FAILED(hr) || (flags & MF_SOURCE_READERF_ENDOFSTREAM))
        {
            if (sample) sample->Release();
            break;
        }

        if (sample)
        {
            IMFMediaBuffer* buffer = nullptr;
            sample->ConvertToContiguousBuffer(&buffer);

            BYTE* data = nullptr;
            DWORD length = 0;
            buffer->Lock(&data, nullptr, &length);

            size_t oldSize = outClip.Data.size();
            outClip.Data.resize(oldSize + length);
            memcpy(outClip.Data.data() + oldSize, data, length);

            buffer->Unlock();
            buffer->Release();
            sample->Release();
        }
    }

    reader->Release();

    if (outClip.Data.empty())
    {
        OutputDebugStringA("[AudioSystem] Compressed dosyadan veri okunamadi!\n");
        return false;
    }

    return true;
}
