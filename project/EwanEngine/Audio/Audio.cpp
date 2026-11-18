#include "Audio.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <format>
#include <limits>
#include <memory>
#include <numbers>
#include <vector>

#include <Windows.h>

#include "Base/GpuCheck.h"
#include "EwanEngine/Base/Logger.h"

namespace EwanEngine {

    //=============================================================================
    // 初期化・終了
    //=============================================================================


    // ===== シングルトンインスタンスの取得 =====
    Audio* Audio::GetInstance() {
        static Audio instance;
        return &instance;
    }

    // ===== UTF-8 からワイド文字へ =====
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

    // ===== 初期化 =====
    // オーディオシステムの初期化
    void Audio::Initialize() {
        // 1. COMの初期化（マルチスレッドアパートメントとして初期化）
        HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        EW_CHECK_HR(hr);

        // 2. MediaFoundationの初期化（ネットワークソケット無効モード）
        hr = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);
        EW_CHECK_HR(hr);

        // 3. XAudio2エンジンのインスタンス生成
        hr = XAudio2Create(&xAudio2_, 0, XAUDIO2_DEFAULT_PROCESSOR);
        if (FAILED(hr)) {
            // 音が出せない環境でも、ゲームは音なしで動かす（xAudio2_ が空のあいだ、再生は黙って無視される）
            Log("[Audio] XAudio2 を作れませんでした。音なしで続行します");
            xAudio2_.Reset();
            return;
        }

