#include "BodyPartsManager.h"

#include <fstream>
#include <functional>

#include "externals/nlohmann/json.hpp"

#include "3D/Model.h"
#include "3D/Camera.h"
#include "3D/WorldTransform.h"
#include "Debug/ImGuiManager.h"
#include "Math/JsonConverter.h"

using namespace MyMath;

namespace EwanEngine {

    //=============================================================================
    // 初期化
    //=============================================================================


    // ===== 作る =====
    BodyPartsManager::BodyPartsManager() {}

    // ===== 初期化 =====
    void BodyPartsManager::Initialize(WorldTransform* rootTransform, const std::string& configPath) {
        rootTransform_ = rootTransform;
        configPath_ = configPath;

        LoadConfig();
        if (bodyParts_.empty()) {
            BuildDefaultBodyParts();
        }
        ResolveBodyPartParents();
    }

    // ===== デフォルトパーツの予備構築 =====
    void BodyPartsManager::BuildDefaultBodyParts() {
        bodyParts_.clear();
        // 必要に応じてプログラムコード側からの初期フォールバックを記述
    }

    // ===== 親の名前から親子をつなぐ =====
    // 文字列リンクに基づき、ポインタの階層構造（ツリー）を解決
    void BodyPartsManager::ResolveBodyPartParents() {
        for (BodyPart& part : bodyParts_) {
            if (!part.worldTransform) continue;

            // 基本の初期状態はキャラクター全体のルートポインタを親としてアタッチ
            part.worldTransform->parent_ = rootTransform_;

            // 親の名前が未指定、あるいは自分自身を親に指定する循環指定の場合はルート直結のままスキップ
            if (part.parentName.empty() || part.parentName == part.name) {
                continue;
            }

            // 指定名称の親パーツがマネージャー内に存在すれば、そのトランスフォームのポインタを親に紐付け
            if (BodyPart* parent = FindBodyPart(part.parentName)) {
                part.worldTransform->parent_ = parent->worldTransform.get();
            }
        }
    }

    //=============================================================================
    // 保存・読み込み
    //=============================================================================


    // ===== JSON から読む =====
    // JSONコンフィグファイルからのパーツ復元ロード
    void BodyPartsManager::LoadConfig() {
        bodyParts_.clear();

        std::ifstream file(configPath_);
        if (!file.is_open()) return;

        // --- 部位ごとに読む ---
        nlohmann::json root;
        try {
            file >> root;
            if (!root.contains("parts") || !root.at("parts").is_array()) return;

            for (const nlohmann::json& partJson : root.at("parts")) {
                BodyPart part;
                part.name = partJson.value("name", "");
                part.modelName = partJson.value("model", "");
                part.parentName = partJson.value("parent", "");

                // 最低限必要な識別名とモデル指定がないデータは破損とみなしてスキップ
                if (part.name.empty() || part.modelName.empty()) continue;

                // 3Dモデルのインスタンス生成
                part.model = Model::CreateFromOBJ(part.modelName);

                // コピー禁止のWorldTransformを動的にアロケーションして初期化
                part.worldTransform = std::make_unique<WorldTransform>();
                part.worldTransform->Initialize();

                // 各種SRTパラメータを外部パーサー関数からロードして反映
                part.worldTransform->translation_ = ReadVector3(partJson, "translation", { 0.0f, 0.0f, 0.0f });
                part.worldTransform->rotation_ = ReadVector3(partJson, "rotation", { 0.0f, 0.0f, 0.0f });
                part.worldTransform->scale_ = ReadVector3(partJson, "scale", { 1.0f, 1.0f, 1.0f });

                bodyParts_.push_back(std::move(part));
            }
        } catch (...) {
            // パース例外が発生した場合は安全のためクリア
            bodyParts_.clear();
        }
    }

    // ===== JSON に書く =====
    // 現在の状態をJSONへダンプ書き出し
    void BodyPartsManager::SaveConfig() const {
        nlohmann::json root;
        root["parts"] = nlohmann::json::array();

        for (const BodyPart& part : bodyParts_) {
            if (!part.worldTransform) continue;

            nlohmann::json partJson;
            partJson["name"] = part.name;
            partJson["model"] = part.modelName;
            partJson["parent"] = part.parentName;
            // 最新のSRTパラメータをシリアライズ
            partJson["translation"] = WriteVector3(part.worldTransform->translation_);
            partJson["rotation"] = WriteVector3(part.worldTransform->rotation_);
            partJson["scale"] = WriteVector3(part.worldTransform->scale_);
            root["parts"].push_back(partJson);
        }

        std::ofstream file(configPath_);
        if (file.is_open()) {
            file << root.dump(4); // インデント4マスで見やすく整形出力
        }
    }

    //=============================================================================
    // 更新・描画
    //=============================================================================


