#pragma once
#include <string>
#include <vector>
#include <algorithm>

#include "Math/MyMath.h"

namespace EwanEngine {

    // 前方宣言
    class BodyPartsManager;

    /// <summary>
    /// ボディパーツ群に対してフレームベース（タイムライン）でキーフレームアニメーションを記録・再生、
    /// およびImGuiを用いたインゲームエディタでのタイムライン編集を統合管理するアニメータークラス。
    /// </summary>
    class KeyframeAnimator {
    public:
        // --- キーフレームとトラック ---
        /// <summary>
        /// 特定のフレームにおける単一パーツのトランスフォーム（SRT）状態を記録するキーフレーム構造体。
        /// </summary>
        struct AnimationKeyframe {
            int frame = 0;                                         // キーフレームの配置フレーム番号
            MyMath::Vector3 translation = { 0.0f, 0.0f, 0.0f };    // そのフレームでの位置座標
            MyMath::Vector3 rotation = { 0.0f, 0.0f, 0.0f };       // そのフレームでの回転角（オイラー角）
            MyMath::Vector3 scale = { 1.0f, 1.0f, 1.0f };          // そのフレームでの縮尺率
        };

        /// <summary>
        /// 1つのパーツ（部位）に紐づく、時系列順に並んだキーフレームアニメーションのトラックデータ。
        /// </summary>
        struct PartAnimation {
            std::string partName;                    // 対象となるボディパーツの固有識別名
            std::vector<AnimationKeyframe> keyframes; // 時間（フレーム）順にソートされたキーフレーム配列
        };

        // --- 初期化 ---
        KeyframeAnimator();
        ~KeyframeAnimator() = default;

        /// <summary>
        /// 指定されたパスのJSONアニメーションファイルをロードして初期化します。
        /// </summary>
        /// <param name="configPath">アニメーションデータの保存先JSONファイルのパス</param>
        void Initialize(const std::string& configPath);

        // --- 再生 ---
        /// <summary>
        /// 再生状態（時間経過）を更新し、FPSに基づいた現在のフレームに対応する補間アニメーションをパーツ群に適用します。
        /// </summary>
        /// <param name="partsManager">アニメーションを適用する対象のボディパーツマネージャーのポインタ</param>
        void UpdatePlayback(BodyPartsManager* partsManager);

        /// <summary>
        /// タイムラインの特定のフレームを指定し、その瞬間の補間アニメーション結果を各パーツに強制適用します。
        /// </summary>
        /// <param name="frame">適用したいタイムライン上のフレーム番号</param>
        /// <param name="partsManager">適用対象のボディパーツマネージャーのポインタ</param>
        void ApplyAnimationAtFrame(int frame, BodyPartsManager* partsManager);

        // --- エディタ（ImGui） ---
        /// <summary>
        /// デバッグおよび開発ビルド時に、ImGuiを用いてアニメーションの再生/停止、タイムラインの操作、
        /// 各パーツへのキーフレーム挿入・削除などを行うコントロールパネルを描画します。
        /// </summary>
        /// <param name="partsManager">編集対象、およびパーツ名抽出用のパーツマネージャーのポインタ</param>
        void DrawEditor(BodyPartsManager* partsManager);

        // --- 保存・読み込み ---
        /// <summary>
        /// 指定された configPath_ からJSON形式のアニメーション構成ファイル（FPS、総フレーム数、トラック、キーフレームなど）をロードします。
        /// </summary>
        void LoadConfig();

        /// <summary>
        /// 現在編集中の全トラックのアニメーション情報およびタイムラインの基本設定を、JSONファイルへ上書き保存します。
        /// </summary>
        void SaveConfig() const;

    private:
        // --- キーフレームの編集と探す ---
        /// <summary>指定パーツの指定フレームに対して、現在のWorldTransformの状態をキーフレームとして新規挿入、または上書き更新します。</summary>
        void InsertOrUpdateKeyframe(BodyPartsManager* partsManager, const std::string& partName, int frame);
        /// <summary>指定パーツのトラックから、指定されたフレーム番号に一致するキーフレームを削除します。</summary>
        void DeleteKeyframe(const std::string& partName, int frame);
        /// <summary>キーフレームがフレーム番号昇順（時系列順）に正しく並ぶようにトラック内をソートします。</summary>
        void SortAnimationKeyframes(PartAnimation& animation);
        /// <summary>パーツ名に一致するアニメーショントラックの書き込み用ポインタを検索します。</summary>
        PartAnimation* FindPartAnimation(const std::string& partName);
        /// <summary>パーツ名に一致するアニメーショントラックの読み取り専用ポインタを検索します。</summary>
        const PartAnimation* FindPartAnimation(const std::string& partName) const;
        /// <summary>指定されたフレーム番号におけるパーツのトランスフォーム状態を、前後のキーフレームから線形補間して算出します。</summary>
        AnimationKeyframe SampleAnimation(const PartAnimation& animation, int frame) const;

        // --- 持っている物 ---
        std::vector<PartAnimation> animations_;
        std::string configPath_;

        // --- 再生の状態 ---
        int selectedAnimationPartIndex_ = 0; // エディタ上で現在選択されている編集対象パーツのインデックス
        int animationCurrentFrame_ = 0;      // 現在の再生フレーム
        int animationStartFrame_ = 0;        // アニメーションの開始フレーム（通常は0）
        int animationEndFrame_ = 120;        // アニメーションの最大総フレーム（終端）
        int animationFps_ = 30;              // アニメーションの再生速度（Frames Per Second）
        bool isAnimationPlaying_ = false;     // 現在自動再生中かどうかのフラグ
        bool isAnimationLooping_ = true;     // 終端に達した際に自動で開始フレームに戻るかどうかのフラグ
        float animationFrameAccumulator_ = 0.0f; // ゲームのデルタタイムからフレーム進捗を計算するための蓄積バッファ
    };
}