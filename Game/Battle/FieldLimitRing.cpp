#include "FieldLimitRing.h"

#include <algorithm>

using namespace EwanEngine;
using namespace MyMath;

void FieldLimitRing::Initialize() {
	model_ = Model::CreateFromOBJ("fieldLimit");

	// 無照明。地面の明るさや太陽の向きでリングの色が変わると、
	// 「制限」という記号として読めなくなります
	model_->SetLightingMode(Model::LightingMode::kNone);

	// 加算で乗せる。黒いところは何も足さないので、テクスチャにアルファは要りません。
	// PreDraw の引数ではなくモデル側に持たせる必要があります（Model::SetBlendMode 参照）
	model_->SetBlendMode(BlendMode::kAdd);

	objectColor_ = std::make_unique<ObjectColor>();
	objectColor_->Initialize();

	worldTransform_.Initialize();
}

void FieldLimitRing::Update(const FieldBoundsParameters& bounds, float proximity) {
	// --- 位置と大きさは毎フレーム制限から作り直す ---
	// ここをキャッシュすると、ImGuiで半径を変えたときにリングだけ取り残されます
	worldTransform_.scale_ = { bounds.radius, 1.0f, bounds.radius };
	worldTransform_.translation_ = bounds.center;
	worldTransform_.translation_.y += kHeightOffset;
	worldTransform_.UpdateMatrix();
	worldTransform_.TransferMatrix();

	// --- 模様を流す ---
	uvScroll_ += kScrollPerFrame;
	if (uvScroll_ >= 1.0f) {
		// 増やしっぱなしにすると float の精度が落ちて模様がガタつきます。
		// UVはWRAPなので1周ぶん引いても見た目は変わりません
		uvScroll_ -= 1.0f;
	}
	model_->SetUVTranslate({ uvScroll_, 0.0f, 0.0f });

	// --- 濃さ ---
	float target = std::clamp(proximity, 0.0f, 1.0f);
	displayedIntensity_ += (target - displayedIntensity_) * kFadeRate;

	// 接触している間だけ上乗せして、「これ以上進めない」を分かりやすくする
	float intensity = displayedIntensity_;
	if (target >= 1.0f) {
		intensity = std::min(1.0f, intensity + kTouchBoost);
	}

	// 加算合成なので、アルファがそのまま「画面に足す量」の倍率になります
	// （kAdd は SrcBlend = SRC_ALPHA / DestBlend = ONE）
	objectColor_->SetColor({ 1.0f, 1.0f, 1.0f, intensity });
}

void FieldLimitRing::Draw(const Camera& camera) {
	if (!isVisible_ || !model_) {
		return;
	}
	// 完全に透明なら描かない。加算では何も足さないので絵は変わらず、
	// フィールド中央にいる間ずっと素通しのドローを積む意味がありません
	if (objectColor_->GetColor().w <= 0.001f) {
		return;
	}

	// ブレンドは Model::PreDraw のバッチ単位で決まるので、リング専用のバッチを開きます。
	// 不透明を描き終えた後に呼んでください（GameScene::Draw を参照）
	Model::PreDraw(BlendMode::kAdd);
	model_->Draw(worldTransform_, camera, objectColor_.get());
	Model::PostDraw();
}

void FieldLimitRing::DrawImGui() {
#ifdef _DEBUG
	if (ImGui::TreeNode("Field Limit Ring")) {
		ImGui::Checkbox("Visible", &isVisible_);
		ImGui::Text("Intensity : %.2f", displayedIntensity_);
		ImGui::Text("UV Scroll : %.3f", uvScroll_);
		ImGui::TreePop();
	}
#endif
}
