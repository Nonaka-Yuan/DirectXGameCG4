#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <atomic>
#include <map>
#include <memory>

#include <wrl.h>
#include <xaudio2.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#pragma comment(lib, "Mf.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "Mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")

namespace EwanEngine {

    /// <summary>
    /// XAudio2 および MediaFoundation を使用して、音声ファイル（WAV, MP3など）のロード、
    /// メモリ管理、および再生制御を一括で行うオーディオ管理シングルトンクラス。
    /// </summary>
    class Audio {
    public:
        // --- 番号と音のデータ ---
        /// <summary>
        /// 再生中の音を指す番号。**0は「無効」**です。
        /// </summary>
        /// <remarks>
        /// 止めたり音量を変えたりできるのは、この番号を持っているあいだだけです。
        /// **単発の音は番号を捨てて構いません**（鳴り終わればエンジンが片付けます）。
        ///
        /// 番号は使い回しません。止まった音の番号を渡しても、
        /// 別の音に当たることはなく黙って無視されます。
        /// </remarks>
        using VoiceHandle = uint32_t;

        /// <summary>
        /// メモリ上にデコード・展開された生音声データとフォーマット情報を保持する構造体。
        /// </summary>
        /// <remarks>
        /// **コピーできません（ムーブのみ）。** 音のデータは大きいので、うっかり複製しないようにしています。
        /// 持ち主が消えるとデータも解放されます。**鳴らしている途中で消さないでください**
        /// （先に StopVoice / StopAllVoices で止めること）。
        /// </remarks>
        struct SoundData {
            WAVEFORMATEXTENSIBLE wfex = {};      /// <summary>サンプリングレートやチャンネル数を含むWAVEフォーマット構造体</summary>
            std::unique_ptr<BYTE[]> pBuffer;     /// <summary>デコード済みのPCMオーディオデータ。読めなかったときは nullptr</summary>
            unsigned int bufferSize = 0;         /// <summary>オーディオデータバッファの全体サイズ（バイト数）</summary>
        };

        // --- 初期化・終了 ---
        /// <summary>
        /// Audioクラスの唯一のインスタンスを取得します（シングルトンパターン）。
        /// </summary>
        /// <returns>Audioマネージャーのインスタンスポインタ</returns>
        static Audio* GetInstance();

        /// <summary>
        /// COMシステム、MediaFoundation、およびXAudio2エンジンの初期化を行い、マスターボイスを生成します。
        /// ゲームの起動時に必ず1回呼び出す必要があります。
        /// </summary>
        void Initialize();

        /// <summary>
        /// XAudio2オブジェクトを解放し、MediaFoundationおよびCOMシステムを終了します。
        /// ゲームの終了時に必ず呼び出す必要があります。
        /// </summary>
        void Finalize();

        // --- 音のデータの読み込み・解放 ---
        /// <summary>
        /// MediaFoundationのソースリーダーを利用して音声ファイルを読み込み、PCM形式にデコードしてSoundData構造体に格納します。
        /// </summary>
        /// <param name="filename">読み込む音声ファイルの相対または絶対パス（UTF-8文字列）</param>
        /// <returns>構築されたSoundData構造体。読み込みに失敗したときは pBuffer が nullptr（ログに理由が出ます）</returns>
        SoundData SoundLoadWave(const char* filename);

        /// <summary>
        /// SoundLoadWaveによって動的に確保された音声バッファをメモリから解放し、構造体をクリアします。
        /// </summary>
        /// <param name="soundData">解放対象のSoundData構造体へのポインタ</param>
        void SoundUnload(SoundData* soundData);

        // --- 再生と、鳴っている音の操作 ---
        /// <summary>
        /// 指定された音声データを再生します。内部でXAudio2のソースボイスをその都度生成し、バッファをキューイングして即座に再生を開始します。
        /// </summary>
        /// <param name="soundData">再生対象となる読み込み済みのSoundData参照</param>
        void SoundPlayWave(const SoundData& soundData);

