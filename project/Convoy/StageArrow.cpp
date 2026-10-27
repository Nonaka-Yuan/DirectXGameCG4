#include "StageArrow.h"
#include "Stage.h"
#include <cmath>
#include <numbers>

using namespace EwanEngine;
using namespace MyMath;

namespace {
	/// <summary>右端から何マス手前の列に置くか</summary>
	constexpr int kTilesFromEnd = 4;
	/// <summary>床の上からの高さ（矢印の中心。プレイヤーの胸くらい）</summary>
	constexpr float kHeightAboveFloor = 12.2f;
	/// <summary>奥へずらす量。ブロックの奥の面（Z = 1）より少し奥にして、キャラクターの後ろに出す</summary>
	constexpr float kDepth = 1.3f;

	/// <summary>矢印の大きさ。軸の長さ（半分）・線の太さ（半分）・山の1本の長さ（半分）・厚み（半分）</summary>
	constexpr float kShaftHalfLength = 1.1f;
	constexpr float kStrokeHalf = 0.17f;
	constexpr float kHeadHalfLength = 0.6f;
	constexpr float kHalfDepth = 0.12f;

	/// <summary>右へ揺れる幅と、1往復のフレーム数</summary>
	constexpr float kBobAmount = 0.5f;
	constexpr int kBobFrames = 50;

	/// <summary>光り方。黄色と白の間を揺れる（ライトを当てないので色がそのまま出る）</summary>
	constexpr Vector4 kColorA = { 1.0f, 0.8f, 0.15f, 1.0f };
	constexpr Vector4 kColorB = { 1.0f, 1.0f, 0.75f, 1.0f };
}

void StageArrow::Initialize() {
	model_ = Model::CreateFromOBJ("block");
	model_->SetLightingMode(Model::LightingMode::kNone);
	// 板の絵は使わず白一色に色を掛ける
	whiteTexture_ = TextureManager::GetInstance()->Load(EngineAsset("resources/white1x1.png"));
	for (WorldTransform& transform : transforms_) {
		transform.Initialize();
	}
	color_.Initialize();
	color_.SetColor(kColorA);
	isVisible_ = false;
	timer_ = 0;
}

void StageArrow::Update(const Stage& stage) {
	isVisible_ = !stage.GetNextStage().empty() && stage.GetWidth() > kTilesFromEnd;
	if (!isVisible_) {
		return;
	}
	++timer_;

	// 置く列の、いちばん下の床の上（下から見て、ブロックの上が初めて空いている段）
	const int column = stage.GetWidth() - 1 - kTilesFromEnd;
	int floorRow = 0;
	while (floorRow < stage.GetHeight() && stage.IsSolid(column, floorRow)) {
		++floorRow;
	}
	const float floorY = floorRow * Stage::kTileSize;

	// 右へ「ぐっ、ぐっ」と押し出すように揺らす（右へ行って戻る）
	const float phase = static_cast<float>(timer_ % kBobFrames) / kBobFrames;
	const float bob = std::sin(phase * std::numbers::pi_v<float>) * kBobAmount;
	const Vector3 center = { (column + 0.5f) * Stage::kTileSize + bob, floorY + kHeightAboveFloor, kDepth };

	// 軸: 中心から右へ伸ばす。先は山の付け根に少し重ねる
	WorldTransform& shaft = transforms_[0];
	shaft.scale_ = { kShaftHalfLength, kStrokeHalf, kHalfDepth };
	shaft.rotation_ = { 0.0f, 0.0f, 0.0f };
	shaft.translation_ = center;

	// 山: 先端（軸の右端）から左上・左下へ 45 度の2本
	const float tipX = center.x + kShaftHalfLength;
	const float diagonal = std::numbers::pi_v<float> * 0.25f;
	const float offset = (kHeadHalfLength - kStrokeHalf) * std::cos(diagonal);
	WorldTransform& upper = transforms_[1];
	upper.scale_ = { kHeadHalfLength, kStrokeHalf, kHalfDepth };
	upper.rotation_ = { 0.0f, 0.0f, -diagonal };
	upper.translation_ = { tipX - offset, center.y + offset, center.z };
	WorldTransform& lower = transforms_[2];
	lower.scale_ = { kHeadHalfLength, kStrokeHalf, kHalfDepth };
	lower.rotation_ = { 0.0f, 0.0f, diagonal };
	lower.translation_ = { tipX - offset, center.y - offset, center.z };

	for (WorldTransform& transform : transforms_) {
		transform.UpdateMatrix();
		transform.TransferMatrix();
	}

	const float glow = 0.5f + 0.5f * std::sin(static_cast<float>(timer_) * 2.0f * std::numbers::pi_v<float> / kBobFrames);
	color_.SetColor({
		kColorA.x + (kColorB.x - kColorA.x) * glow,
		kColorA.y + (kColorB.y - kColorA.y) * glow,
		kColorA.z + (kColorB.z - kColorA.z) * glow,
		1.0f,
	});
}

void StageArrow::Draw(const Camera& camera) {
	if (!isVisible_) {
		return;
	}
	for (const WorldTransform& transform : transforms_) {
		model_->Draw(transform, camera, whiteTexture_, &color_);
	}
}
