#include "Status.h"
#include <algorithm>

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

void Status::Initialize() {
	hp_ = parameters_.maxHp;
	downValue_ = 0.0f;
	framesSinceLastHit_ = parameters_.downValueKeepFrames + parameters_.downValueRecoverFrames;
	damageCorrection_ = 1.0f;
	invincibleFrames_ = 0;
	hitsThisFrame_ = 0;

	// 練習の的の指定も戻す。**プールの枠は使い回されます。**
	// ここで戻さないと、練習で的にした個体が、次の戦闘で削れない敵として出てきます
	// （実際そうなりました。練習の後にミッションへ行くと敵が減りませんでした）
	isInvulnerable_ = false;
}

void Status::Update() {
	// 同フレームの多段ヒット制限は毎フレーム解除する
	hitsThisFrame_ = 0;

	if (invincibleFrames_ > 0) {
		--invincibleFrames_;
	}

	if (framesSinceLastHit_ < parameters_.downValueKeepFrames + parameters_.downValueRecoverFrames) {
		++framesSinceLastHit_;
	}

	// 一定時間当たらなければダウン値と補正が戻る。
	// これが無いと、時間をかけて削るだけで確実に強制ダウンを取れてしまい、
	// コンボを繋ぐ意味が無くなる
	if (framesSinceLastHit_ >= parameters_.downValueKeepFrames) {
		int elapsed = framesSinceLastHit_ - parameters_.downValueKeepFrames;
		if (parameters_.downValueRecoverFrames <= 0 || elapsed >= parameters_.downValueRecoverFrames) {
			downValue_ = 0.0f;
			damageCorrection_ = 1.0f;
		}
	}
}

bool Status::IsHittable() const {
	if (IsDefeated()) {
		return false;
	}
	if (invincibleFrames_ > 0) {
		return false;
	}
	return hitsThisFrame_ < parameters_.maxHitsPerFrame;
}

Status::HitResult Status::ApplyHit(const HitInfo& hit) {
	HitResult result;

	if (!IsHittable()) {
		return result; // accepted は false のまま
	}

	++hitsThisFrame_;
	framesSinceLastHit_ = 0;

	// 補正は「このヒットに適用してから」次のために下げる。
	// 先に下げると初段から目減りしてしまう
	result.appliedDamage = hit.damage * damageCorrection_;
	damageCorrection_ = (std::max)(
		parameters_.minDamageCorrection,
		damageCorrection_ - parameters_.damageCorrectionStep);

	// 練習用の的はHPだけ減りません。**火花もよろけもダウンも今までどおり出ます** —
	// 倒してしまわずに、技の当たり方と連撃の繋がりを確かめるためのものです。
	// `appliedDamage` は計算したまま返すので、表示や検証には使えます
	if (!isInvulnerable_) {
		hp_ -= result.appliedDamage;
		if (hp_ <= 0.0f) {
			hp_ = 0.0f;
			result.causedDefeat = true;
		}
	}

	downValue_ += hit.downValue;

	// 技がよろけ指定でも、ダウン値が上限に達していれば強制ダウンへ昇格する。
	// 撃破された場合も倒れる
	result.causedDown = (hit.reaction == HitReaction::Down)
		|| (downValue_ >= parameters_.downValueLimit)
		|| result.causedDefeat;

	result.accepted = true;
	return result;
}

void Status::OnStandUp() {
	// 起き上がりざまに撃たれ続けると1v多数で永久に動けなくなる。
	// ここの無敵が唯一の逃げ道なので、短くしすぎないこと
	invincibleFrames_ = parameters_.invincibleFramesAfterDown;
	downValue_ = 0.0f;
	damageCorrection_ = 1.0f;
}

void Status::DrawImGui() {
#ifdef _DEBUG
	ImGui::Text("HP    : %.0f / %.0f", hp_, parameters_.maxHp);
	ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.3f, 0.9f, 0.4f, 1.0f));
	ImGui::ProgressBar(GetHpRate(), ImVec2(-1.0f, 0.0f));
	ImGui::PopStyleColor();

	ImGui::Text("Down  : %.2f / %.2f%s", downValue_, parameters_.downValueLimit,
		IsInvincible() ? "   [INVINCIBLE]" : "");
	ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(1.0f, 0.7f, 0.2f, 1.0f));
	ImGui::ProgressBar(GetDownValueRate(), ImVec2(-1.0f, 0.0f));
	ImGui::PopStyleColor();

	ImGui::Text("Correct: x%.2f", damageCorrection_);
	if (IsDefeated()) {
		ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "DEFEATED");
	}

	if (ImGui::TreeNode("Status Parameters")) {
		ImGui::DragFloat("Max HP", &parameters_.maxHp, 10.0f, 1.0f, 5000.0f);
		ImGui::DragFloat("Down Value Limit", &parameters_.downValueLimit, 0.1f, 0.5f, 20.0f);
		ImGui::DragInt("Down Keep Frames", &parameters_.downValueKeepFrames, 1, 0, 600);
		ImGui::DragInt("Down Recover Frames", &parameters_.downValueRecoverFrames, 1, 0, 600);
		ImGui::DragFloat("Correction Step", &parameters_.damageCorrectionStep, 0.01f, 0.0f, 0.5f);
		ImGui::DragFloat("Min Correction", &parameters_.minDamageCorrection, 0.01f, 0.0f, 1.0f);
		ImGui::DragInt("Invincible After Down", &parameters_.invincibleFramesAfterDown, 1, 0, 300);
		ImGui::DragInt("Max Hits / Frame", &parameters_.maxHitsPerFrame, 1, 1, 8);
		ImGui::TreePop();
	}
#endif
}