    // ===== 更新 =====
    // 階層関係を考慮したトランスフォームマトリクス更新
    void BodyPartsManager::Update() {
        std::unordered_set<std::string> updated;  // 既に今フレーム計算済みのパーツを記録
        std::unordered_set<std::string> updating; // 循環参照を検出するためのスタック記録

        // ラムダ式による再帰関数で親の計算を先取り保障する
        std::function<void(BodyPart&)> updatePart = [&](BodyPart& part) {
            if (!part.worldTransform || updated.contains(part.name) || updating.contains(part.name)) return;
            updating.insert(part.name);

            // 自分に親が指定されていれば、先にその親パーツの行列を再帰更新して確定させる
            if (!part.parentName.empty()) {
                if (BodyPart* parent = FindBodyPart(part.parentName)) {
                    updatePart(*parent);
                }
            }
            // 親の行列が最新になった上で、自身のワールド行列を計算
            part.worldTransform->UpdateMatrix();
            // 最新計算結果をGPUの定数バッファへ即時転送
            part.worldTransform->TransferMatrix();

            updated.insert(part.name);
            updating.erase(part.name);
            };

        // 未更新のパーツを網羅するように走査
        for (BodyPart& part : bodyParts_) {
            updatePart(part);
        }
    }

    // ===== 登録パーツの一括描画 =====
    void BodyPartsManager::Draw(const Camera& camera) {
        for (BodyPart& part : bodyParts_) {
            if (part.model && part.worldTransform) {
                part.model->Draw(*part.worldTransform, camera);
            }
        }
    }

    // ===== 全パーツへの一括カラー変更 =====
    void BodyPartsManager::SetColor(const Vector4& color) {
        for (BodyPart& part : bodyParts_) {
            if (part.model) {
                part.model->SetColor(color);
            }
        }
    }

    //=============================================================================
    // 探す・取る
    //=============================================================================


    // ===== パーツの名称検索 (ノンコンスト版) =====
    BodyPartsManager::BodyPart* BodyPartsManager::FindBodyPart(const std::string& name) {
        for (BodyPart& part : bodyParts_) {
            if (part.name == name) return &part;
        }
        return nullptr;
    }

    // ===== パーツの名称検索 (コンスト版) =====
    const BodyPartsManager::BodyPart* BodyPartsManager::FindBodyPart(const std::string& name) const {
        for (const BodyPart& part : bodyParts_) {
            if (part.name == name) return &part;
        }
        return nullptr;
    }

    // ===== パーツのワールド行列 =====
    Matrix4x4 BodyPartsManager::GetPartWorldMatrix(const std::string& partName) const {
        if (partName.empty() && rootTransform_) {
            return rootTransform_->matWorld_;
        }
        const BodyPart* part = FindBodyPart(partName);
        if (part && part->worldTransform) {
            return part->worldTransform->matWorld_;
        }
        // 指定部位が存在しなければフォールバックとしてルートの行列を、ルートもなければ単位行列を返却
        return rootTransform_ ? rootTransform_->matWorld_ : Matrix4x4{};
    }

    //=============================================================================
    // エディタ（ImGui）
    //=============================================================================


    // ===== パーツの編集の欄 =====
    // デバッグ用のImGuiインゲームエディタのUI展開
    void BodyPartsManager::DrawEditor() {
#ifdef _DEBUG
        if (!ImGui::TreeNode("Body Parts Editor")) return;

        // --- 保存・読み直し ---
        if (ImGui::Button("Save Body Parts JSON")) {
            SaveConfig();
        }
        ImGui::SameLine();
        if (ImGui::Button("Reload Body Parts JSON")) {
            LoadConfig();
            ResolveBodyPartParents();
        }

        // --- パーツごとの欄 ---
        // 各パーツごとのコントロールUIを展開
        for (BodyPart& part : bodyParts_) {
            if (!part.worldTransform) continue;

            if (ImGui::TreeNode(part.name.c_str())) {
                ImGui::Text("Model: %s", part.modelName.c_str());

                // 親パーツ付け替え用のドロップダウンコンボボックスの構築
                const char* preview = part.parentName.empty() ? "(root)" : part.parentName.c_str();
                std::string comboLabel = "Parent##" + part.name;
                if (ImGui::BeginCombo(comboLabel.c_str(), preview)) {
                    if (ImGui::Selectable("(root)", part.parentName.empty())) {
                        part.parentName.clear();
                        ResolveBodyPartParents(); // 付け替えに連動してポインタ接続を再計算
                    }

                    for (const BodyPart& candidate : bodyParts_) {
                        if (candidate.name == part.name) continue; // 自分自身を親に選ぶのを禁止

                        if (ImGui::Selectable(candidate.name.c_str(), part.parentName == candidate.name)) {
                            part.parentName = candidate.name;
                            ResolveBodyPartParents(); // 付け替えに連動してポインタ接続を再計算
                        }
                    }
                    ImGui::EndCombo();
                }

                // SRTパラメータをドラッグ操作で直感的に調整
                std::string positionLabel = "Position##" + part.name;
                std::string rotationLabel = "Rotation##" + part.name;
                std::string scaleLabel = "Scale##" + part.name;
                ImGui::DragFloat3(positionLabel.c_str(), &part.worldTransform->translation_.x, 0.05f);
                ImGui::DragFloat3(rotationLabel.c_str(), &part.worldTransform->rotation_.x, 0.02f);
                ImGui::DragFloat3(scaleLabel.c_str(), &part.worldTransform->scale_.x, 0.02f, 0.01f, 100.0f);
                ImGui::TreePop();
            }
        }
        ImGui::TreePop();
#endif
    }
}