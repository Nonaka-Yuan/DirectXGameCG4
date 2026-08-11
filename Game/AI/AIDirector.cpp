#include "AIDirector.h"
#include <algorithm>

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

void AIDirector::Initialize() {
	holders_.clear();
	holders_.reserve(8);
	isPaused_ = false;
}

void AIDirector::SetPaused(bool paused) {
	if (isPaused_ == paused) {
		return;
	}
	isPaused_ = paused;

	// 止めている間、誰も攻撃権を返しに来ない。持ったままにすると
	// 再開したときに枠が埋まっていて誰も撃てなくなる
	if (isPaused_) {
		holders_.clear();
	}
}

void AIDirector::Update() {
	// 掴みっぱなしを時間で回収する。
	// 返し忘れや、撃つ前に落とされた敵が抱えたままだと全体が沈黙する
	for (auto it = holders_.begin(); it != holders_.end();) {
		++it->heldFrames;
		if (it->heldFrames > parameters_.holdLimitFrames) {
			it = holders_.erase(it);
		} else {
			++it;
		}
	}
}

int AIDirector::GetLimit(AttackType type) const {
	return (type == AttackType::Melee) ? parameters_.meleeTokens : parameters_.rangedTokens;
}

int AIDirector::GetUsedTokens(AttackType type) const {
	return static_cast<int>(std::count_if(holders_.begin(), holders_.end(),
		[type](const Holder& holder) { return holder.type == type; }));
}

bool AIDirector::RequestToken(const void* requester, AttackType type) {
	if (!requester || isPaused_) {
		return false;
	}

	// 既に持っている場合は保持を続ける。掴み直しで他の敵に横取りされないようにする
	for (Holder& holder : holders_) {
		if (holder.requester == requester) {
			if (holder.type == type) {
				holder.heldFrames = 0;
				return true;
			}
			// 種別を変えたい場合は一度返してから取り直す扱いにする
			holder.type = type;
			holder.heldFrames = 0;
			return true;
		}
	}

	if (GetUsedTokens(type) >= GetLimit(type)) {
		return false;
	}

	holders_.push_back({ requester, type, 0 });
	return true;
}

void AIDirector::ReleaseToken(const void* requester) {
	holders_.erase(
		std::remove_if(holders_.begin(), holders_.end(),
			[requester](const Holder& holder) { return holder.requester == requester; }),
		holders_.end());
}

bool AIDirector::HasToken(const void* requester) const {
	return std::any_of(holders_.begin(), holders_.end(),
		[requester](const Holder& holder) { return holder.requester == requester; });
}

void AIDirector::DrawImGui() {
#ifdef _DEBUG
	if (!ImGui::CollapsingHeader("AI Director")) {
		return;
	}

	// ボタン本体は常時見える側に1つだけ置く。同じラベルで2回描くと
	// ImGuiのIDが衝突して、片方がまともに動かなくなる
	if (isPaused_) {
		ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "PAUSED");
	}

	ImGui::Text("Ranged : %d / %d", GetUsedTokens(AttackType::Ranged), parameters_.rangedTokens);
	ImGui::Text("Melee  : %d / %d", GetUsedTokens(AttackType::Melee), parameters_.meleeTokens);

	// ImGuiのフォントが日本語を持っていないので、表示文字列はASCIIにすること
	ImGui::TextDisabled("Tune difficulty here, not per-enemy stats");
	ImGui::DragInt("Ranged Tokens", &parameters_.rangedTokens, 1, 0, 8);
	ImGui::DragInt("Melee Tokens", &parameters_.meleeTokens, 1, 0, 8);
	ImGui::DragInt("Hold Limit (F)", &parameters_.holdLimitFrames, 1, 10, 600);

	if (ImGui::Button("Release All")) {
		holders_.clear();
	}
#endif
}

void AIDirector::DrawPauseButton() {
#ifdef _DEBUG
	// ボタンを押すと isPaused_ が反転するので、見た目の判定は必ずこの控えを使う。
	// メンバを直接見ると Push と Pop で違う値になり、
	// ImGui のスタイルスタックが壊れてアサートで落ちる
	const bool wasPaused = isPaused_;

	// 止まっている間は赤くしておく。止めたことを忘れて
	// 「敵が撃ってこない」と悩むのを防ぐため
	if (wasPaused) {
		ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.7f, 0.2f, 0.2f, 1.0f));
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.8f, 0.3f, 0.3f, 1.0f));
	}

	if (ImGui::Button(wasPaused ? "Resume Enemy AI" : "Stop Enemy AI", ImVec2(160.0f, 0.0f))) {
		SetPaused(!wasPaused);
	}

	if (wasPaused) {
		ImGui::PopStyleColor(2);
		ImGui::SameLine();
		ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "PAUSED");
	}
#endif
}