        /// <summary>
        /// 音量とループを指定して再生し、後から触るための番号を返します。
        /// </summary>
        /// <param name="soundData">再生対象となる読み込み済みのSoundData参照</param>
        /// <param name="volume">音量（1.0で原音のまま。0で無音）</param>
        /// <param name="loop">true で止めるまで繰り返します</param>
        /// <returns>再生中の音を指す番号。失敗したら0</returns>
        /// <remarks>
        /// **ループさせた音は必ず `StopVoice` で止めてください。**
        /// ループ中は再生終了のコールバックが来ないので、
        /// `Update()` の「鳴り終わったら破棄」では片付きません。
        /// </remarks>
        VoiceHandle SoundPlayWave(const SoundData& soundData, float volume, bool loop);

        /// <summary>
        /// 指定した音を止めて破棄します。
        /// </summary>
        /// <param name="handle">`SoundPlayWave` が返した番号</param>
        /// <remarks>既に鳴り終わっている番号や0を渡しても、何も起きません（安全です）。</remarks>
        void StopVoice(VoiceHandle handle);

        /// <summary>
        /// 再生中の音量を変えます。
        /// </summary>
        /// <param name="handle">`SoundPlayWave` が返した番号</param>
        /// <param name="volume">音量（1.0で原音のまま）</param>
        /// <remarks>
        /// **BGMのフェードはこれで作ります。** 鳴り終わった番号や0を渡しても何も起きません。
        /// </remarks>
        void SetVoiceVolume(VoiceHandle handle, float volume);

        /// <summary>再生の頼み（グループと後から変える物があるとき）。</summary>
        struct PlayDesc {
            float volume = 1.0f;
            bool loop = false;
            /// <summary>音量のグループの名前。空ならマスターへ直接。初めての名前なら作る</summary>
            std::string group;
        };

        /// <summary>グループを通して再生します。高さと左右は後から `SetVoicePitch` / `SetVoicePan` で変えられます</summary>
        /// <returns>再生中の音を指す番号。音を出せない環境や失敗なら0</returns>
        VoiceHandle Play(const SoundData& soundData, const PlayDesc& desc);

        /// <summary>音の高さと速さの倍率（1 で原音。0.125〜8）。鳴り終わった番号や0は無視</summary>
        void SetVoicePitch(VoiceHandle handle, float ratio);

        /// <summary>左右（-1 左 〜 +1 右）。真ん中で音量が変わらないように掛ける。グループを通した音だけ（1〜2チャンネル）</summary>
        void SetVoicePan(VoiceHandle handle, float pan);

        /// <summary>一時停止と再開（鳴っていた所から）</summary>
        void SetVoicePaused(VoiceHandle handle, bool paused);

        /// <summary>グループの音量。初めての名前なら作る</summary>
        void SetGroupVolume(const std::string& group, float volume);

        /// <summary>全体の音量</summary>
        void SetMasterVolume(float volume);

        // --- 状態・片付け ---
        /// <summary>音を出せる環境か（出力デバイスがあるか）</summary>
        bool HasDevice() const { return xAudio2_ != nullptr && masterVoice_ != nullptr; }

        /// <summary>指定した音がまだ鳴っているか。</summary>
        /// <param name="handle">`SoundPlayWave` が返した番号</param>
        bool IsVoicePlaying(VoiceHandle handle) const;

        /// <summary>
        /// 鳴っている音を全部止めて破棄します。
        /// </summary>
        /// <remarks>
        /// **音のデータ（`SoundUnload`）を解放する前に必ず呼んでください。**
        /// 単発の音は番号を配っていないので、呼び出し側からは止められません。
        /// 鳴ったまま解放すると、XAudio2のスレッドが解放済みのメモリを読みに行って落ちます。
        /// </remarks>
        void StopAllVoices();

        /// <summary>
        /// 再生が完了したソースボイスを検出し、DestroyVoice()による解放を行います。
        /// 毎フレーム（メインスレッドから）呼び出してください。
        /// </summary>
        void Update();

