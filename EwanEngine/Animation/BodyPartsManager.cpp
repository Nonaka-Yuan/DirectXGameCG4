#include "BodyPartsManager.h"
#include "3D/Model.h"
#include "3D/Camera.h"
#include "3D/WorldTransform.h"
#include "Debug/ImGuiManager.h"
#include "Math/JsonConverter.h"
#include <fstream>
#include <functional>
#include "externals/nlohmann/json.hpp"

using namespace MyMath;

namespace EwanEngine {

    BodyPartsManager::BodyPartsManager() {}

    void BodyPartsManager::Initialize(WorldTransform* rootTransform, const std::string& configPath) {
        rootTransform_ = rootTransform;
        configPath_ = configPath;

        LoadConfig();
        if (bodyParts_.empty()) {
            BuildDefaultBodyParts();
        }
        ResolveBodyPartParents();
    }

    void BodyPartsManager::BuildDefaultBodyParts() {
        bodyParts_.clear();
        // デフォルトパーツが必要な場合はここに追加
    }

    void BodyPartsManager::ResolveBodyPartParents() {
        for (BodyPart& part : bodyParts_) {
            if (!part.worldTransform) continue;

            // 基本はルートにアタッチ
            part.worldTransform->parent_ = rootTransform_;

            if (part.parentName.empty() || part.parentName == part.name) {
                continue;
            }

            if (BodyPart* parent = FindBodyPart(part.parentName)) {
                part.worldTransform->parent_ = parent->worldTransform.get();
            }
        }
    }

    void BodyPartsManager::LoadConfig() {
        bodyParts_.clear();

        std::ifstream file(configPath_);
        if (!file.is_open()) return;

        nlohmann::json root;
        try {
            file >> root;
            if (!root.contains("parts") || !root.at("parts").is_array()) return;

            for (const nlohmann::json& partJson : root.at("parts")) {
                BodyPart part;
                part.name = partJson.value("name", "");
                part.modelName = partJson.value("model", "");
                part.parentName = partJson.value("parent", "");

                if (part.name.empty() || part.modelName.empty()) continue;

                part.model = Model::CreateFromOBJ(part.modelName);
                part.worldTransform = std::make_unique<WorldTransform>();
                part.worldTransform->Initialize();
                part.worldTransform->translation_ = ReadVector3(partJson, "translation", { 0.0f, 0.0f, 0.0f });
                part.worldTransform->rotation_ = ReadVector3(partJson, "rotation", { 0.0f, 0.0f, 0.0f });
                part.worldTransform->scale_ = ReadVector3(partJson, "scale", { 1.0f, 1.0f, 1.0f });

                bodyParts_.push_back(std::move(part));
            }
        } catch (...) {
            bodyParts_.clear();
        }
    }

    void BodyPartsManager::SaveConfig() const {
        nlohmann::json root;
        root["parts"] = nlohmann::json::array();

        for (const BodyPart& part : bodyParts_) {
            if (!part.worldTransform) continue;

            nlohmann::json partJson;
            partJson["name"] = part.name;
            partJson["model"] = part.modelName;
            partJson["parent"] = part.parentName;
            partJson["translation"] = WriteVector3(part.worldTransform->translation_);
            partJson["rotation"] = WriteVector3(part.worldTransform->rotation_);
            partJson["scale"] = WriteVector3(part.worldTransform->scale_);
            root["parts"].push_back(partJson);
        }

        std::ofstream file(configPath_);
        if (file.is_open()) {
            file << root.dump(4);
        }
    }

    void BodyPartsManager::Update() {
        std::unordered_set<std::string> updated;
        std::unordered_set<std::string> updating;

        std::function<void(BodyPart&)> updatePart = [&](BodyPart& part) {
            if (!part.worldTransform || updated.contains(part.name) || updating.contains(part.name)) return;
            updating.insert(part.name);

            if (!part.parentName.empty()) {
                if (BodyPart* parent = FindBodyPart(part.parentName)) {
                    updatePart(*parent);
                }
            }
            part.worldTransform->UpdateMatrix();
            part.worldTransform->TransferMatrix();
            updated.insert(part.name);
            updating.erase(part.name);
            };

        for (BodyPart& part : bodyParts_) {
            updatePart(part);
        }
    }

    void BodyPartsManager::Draw(const Camera& camera) {
        for (BodyPart& part : bodyParts_) {
            if (part.model && part.worldTransform) {
                part.model->Draw(*part.worldTransform, camera);
            }
        }
    }

    void BodyPartsManager::SetColor(const Vector4& color) {
        for (BodyPart& part : bodyParts_) {
            if (part.model) {
                part.model->SetColor(color);
            }
        }
    }

    BodyPartsManager::BodyPart* BodyPartsManager::FindBodyPart(const std::string& name) {
        for (BodyPart& part : bodyParts_) {
            if (part.name == name) return &part;
        }
        return nullptr;
    }

    const BodyPartsManager::BodyPart* BodyPartsManager::FindBodyPart(const std::string& name) const {
        for (const BodyPart& part : bodyParts_) {
            if (part.name == name) return &part;
        }
        return nullptr;
    }

    Matrix4x4 BodyPartsManager::GetPartWorldMatrix(const std::string& partName) const {
        if (partName.empty() && rootTransform_) {
            return rootTransform_->matWorld_;
        }
        const BodyPart* part = FindBodyPart(partName);
        if (part && part->worldTransform) {
            return part->worldTransform->matWorld_;
        }
        // 見つからなければルートの行列を返す
        return rootTransform_ ? rootTransform_->matWorld_ : Matrix4x4{};
    }

    void BodyPartsManager::DrawEditor() {
#ifdef _DEBUG
        if (!ImGui::TreeNode("Body Parts Editor")) return;

        if (ImGui::Button("Save Body Parts JSON")) {
            SaveConfig();
        }
        ImGui::SameLine();
        if (ImGui::Button("Reload Body Parts JSON")) {
            LoadConfig();
            ResolveBodyPartParents();
        }

        for (BodyPart& part : bodyParts_) {
            if (!part.worldTransform) continue;

            if (ImGui::TreeNode(part.name.c_str())) {
                ImGui::Text("Model: %s", part.modelName.c_str());

                const char* preview = part.parentName.empty() ? "(root)" : part.parentName.c_str();
                std::string comboLabel = "Parent##" + part.name;
                if (ImGui::BeginCombo(comboLabel.c_str(), preview)) {
                    if (ImGui::Selectable("(root)", part.parentName.empty())) {
                        part.parentName.clear();
                        ResolveBodyPartParents();
                    }

                    for (const BodyPart& candidate : bodyParts_) {
                        if (candidate.name == part.name) continue;

                        if (ImGui::Selectable(candidate.name.c_str(), part.parentName == candidate.name)) {
                            part.parentName = candidate.name;
                            ResolveBodyPartParents();
                        }
                    }
                    ImGui::EndCombo();
                }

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