        // 4. 最終出力を司るマスタリングボイス（スピーカーへの最終経路）の作成
        hr = xAudio2_->CreateMasteringVoice(&masterVoice_);
        if (FAILED(hr)) {
            // 出力デバイスが無いとき。ここでも音なしで続行する
            Log("[Audio] 出力デバイスが見つかりません。音なしで続行します");
            xAudio2_.Reset();
            masterVoice_ = nullptr;
            return;
        }
    }

    // ===== 終了 =====
    // オーディオシステムの終了処理
    void Audio::Finalize() {
        // 再生中に終了を迎えた場合に備え、残っているソースボイスを強制的に破棄
        StopAllVoices();

        // グループはソースボイスが全部消えた後に壊す（ソースボイスの出力先なので）
        for (auto& [name, group] : groups_) { group->DestroyVoice(); }
        groups_.clear();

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

    //=============================================================================
    // 音のデータの読み込み・解放
    //=============================================================================


    // ===== 音のファイルを読んで PCM にする =====
    // 各種音声ファイルの読み込みとPCMデコード
    Audio::SoundData Audio::SoundLoadWave(const char* filename) {
        // **失敗しても落とさない。** 読めなかったときは空のデータ（pBuffer が nullptr）を返し、ログに理由を残す。
        // 空のデータは SoundPlayWave が黙って無視するので、呼び出し側は pBuffer を見て読めたかを判断できる。
        // （assert は Release では消えるため、壊れたファイルで落ちるのを防げない）
        using Microsoft::WRL::ComPtr;

        auto fail = [&](const char* step, HRESULT hr) {
            const std::string code = std::format("0x{:08X}", static_cast<unsigned long>(hr));
            Log(std::string("[Audio] 読み込みに失敗 (") + step + ", hr=" + code + "): " + filename);
            return SoundData{};
        };

        // --- 読む準備（ソースリーダーと PCM の形） ---
        // ファイルパスをワイド文字列に変換 (MediaFoundationのURL指定関数がLPCWSTRを要求するため)
        const std::wstring filePath = ConvertString(filename);

        // 1. メディアファイルを読み込むためのソースリーダーを作成
        ComPtr<IMFSourceReader> reader;
        HRESULT hr = MFCreateSourceReaderFromURL(filePath.c_str(), nullptr, &reader);
        if (FAILED(hr)) {
            return fail("open", hr);
        }

        // 2. 任意の圧縮形式（MP3など）をPCM（生波形データ）形式でデコードして読み込むようメディアタイプを設定
        ComPtr<IMFMediaType> pcmType;
        hr = MFCreateMediaType(&pcmType);
        if (SUCCEEDED(hr)) {
            hr = pcmType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        }
        if (SUCCEEDED(hr)) {
            hr = pcmType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
        }
        if (FAILED(hr)) {
            return fail("media type", hr);
        }

        // 最初のオーディオストリームに対して上記メディアタイプを強制指定
        hr = reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, pcmType.Get());
        if (FAILED(hr)) {
            return fail("decoder", hr);
        }

        // --- 波形の形を取る ---
        // 3. リーダーによって実際に確定・適合された変換後のメディアタイプを取得
        ComPtr<IMFMediaType> actualType;
        hr = reader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, &actualType);
        if (FAILED(hr)) {
            return fail("current type", hr);
        }

        // 4. 適合メディアタイプから伝統的なWAVEFORMATEX構造体へと波形情報をパース・生成
        WAVEFORMATEX* rawFormat = nullptr;
        hr = MFCreateWaveFormatExFromMFMediaType(actualType.Get(), &rawFormat, nullptr);
        if (FAILED(hr) || rawFormat == nullptr) {
            return fail("wave format", FAILED(hr) ? hr : E_FAIL);
        }
        std::unique_ptr<WAVEFORMATEX, decltype(&CoTaskMemFree)> waveFormat(rawFormat, &CoTaskMemFree);

        // 戻り値の wfex に収まらない大きさのフォーマットは、コピーするとはみ出すので受け付けない
        const size_t formatSize = sizeof(WAVEFORMATEX) + waveFormat->cbSize;
        if (formatSize > sizeof(WAVEFORMATEXTENSIBLE)) {
            return fail("format too large", E_FAIL);
        }

        // --- 終わりまで読む ---
        // 5. ストリームからサンプル（音声の断片バッファ）をファイルの終端までループ読み込みし、動的配列に蓄積
        std::vector<BYTE> mediaData;
        while (true) {
            ComPtr<IMFSample> sample;
            DWORD streamFlags = 0;
            hr = reader->ReadSample(MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, nullptr, &streamFlags, nullptr, &sample);
            if (FAILED(hr) || (streamFlags & MF_SOURCE_READERF_ERROR)) {
                return fail("decode", FAILED(hr) ? hr : E_FAIL);
            }

            // **サンプルが空のことがある**（ストリームの隙間や終端の通知だけが来たとき）。そのときは読み飛ばす
            if (sample) {
                // サンプルから連続した単一バッファへ変換
                ComPtr<IMFMediaBuffer> buffer;
                hr = sample->ConvertToContiguousBuffer(&buffer);
                if (FAILED(hr)) {
                    return fail("buffer", hr);
                }

                // バッファのメモリロックを行い、生ポインタと現在の書き込みサイズを取得
                BYTE* data = nullptr;
                DWORD length = 0;
                hr = buffer->Lock(&data, nullptr, &length);
                if (FAILED(hr)) {
                    return fail("lock", hr);
                }
                mediaData.insert(mediaData.end(), data, data + length);
                buffer->Unlock();
            }

            // ファイルの終端（End Of Stream）に達したらデコードループを抜ける
            if (streamFlags & MF_SOURCE_READERF_ENDOFSTREAM) {
                break;
            }
        }

        // --- 返すデータを作る ---
        // 中身が空・大きすぎる（バッファサイズは unsigned int）ものは音として扱えない
        if (mediaData.empty() || mediaData.size() > (std::numeric_limits<unsigned int>::max)()) {
            return fail("size", E_FAIL);
        }

        // 6. 永続管理用となる戻り値の作成（ローカル配列データをヒープメモリへディープコピー）
        SoundData soundData;
        soundData.pBuffer = std::make_unique_for_overwrite<BYTE[]>(mediaData.size());
        memcpy(&soundData.wfex, waveFormat.get(), formatSize);
        soundData.bufferSize = static_cast<unsigned int>(mediaData.size());
        memcpy(soundData.pBuffer.get(), mediaData.data(), soundData.bufferSize);

        // 7. MediaFoundation の一時オブジェクトは ComPtr / unique_ptr が解放する
        return soundData;
    }

    // ===== 音のデータを解放する =====
    // 音生バッファの明示的解放
    void Audio::SoundUnload(SoundData* soundData) {
        soundData->pBuffer.reset();
        soundData->bufferSize = 0;
        soundData->wfex = {};
    }

    //=============================================================================
    // 再生する
    //=============================================================================


    // ===== 鳴らしっぱなしで再生する =====
    // 音声の再生リクエスト
    void Audio::SoundPlayWave(const SoundData& soundData) {
        // 番号を配らない単発。今までどおりの投げっぱなし
        SoundPlayWave(soundData, 1.0f, false);
    }

    // ===== 音量とループを決めて再生する =====
    Audio::VoiceHandle Audio::SoundPlayWave(const SoundData& soundData, float volume, bool loop) {
        PlayDesc desc;
        desc.volume = volume;
        desc.loop = loop;
        return Play(soundData, desc);
    }

    // ===== 音量のグループを探す（無ければ作る） =====
    IXAudio2SubmixVoice* Audio::FindOrCreateGroup(const std::string& group) {
        if (!HasDevice()) {
            return nullptr;
        }
        if (auto it = groups_.find(group); it != groups_.end()) {
            return it->second;
        }
        // マスターと同じ速さ・2チャンネルで作る（左右の振り方を、出力の形によらず同じにするため）
        XAUDIO2_VOICE_DETAILS details{};
        masterVoice_->GetVoiceDetails(&details);
        IXAudio2SubmixVoice* voice = nullptr;
        if (FAILED(xAudio2_->CreateSubmixVoice(&voice, 2, details.InputSampleRate))) {
            return nullptr;
        }
        groups_[group] = voice;
        return voice;
    }

    // ===== グループを通して再生する =====
    Audio::VoiceHandle Audio::Play(const SoundData& soundData, const PlayDesc& desc) {
        const float volume = desc.volume;
        const bool loop = desc.loop;
        if (soundData.pBuffer == nullptr || soundData.bufferSize == 0 || xAudio2_ == nullptr) {
            return 0; // 読めていない音、または音を出せない環境。鳴らさずに黙って返す
        }

        // --- ソースボイスを作る ---
        HRESULT hr;
        IXAudio2SourceVoice* pSourceVoice = nullptr;

        // 再生終了を検知するためのコールバックを生成（破棄はUpdate()側で行う）。
        // 途中で失敗して return したときは、unique_ptr がボイスごと片付ける
        auto callback = std::make_unique<VoiceCallback>();

        // 音声の波形フォーマットに基づき、専用のソースボイス（再生用インスタンス）を生成
        // グループがあるならそこへ送る。高さを変えられるように、倍率の上限は大きくしておく
        IXAudio2SubmixVoice* group = desc.group.empty() ? nullptr : FindOrCreateGroup(desc.group);
        XAUDIO2_SEND_DESCRIPTOR send{ 0, group };
        XAUDIO2_VOICE_SENDS sends{ 1, &send };
        hr = xAudio2_->CreateSourceVoice(&pSourceVoice, &soundData.wfex.Format, 0,
            8.0f, callback.get(), group ? &sends : nullptr);
        if (FAILED(hr) || pSourceVoice == nullptr) {
            return 0; // 対応していない形式など
        }
        callback->voice = pSourceVoice;
        callback->group = group;
        callback->sourceChannels = soundData.wfex.Format.nChannels;

        // --- 音のデータを積んで鳴らす ---
        // XAudio2用バッファ送信構造体のセットアップ
        XAUDIO2_BUFFER buf = {};
        buf.pAudioData = soundData.pBuffer.get();
        buf.AudioBytes = soundData.bufferSize;
        buf.Flags = XAUDIO2_END_OF_STREAM; // 単発ストリームの終端フラグ

        // ループはXAudio2に任せる。**この場合 OnStreamEnd は来ない**ので、
        // StopVoice で止めるまで activeVoices_ に残り続ける
        if (loop) {
            buf.LoopCount = XAUDIO2_LOOP_INFINITE;
        }

        // 再生用ボイスに音声バッファを送信し、即座に発音開始
        hr = pSourceVoice->SubmitSourceBuffer(&buf);
        if (FAILED(hr)) {
            return 0; // ボイスは callback と一緒に壊れる
        }

        pSourceVoice->SetVolume(volume);
        hr = pSourceVoice->Start(0);
        if (FAILED(hr)) {
            return 0; // 開始できなかった音は管理に載せない（鳴らない音を持ち続けない）
        }

        // --- 番号を配って管理に載せる ---
        // 鳴らせることが決まってから、番号を配って管理に載せる
        const VoiceHandle handle = nextHandle_++;
        callback->handle = handle;
        activeVoices_.push_back(std::move(callback));
        return handle;
    }

    //=============================================================================
    // 鳴っている音を止める・片付ける
    //=============================================================================


    // ===== 番号から鳴っている音を探す =====
    Audio::VoiceCallback* Audio::FindVoice(VoiceHandle handle) const {
        if (handle == 0) {
            return nullptr;
        }
        for (const std::unique_ptr<VoiceCallback>& callback : activeVoices_) {
            if (callback->handle == handle) {
                return callback.get();
            }
        }
        return nullptr;
    }

    // ===== 音を止めて破棄する =====
    void Audio::StopVoice(VoiceHandle handle) {
        for (size_t i = 0; i < activeVoices_.size(); ++i) {
            if (activeVoices_[i]->handle != handle || handle == 0) {
                continue;
            }

            // **その場で破棄します。** フラグだけ立てて Update() に任せると、
            // 終了処理のように「もう Update が回らない」場面で音のデータだけ先に
            // 解放され、XAudio2 のスレッドが解放済みのメモリを読みに行きます
            RemoveVoiceAt(i);
            return;
        }
        // 見つからない＝もう鳴っていない。**番号を持ち続けても安全**
    }

    // ===== 全部の音を止めて破棄する =====
    void Audio::StopAllVoices() {
        // 要素が消えるときに、それぞれのボイスも壊れる
        activeVoices_.clear();
    }

    // ===== 一覧の index 番目を消す =====
    void Audio::RemoveVoiceAt(size_t index) {
        // 削除した要素を末尾と入れ替えて縮める（順序は問わないため高速なswap&pop）。
        // pop_back で unique_ptr が消え、デストラクタがボイスを壊す
        std::swap(activeVoices_[index], activeVoices_.back());
        activeVoices_.pop_back();
    }

    // ===== ボイスを止めて壊す（コールバックが消えるとき） =====
    Audio::VoiceCallback::~VoiceCallback() {
        if (voice != nullptr) {
            voice->Stop(0);
            // 積んであるバッファを外してから壊す。**音のデータへの参照をここで切ります**
            voice->FlushSourceBuffers();
            voice->DestroyVoice();
            voice = nullptr;
        }
    }

    //=============================================================================
    // 鳴っている音を変える
    //=============================================================================


    // ===== 音量を変える =====
    void Audio::SetVoiceVolume(VoiceHandle handle, float volume) {
        VoiceCallback* callback = FindVoice(handle);
        if (callback != nullptr) {
            callback->voice->SetVolume(volume);
        }
    }

    // ===== 高さを変える =====
    void Audio::SetVoicePitch(VoiceHandle handle, float ratio) {
        if (VoiceCallback* callback = FindVoice(handle)) {
            callback->voice->SetFrequencyRatio((std::clamp)(ratio, 0.125f, 8.0f));
        }
    }

    // ===== 左右を変える =====
    void Audio::SetVoicePan(VoiceHandle handle, float pan) {
        VoiceCallback* callback = FindVoice(handle);
        if (callback == nullptr || callback->group == nullptr) {
            return;
        }
        // 真ん中で 1 になるように、左右の振り分けを √2 倍して 1 で切る
        // （pan の -1〜+1 を角度 0〜π/2 にして、cos が左・sin が右）
        const float angle = ((std::clamp)(pan, -1.0f, 1.0f) + 1.0f) * (std::numbers::pi_v<float> / 4.0f);
        const float left = (std::min)(std::cos(angle) * std::numbers::sqrt2_v<float>, 1.0f);
        const float right = (std::min)(std::sin(angle) * std::numbers::sqrt2_v<float>, 1.0f);
        // 出力の行列は「出力チャンネル × 入力チャンネル」の並び（行が出力の左・右）
        if (callback->sourceChannels == 1) {
            const std::array<float, 2> matrix = { left, right };
            callback->voice->SetOutputMatrix(callback->group, 1, 2, matrix.data());
        } else if (callback->sourceChannels == 2) {
            const std::array<float, 4> matrix = { left, 0.0f, 0.0f, right };
            callback->voice->SetOutputMatrix(callback->group, 2, 2, matrix.data());
        }
    }

    // ===== 一時停止・再開 =====
    void Audio::SetVoicePaused(VoiceHandle handle, bool paused) {
        if (VoiceCallback* callback = FindVoice(handle)) {
            if (paused) { callback->voice->Stop(0); } else { callback->voice->Start(0); }
        }
    }

    // ===== グループの音量を変える =====
    void Audio::SetGroupVolume(const std::string& group, float volume) {
        if (IXAudio2SubmixVoice* voice = FindOrCreateGroup(group)) {
            voice->SetVolume(volume);
        }
    }

    // ===== 全体の音量を変える =====
    void Audio::SetMasterVolume(float volume) {
        if (masterVoice_) {
            masterVoice_->SetVolume(volume);
        }
    }

    // ===== まだ鳴っているか =====
    bool Audio::IsVoicePlaying(VoiceHandle handle) const {
        VoiceCallback* callback = FindVoice(handle);
        return callback != nullptr && !callback->isFinished;
    }

    //=============================================================================
    // 更新
    //=============================================================================


    // ===== 鳴り終わった音を片付ける =====
    // 再生完了済みソースボイスの後始末（毎フレーム呼び出し）
    void Audio::Update() {
        for (size_t i = 0; i < activeVoices_.size(); ) {
            if (activeVoices_[i]->isFinished) {
                // メインスレッドからであればStop/DestroyVoiceの呼び出しは安全
                RemoveVoiceAt(i);
            } else {
                ++i;
            }
        }
    }
} // namespace EwanEngine