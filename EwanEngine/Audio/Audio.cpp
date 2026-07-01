#include "Audio.h"
#include <cassert>
#include <vector>
#include <Windows.h>

namespace EwanEngine {
    Audio* Audio::GetInstance() {
        static Audio instance;
        return &instance;
    }

    std::wstring Audio::ConvertString(const std::string& str) {
        if (str.empty()) {
            return std::wstring();
        }

        int sizeNeeded = MultiByteToWideChar(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), nullptr, 0);
        if (sizeNeeded == 0) {
            return std::wstring();
        }

        std::wstring result(sizeNeeded, 0);
        MultiByteToWideChar(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), result.data(), sizeNeeded);
        return result;
    }

    void Audio::Initialize() {
        // COMの初期化
        HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        assert(SUCCEEDED(hr));

        // MediaFoundationの初期化
        hr = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);
        assert(SUCCEEDED(hr));

        // XAudio2の初期化
        hr = XAudio2Create(&xAudio2_, 0, XAUDIO2_DEFAULT_PROCESSOR);
        assert(SUCCEEDED(hr));

        hr = xAudio2_->CreateMasteringVoice(&masterVoice_);
        assert(SUCCEEDED(hr));
    }

    void Audio::Finalize() {
        xAudio2_.Reset();

        // MediaFoundation/COMの終了
        MFShutdown();
        CoUninitialize();
    }

    Audio::SoundData Audio::SoundLoadWave(const char* filename) {
        HRESULT hr;

        // ファイルパスをワイド文字列に変換(MFCreateSourceReaderFromURLはLPCWSTRを要求するため)
        std::wstring filePath = ConvertString(filename);

        // 1. ソースリーダーの作成
        IMFSourceReader* pMFSourceReader = nullptr;
        hr = MFCreateSourceReaderFromURL(filePath.c_str(), nullptr, &pMFSourceReader);
        assert(SUCCEEDED(hr));

        // 2. PCM形式で読み込むようにメディアタイプを指定
        IMFMediaType* pMFMediaType = nullptr;
        hr = MFCreateMediaType(&pMFMediaType);
        assert(SUCCEEDED(hr));

        hr = pMFMediaType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        assert(SUCCEEDED(hr));

        hr = pMFMediaType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
        assert(SUCCEEDED(hr));

        hr = pMFSourceReader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, pMFMediaType);
        assert(SUCCEEDED(hr));

        pMFMediaType->Release();
        pMFMediaType = nullptr;

        // 3. 実際に設定されたメディアタイプを取得
        hr = pMFSourceReader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, &pMFMediaType);
        assert(SUCCEEDED(hr));

        // 4. メディアタイプからWAVEFORMATEXを生成
        WAVEFORMATEX* waveFormat = nullptr;
        hr = MFCreateWaveFormatExFromMFMediaType(pMFMediaType, &waveFormat, nullptr);
        assert(SUCCEEDED(hr));

        // 5. サンプルを最後まで読み込んでデータを蓄積
        std::vector<BYTE> mediaData;
        while (true) {
            IMFSample* pMFSample = nullptr;
            DWORD dwStreamFlags = 0;
            hr = pMFSourceReader->ReadSample(MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, nullptr, &dwStreamFlags, nullptr, &pMFSample);
            assert(SUCCEEDED(hr));

            if (dwStreamFlags & MF_SOURCE_READERF_ENDOFSTREAM) {
                break;
            }

            IMFMediaBuffer* pMFMediaBuffer = nullptr;
            hr = pMFSample->ConvertToContiguousBuffer(&pMFMediaBuffer);
            assert(SUCCEEDED(hr));

            BYTE* pBuffer = nullptr;
            DWORD cbCurrentLength = 0;
            hr = pMFMediaBuffer->Lock(&pBuffer, nullptr, &cbCurrentLength);
            assert(SUCCEEDED(hr));

            size_t offset = mediaData.size();
            mediaData.resize(offset + cbCurrentLength);
            memcpy(mediaData.data() + offset, pBuffer, cbCurrentLength);

            pMFMediaBuffer->Unlock();
            pMFMediaBuffer->Release();
            pMFSample->Release();
        }

        // 6. 戻り値の作成(データはこの先も保持し続けるためコピーする)
        SoundData soundData = {};
        soundData.wfex = *waveFormat;
        soundData.bufferSize = static_cast<unsigned int>(mediaData.size());
        soundData.pBuffer = new BYTE[soundData.bufferSize];
        memcpy(soundData.pBuffer, mediaData.data(), soundData.bufferSize);

        // 7. 後始末
        CoTaskMemFree(waveFormat);
        pMFMediaType->Release();
        pMFSourceReader->Release();

        return soundData;
    }

    void Audio::SoundUnload(SoundData* soundData) {
        delete[] soundData->pBuffer;
        soundData->pBuffer = nullptr;
        soundData->bufferSize = 0;
        soundData->wfex = {};
    }

    void Audio::SoundPlayWave(const SoundData& soundData) {
        HRESULT hr;
        IXAudio2SourceVoice* pSourceVoice = nullptr;
        hr = xAudio2_->CreateSourceVoice(&pSourceVoice, &soundData.wfex);
        assert(SUCCEEDED(hr));

        XAUDIO2_BUFFER buf = {};
        buf.pAudioData = soundData.pBuffer;
        buf.AudioBytes = soundData.bufferSize;
        buf.Flags = XAUDIO2_END_OF_STREAM;

        hr = pSourceVoice->SubmitSourceBuffer(&buf);
        hr = pSourceVoice->Start(0);
    }
}// namespace EwanEngine