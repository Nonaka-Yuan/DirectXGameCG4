#pragma once
#include <string>
#include <vector>
#include <memory>
#include <unordered_set>

#include "Math/MyMath.h"

namespace EwanEngine {

    // 前方宣言
    class Model;
    class WorldTransform;
    class Camera;

    /// <summary>
    /// キャラクターの多関節構造や複数オブジェクトの部位（頭、腕、足など）をJSONベースのコンフィグから構築し、
    /// 階層構造（親子関係）の連動更新、描画、およびインゲームでのパラメータ調整を統合管理するパーツマネージャー。
    /// </summary>
    class BodyPartsManager {
    public:
        // --- 部位1つ ---
        /// <summary>
        /// 単一の構成部位を表す内部データ構造体。
        /// </summary>
        struct BodyPart {
            std::string name;                                          // 部位の識別用の固有名称（"Head", "Arm" など）
            std::string modelName;                                     // ロード対象となる3Dモデルのファイル名/リソース名
            std::string parentName;                                    // 親となる部位の固有名称（空、または自身の名前の場合はルートに直結）
            std::unique_ptr<EwanEngine::Model> model;                  // 部位に紐づく描画用3Dモデルオブジェクト
            std::unique_ptr<EwanEngine::WorldTransform> worldTransform; // 部位ごとのトランスフォーム。コピー禁止リソースを内部で安全に保持
        };

        // --- 初期化 ---
        BodyPartsManager();
        ~BodyPartsManager() = default;

        /// <summary>
        /// マネージャーの初期化を行います。コンフィグからデータを読み込み、部位間の親子リンクを自動解決します。
        /// </summary>
        /// <param name="rootTransform">キャラクターの原点となるベースのワールドトランスフォーム</param>
        /// <param name="configPath">パーツ配置が記述されたJSONファイルのロードパス</param>
        void Initialize(EwanEngine::WorldTransform* rootTransform, const std::string& configPath);

        // --- 更新・描画 ---
        /// <summary>
        /// 各部位のアフィン行列をトポロジー（親から子への順序）に従って再帰的に更新・同期し、GPU定数バッファへ転送します。
        /// </summary>
        void Update();

        /// <summary>
        /// 登録されているすべてのパーツの3Dモデルを、対応するトランスフォームと指定カメラを用いて一括描画します。
        /// </summary>
        /// <param name="camera">描画に使用するビュー・プロジェクションカメラ</param>
        void Draw(const EwanEngine::Camera& camera);

        // --- エディタ（ImGui） ---
        /// <summary>
        /// デバッグおよび開発ビルド時に、ImGuiを用いて各パーツのSRTパラメータや親子関係を動的に編集するウィンドウを提供します。
        /// </summary>
        void DrawEditor();

        // --- 保存・読み込み ---
        /// <summary>
        /// 指定された configPath_ からJSONファイルを解析し、パーツ情報を動的に再構築します。
        /// </summary>
        void LoadConfig();

        /// <summary>
        /// 現在編集中のすべてのパーツ情報（名前、モデル、親子関係、SRT情報）を、指定された configPath_ にJSON形式で上書き保存します。
        /// </summary>
        void SaveConfig() const;

        // --- 見た目 ---
        /// <summary>
        /// 管理下のすべての3Dモデルに対して一括で乗算カラー（頂点カラー補正）を設定します。
        /// </summary>
        /// <param name="color">RGBAの補正色ベクトル</param>
        void SetColor(const MyMath::Vector4& color);

        // --- 探す・取る ---
        /// <summary>
        /// 部位の固有名称を検索し、一致するオブジェクトの書き込み用ポインタを取得します。
        /// </summary>
        /// <param name="name">検索したいパーツ名</param>
        /// <returns>見つかったBodyPartのポインタ。存在しない場合はnullptr</returns>
        BodyPart* FindBodyPart(const std::string& name);

        /// <summary>
        /// 部位の固有名称を検索し、一致するオブジェクトの読み取り専用ポインタを取得します。
        /// </summary>
        /// <param name="name">検索したいパーツ名</param>
        /// <returns>見つかったBodyPartの読み取り専用ポインタ。存在しない場合はnullptr</returns>
        const BodyPart* FindBodyPart(const std::string& name) const;

        /// <summary>
        /// 指定されたパーツの最新の最終ワールド行列（matWorld_）を取得します。
        /// </summary>
        /// <param name="partName">対象のパーツ名。空文字を指定した場合は、このマネージャー全体のルート行列を返します。</param>
        /// <returns>適用中の一体化された4x4ワールド変換行列</returns>
        MyMath::Matrix4x4 GetPartWorldMatrix(const std::string& partName) const;

        /// <summary>
        /// 現在管理されているパーツの生リスト配列を取得します（参照用）。
        /// </summary>
        /// <returns>BodyPartのstd::vector配列への定数参照</returns>
        const std::vector<BodyPart>& GetBodyParts() const { return bodyParts_; }

    private:
        // --- 内部の道具 ---
        /// <summary>コンフィグの読み込みに失敗、または中身が空の場合に予備として最小構成を構築する内部関数。</summary>
        void BuildDefaultBodyParts();
        /// <summary>パーツの parentName を手がかりに、各 WorldTransform の parent_ ポインタを正しく配線し直す内部関数。</summary>
        void ResolveBodyPartParents();

        // --- 持っている物 ---
        std::vector<BodyPart> bodyParts_;
        EwanEngine::WorldTransform* rootTransform_ = nullptr;
        std::string configPath_;
    };
}