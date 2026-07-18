#include "Audio.h"
#include <cassert>
#include <vector>
#include <Windows.h>

namespace EwanEngine {

    // シングルトンインスタンスの取得
    Audio* Audio::GetInstance() {
        static Audio instance;
        return &instance;
    }

    // 文字列変換（UTF-8 -> ワイド文字列）
    std::wstring Audio::ConvertString(const std::string& str) {
        if (str.empty()) {
            return std::wstring();
        }

        // 変換後に必要となるバッファサイズを事前に計算
        int sizeNeeded = MultiByteToWideChar(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), nullptr, 0);
        if (sizeNeeded == 0) {
            return std::wstring();
        }

        std::wstring result(sizeNeeded, 0);
        MultiByteToWideChar(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), result.data(), sizeNeeded);
        return result;
    }

    // オーディオシステムの初期化
    void Audio::Initialize() {
        // 1. COMの初期化（マルチスレッドアパートメントとして初期化）
        HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        assert(SUCCEEDED(hr));

        // 2. MediaFoundationの初期化（ネットワークソケット無効モード）
        hr = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);
        assert(SUCCEEDED(hr));

        // 3. XAudio2エンジンのインスタンス生成
        hr = XAudio2Create(&xAudio2_, 0, XAUDIO2_DEFAULT_PROCESSOR);
        assert(SUCCEEDED(hr));

        // 4. 最終出力を司るマスタリングボイス（スピーカーへの最終経路）の作成
        hr = xAudio2_->CreateMasteringVoice(&masterVoice_);
        assert(SUCCEEDED(hr));
    }

    // オーディオシステムの終了処理
    void Audio::Finalize() {
        // 再生中に終了を迎えた場合に備え、残っているソースボイスを強制的に破棄
        for (VoiceCallback* callback : activeVoices_) {
            if (callback->voice) {
                callback->voice->Stop(0);
                callback->voice->DestroyVoice();
            }
            delete callback;
        }
        activeVoices_.clear();

        // マスターボイスを明示的に破棄
        if (masterVoice_) {
            masterVoice_->DestroyVoice();
            masterVoice_ = nullptr;
        }

        // ComPtrの参照をリセット（上記ボイス群を先に安全に破棄した後で解放する）
        xAudio2_.Reset();

        // MediaFoundationおよびCOMの終了手続き
        MFShutdown();
        CoUninitialize();
    }

    // 各種音声ファイルの読み込みとPCMデコード
    Audio::SoundData Audio::SoundLoadWave(const char* filename) {
        HRESULT hr;

        // ファイルパスをワイド文字列に変換 (MediaFoundationのURL指定関数がLPCWSTRを要求するため)
        std::wstring filePath = ConvertString(filename);

        // 1. メディアファイルを読み込むためのソースリーダーを作成
        IMFSourceReader* pMFSourceReader = nullptr;
        hr = MFCreateSourceReaderFromURL(filePath.c_str(), nullptr, &pMFSourceReader);
        assert(SUCCEEDED(hr));

        // 2. 任意の圧縮形式（MP3など）をPCM（生波形データ）形式でデコードして読み込むようメディアタイプを設定
        IMFMediaType* pMFMediaType = nullptr;
        hr = MFCreateMediaType(&pMFMediaType);
        assert(SUCCEEDED(hr));

        hr = pMFMediaType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        assert(SUCCEEDED(hr));

        hr = pMFMediaType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
        assert(SUCCEEDED(hr));

        // 最初のオーディオスリームに対して上記メディアタイプを強制指定
        hr = pMFSourceReader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, pMFMediaType);
        assert(SUCCEEDED(hr));

        pMFMediaType->Release();
        pMFMediaType = nullptr;

        // 3. リーダーによって実際に確定・適合された変換後のメディアタイプを取得
        hr = pMFSourceReader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, &pMFMediaType);
        assert(SUCCEEDED(hr));

        // 4. 適合メディアタイプから伝統的なWAVEFORMATEX構造体へと波形情報をパース・生成
        WAVEFORMATEX* waveFormat = nullptr;
        hr = MFCreateWaveFormatExFromMFMediaType(pMFMediaType, &waveFormat, nullptr);
        assert(SUCCEEDED(hr));

        // 5. ストリームからサンプル（音声の断片バッファ）をファイルの終端までループ読み込みし、動的配列に蓄積
        std::vector<BYTE> mediaData;
        while (true) {
            IMFSample* pMFSample = nullptr;
            DWORD dwStreamFlags = 0;
            hr = pMFSourceReader->ReadSample(MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, nullptr, &dwStreamFlags, nullptr, &pMFSample);
            assert(SUCCEEDED(hr));

            // ファイルの終端（End Of Stream）に達したらデコードループを抜ける
            if (dwStreamFlags & MF_SOURCE_READERF_ENDOFSTREAM) {
                break;
            }

            // サンプルから連続した単一バッファへ変換
            IMFMediaBuffer* pMFMediaBuffer = nullptr;
            hr = pMFSample->ConvertToContiguousBuffer(&pMFMediaBuffer);
            assert(SUCCEEDED(hr));

            // バッファのメモリロックを行い、生ポインタと現在の書き込みサイズを取得
            BYTE* pBuffer = nullptr;
            DWORD cbCurrentLength = 0;
            hr = pMFMediaBuffer->Lock(&pBuffer, nullptr, &cbCurrentLength);
            assert(SUCCEEDED(hr));

            // 一時動的配列の末尾を拡張し、デコードデータをコピー
            size_t offset = mediaData.size();
            mediaData.resize(offset + cbCurrentLength);
            memcpy(mediaData.data() + offset, pBuffer, cbCurrentLength);

            // ロックの解除と一時サンプルの解放
            pMFMediaBuffer->Unlock();
            pMFMediaBuffer->Release();
            pMFSample->Release();
        }

        // 6. 永続管理用となる戻り値の作成（ローカル配列データをヒープメモリへディープコピー）
        SoundData soundData = {};
        size_t formatSize = sizeof(WAVEFORMATEX) + waveFormat->cbSize;
        memcpy(&soundData.wfex, waveFormat, formatSize);
        soundData.bufferSize = static_cast<unsigned int>(mediaData.size());
        soundData.pBuffer = new BYTE[soundData.bufferSize];
        memcpy(soundData.pBuffer, mediaData.data(), soundData.bufferSize);

        // 7. ロードに使用したMediaFoundationの一時オブジェクトの後始末
        CoTaskMemFree(waveFormat);
        pMFMediaType->Release();
        pMFSourceReader->Release();

        return soundData;
    }

    // 音生バッファの明示的解放
    void Audio::SoundUnload(SoundData* soundData) {
        delete[] soundData->pBuffer;
        soundData->pBuffer = nullptr;
        soundData->bufferSize = 0;
        soundData->wfex = {};
    }

    // 音声の再生リクエスト
    void Audio::SoundPlayWave(const SoundData& soundData) {
        HRESULT hr;
        IXAudio2SourceVoice* pSourceVoice = nullptr;

        // 再生終了を検知するためのコールバックを生成（破棄はUpdate()側で行う）
        VoiceCallback* callback = new VoiceCallback();

        // 音声の波形フォーマットに基づき、専用のソースボイス（再生用インスタンス）を生成
        hr = xAudio2_->CreateSourceVoice(&pSourceVoice, &soundData.wfex.Format, 0,
            XAUDIO2_DEFAULT_FREQ_RATIO, callback);
        assert(SUCCEEDED(hr));

        callback->voice = pSourceVoice;
        activeVoices_.push_back(callback);

        // XAudio2用バッファ送信構造体のセットアップ
        XAUDIO2_BUFFER buf = {};
        buf.pAudioData = soundData.pBuffer;
        buf.AudioBytes = soundData.bufferSize;
        buf.Flags = XAUDIO2_END_OF_STREAM; // 単発ストリームの終端フラグ

        // 再生用ボイスに音声バッファを送信し、即座に発音開始
        hr = pSourceVoice->SubmitSourceBuffer(&buf);
        assert(SUCCEEDED(hr));
        hr = pSourceVoice->Start(0);
        assert(SUCCEEDED(hr));
    }

    // 再生完了済みソースボイスの後始末（毎フレーム呼び出し）
    void Audio::Update() {
        for (size_t i = 0; i < activeVoices_.size(); ) {
            VoiceCallback* callback = activeVoices_[i];
            if (callback->isFinished) {
                // メインスレッドからであればStop/DestroyVoiceの呼び出しは安全
                callback->voice->DestroyVoice();
                delete callback;

                // 削除した要素を末尾と入れ替えて縮める（順序は問わないため高速なswap&pop）
                activeVoices_[i] = activeVoices_.back();
                activeVoices_.pop_back();
            } else {
                ++i;
            }
        }
    }
} // namespace EwanEngine