    private:
        // --- 再生の終わりを知る ---
        /// <summary>
        /// ソースボイスの再生終了をメインスレッド側で検知するためのコールバック。
        /// OnStreamEnd自体はXAudio2の内部（オーディオ）スレッドから呼ばれるため、
        /// ここでDestroyVoice()を直接呼ぶことは禁止されている（デッドロックの危険）。
        /// そのためフラグを立てるだけに留め、実際の破棄はUpdate()内で行う。
        /// </summary>
        struct VoiceCallback : public IXAudio2VoiceCallback {
            VoiceCallback() = default;
            /// <summary>
            /// **ボイスを止めて壊してから**消えます。ボイスがこのコールバックを指したまま
            /// 先に解放されることがないよう、順番をここで決めています（メインスレッドからだけ消すこと）。
            /// 音のデータへの参照もここで切れます。
            /// </summary>
            ~VoiceCallback();
            VoiceCallback(const VoiceCallback&) = delete;
            VoiceCallback& operator=(const VoiceCallback&) = delete;

            IXAudio2SourceVoice* voice = nullptr;
            std::atomic<bool> isFinished{ false };

            /// <summary>
            /// この再生を指す番号。**0はハンドルを配っていない単発**です。
            /// </summary>
            /// <remarks>
            /// ループする音は自分では終わらないので、番号が無いと止められません。
            /// </remarks>
            VoiceHandle handle = 0;

            /// <summary>出力先のグループ（無ければ nullptr）と、音のチャンネル数。左右を付けるのに使う</summary>
            IXAudio2SubmixVoice* group = nullptr;
            uint32_t sourceChannels = 0;

            void OnStreamEnd() noexcept override { isFinished = true; }
            void OnVoiceProcessingPassEnd() noexcept override {}
            void OnVoiceProcessingPassStart(UINT32) noexcept override {}
            void OnBufferEnd(void*) noexcept override {}
            void OnBufferStart(void*) noexcept override {}
            void OnLoopEnd(void*) noexcept override {}
            void OnVoiceError(void*, HRESULT) noexcept override {}
        };

        // --- シングルトン ---
        // シングルトン設計のためコンストラクタ・デストラクタを隠蔽
        Audio() = default;
        ~Audio() = default;

        // コピーおよび代入を厳格に禁止
        Audio(const Audio&) = delete;
        Audio& operator=(const Audio&) = delete;

        // --- 内部の処理と持っている物 ---
        /// <summary>
        /// MediaFoundationのAPI（LPCWSTR要求）に適合させるため、UTF-8のマルチバイト文字列をワイド文字列（std::wstring）に変換する内部ヘルパー関数。
        /// </summary>
        /// <param name="str">変換元のUTF-8文字列</param>
        /// <returns>変換後のワイド文字列</returns>
        static std::wstring ConvertString(const std::string& str);

        Microsoft::WRL::ComPtr<IXAudio2> xAudio2_; /// <summary>XAudio2 APIのコアインターフェースポインタ</summary>
        IXAudio2MasteringVoice* masterVoice_ = nullptr; /// <summary>最終的なオーディオ出力先となるマスターボイス。Finalize時に明示的解放</summary>

        /// <summary>名前のグループ。無ければ作る（2チャンネル）。音を出せない環境なら nullptr</summary>
        IXAudio2SubmixVoice* FindOrCreateGroup(const std::string& group);

        /// <summary>音量のグループ（名前 → XAudio2 のサブミックス）。**ソースボイスが全部消えてから壊す**</summary>
        std::map<std::string, IXAudio2SubmixVoice*> groups_;

        /// <summary>番号から再生中のボイスを引きます。見つからなければ nullptr</summary>
        VoiceCallback* FindVoice(VoiceHandle handle) const;

        /// <summary>一覧の i 番目を消します（ボイスも壊れます）。順序は保ちません</summary>
        void RemoveVoiceAt(size_t index);

        /// <summary>再生中（破棄待ち）のソースボイスコールバック一覧。要素を消すとボイスも壊れる</summary>
        std::vector<std::unique_ptr<VoiceCallback>> activeVoices_;

        /// <summary>次に配る番号。**0は無効なので1から**。使い回しません</summary>
        VoiceHandle nextHandle_ = 1;
    };
}