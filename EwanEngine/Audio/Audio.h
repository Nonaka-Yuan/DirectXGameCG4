#pragma once
#include <wrl.h>
#include <xaudio2.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <cstdint>
#include <string>

#pragma comment(lib, "Mf.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "Mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")

namespace EwanEngine {
    class Audio {
    public:
        // 音声データ
        struct SoundData {
            WAVEFORMATEX wfex;
            BYTE* pBuffer;
            unsigned int bufferSize;
        };

        static Audio* GetInstance();

        void Initialize();
        void Finalize();

        // 音声ファイルの読み込み(WAV/MP3など、MediaFoundationが対応する形式)
        SoundData SoundLoadWave(const char* filename);

        // 音声データの解放
        void SoundUnload(SoundData* soundData);

        // 音声再生
        void SoundPlayWave(const SoundData& soundData);

    private:
        Audio() = default;
        ~Audio() = default;
        Audio(const Audio&) = delete;
        Audio& operator=(const Audio&) = delete;

        // マルチバイト文字列(UTF-8)をワイド文字列に変換
        static std::wstring ConvertString(const std::string& str);

        Microsoft::WRL::ComPtr<IXAudio2> xAudio2_;
        IXAudio2MasteringVoice* masterVoice_ = nullptr;
    };
}