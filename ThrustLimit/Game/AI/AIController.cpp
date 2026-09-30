#include "AIController.h"
#include <cmath>

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

using namespace MyMath;

namespace {
	constexpr float kDirectionEpsilon = 0.0001f;
}

void AIController::Initialize(AIDirector* director, const AIBehaviorTable* table, uint32_t randomSeed) {
	director_ = director;
	table_ = table;
	random_.seed(randomSeed);

	Reset();
}

void AIController::Reset() {
	// 攻撃権を持ったまま場を去らせない。返し忘れると枠が埋まったままになります
	if (holdsToken_ && director_) {
		director_->ReleaseToken(this);
	}

	currentAction_ = AIAction::Wait;
	currentZone_ = nullptr;
	remainingFrames_ = 0;
	holdsToken_ = false;
	isActionFirstFrame_ = false;

	// **溜めてある入力を捨てます。** ここを残すと、前の個体が撃とうとしていた1発が
	// 次に湧いた機体から出ます（遅延のぶんだけ後から届くため）
	commandHistory_.fill(InputCommand{});
	historyCursor_ = 0;
	delayedCommand_ = InputCommand{};
}

Vector3 AIController::GetDirectionToTarget() const {
	Vector3 toTarget = situation_.targetPosition - situation_.selfPosition;
	toTarget.y = 0.0f;

	float length = Length(toTarget);
	if (length <= kDirectionEpsilon) {
		return { 0.0f, 0.0f, 0.0f };
	}
	return toTarget * (1.0f / length);
}

void AIController::PickAction() {
	// 攻撃権を握ったまま次の行動に移らない。返し忘れると全体が沈黙する
	if (holdsToken_ && director_) {
		director_->ReleaseToken(this);
		holdsToken_ = false;
	}

	currentAction_ = AIAction::Wait;
	remainingFrames_ = 30;

	if (!table_ || !situation_.hasTarget) {
		return;
	}

	Vector3 toTarget = situation_.targetPosition - situation_.selfPosition;
	toTarget.y = 0.0f;
	currentZone_ = &table_->SelectZone(Length(toTarget));

	// 選べない行動を除いてから重みを合計する。
	// 先に抽選してから弾くと、弾かれた回数だけ待機が増えて動きが鈍る
	std::vector<const AIActionEntry*> candidates;
	int totalWeight = 0;
	for (const AIActionEntry& entry : currentZone_->actions) {
		// ブーストが乏しいときは飛ぶ行動を選ばない。
		// これが無いとオーバーヒートしっぱなしで的になる
		bool usesBoost = (entry.action == AIAction::BoostDash || entry.action == AIAction::Step);
		if (usesBoost && situation_.boostRate < parameters_.boostSaveRate) {
			continue;
		}

		candidates.push_back(&entry);
		totalWeight += entry.weight;
	}

	if (candidates.empty() || totalWeight <= 0) {
		return;
	}

	std::uniform_int_distribution<int> distribution(0, totalWeight - 1);
	int roll = distribution(random_);

	const AIActionEntry* chosen = candidates.back();
	for (const AIActionEntry* entry : candidates) {
		roll -= entry->weight;
		if (roll < 0) {
			chosen = entry;
			break;
		}
	}

	// 攻撃権が取れなければ、その行動は諦めて牽制（横移動）に回す。
	// ここで待機にすると、トークンを持てない敵が棒立ちになって不自然になる
	if (chosen->requiresToken) {
		if (!director_ || !director_->RequestToken(this, chosen->tokenType)) {
			currentAction_ = AIAction::Strafe;
			remainingFrames_ = 30;
			isActionFirstFrame_ = true;
			std::uniform_int_distribution<int> coin(0, 1);
			strafeSign_ = coin(random_) ? 1.0f : -1.0f;
			return;
		}
		holdsToken_ = true;
	}

	currentAction_ = chosen->action;
	remainingFrames_ = (std::max)(1, chosen->durationFrames);
	// 「押した瞬間」の入力はこのフレームだけ出す（BDの初動が毎フレーム走らないように）
	isActionFirstFrame_ = true;

	std::uniform_int_distribution<int> coin(0, 1);
	strafeSign_ = coin(random_) ? 1.0f : -1.0f;
}

InputCommand AIController::BuildCommand() const {
	InputCommand command;

	if (!situation_.hasTarget || situation_.isDefeated) {
		return command;
	}

	// 移動の基準は「自機→対象」の向きに設定されている前提。
	// つまり move.y が +1 で対象へ近づき、move.x が +1 で右へ回り込む
	switch (currentAction_) {
	case AIAction::Wait:
		break;

	case AIAction::Approach:
		command.move = { 0.0f, 1.0f };
		break;

	case AIAction::Retreat:
		command.move = { 0.0f, -1.0f };
		break;

	case AIAction::Strafe:
		command.move = { strafeSign_, 0.0f };
		break;

	case AIAction::Step:
		command.move = { strafeSign_, 0.0f };
		command.stepTrigger = true;
		break;

	case AIAction::BoostDash:
		command.move = { 0.0f, 1.0f };
		// **発動の入力は最初の1フレームだけ。** 立てっぱなしにすると BD 中も
		// 毎フレーム発動判定が通り、初動コスト(12)が毎フレーム引かれて
		// 8フレームでオーバーヒートします（状態も入り直すのでモーションも進みません）。
		// 人間のコントローラも2度押しを検出したフレームにしか立てません
		command.boostDashTrigger = isActionFirstFrame_;
		// 押しっぱなしはこちら。ジャンプを握っているあいだ BD が続きます
		command.jump = true;
		break;

	case AIAction::Shot:
		// 撃ちながら少し横へ動く。棒立ちで撃つと的になる
		command.move = { strafeSign_ * 0.5f, 0.0f };
		command.shotTrigger = true;
		command.shot = true;
		break;

	case AIAction::Melee:
		// 前進しながら振る。突進の誘導は技側（ActionData::advance）が持っているので、
		// ここは「格闘ボタンを押す」以上のことをしない。
		// 移動入力を止めないのは、技が canMove でない場合に ActionSystem が伏せてくれるため
		command.move = { 0.0f, 1.0f };
		command.meleeTrigger = true;
		command.melee = true;
		break;
	}

	return command;
}

void AIController::Update() {
	InputCommand raw;

	const bool isPaused = director_ && director_->IsPaused();

	if (isPaused || situation_.isActionLocked || situation_.isDefeated) {
		// 行動不能・撃破・停止中は攻撃権を返す。抱えたままだと他の敵が撃てなくなる
		if (holdsToken_ && director_) {
			director_->ReleaseToken(this);
			holdsToken_ = false;
		}
		currentAction_ = AIAction::Wait;
		remainingFrames_ = 0;
		isActionFirstFrame_ = false;

		// ここで抽選し直すと、返したばかりの攻撃権を同じフレームで取り直してしまう。
		// 動けるようになったフレームに選び直す
	} else {
		if (--remainingFrames_ <= 0) {
			PickAction();
		}
		raw = BuildCommand();
		// 「押した瞬間」を消化する。次のフレームからは押しっぱなしぶんだけが出る
		isActionFirstFrame_ = false;
	}

	// 生成した入力をそのまま出さず、reactionDelayFrames ぶん前のものを出す
	int delay = std::clamp(parameters_.reactionDelayFrames, 0, kMaxReactionDelay - 1);

	commandHistory_[historyCursor_] = raw;
	int readIndex = (historyCursor_ - delay + kMaxReactionDelay) % kMaxReactionDelay;
	delayedCommand_ = commandHistory_[readIndex];

	historyCursor_ = (historyCursor_ + 1) % kMaxReactionDelay;
}

const char* AIController::GetZoneName() const {
	return (currentZone_ && !currentZone_->name.empty()) ? currentZone_->name.c_str() : "-";
}

const char* AIController::GetActionName(AIAction action) {
	switch (action) {
	case AIAction::Wait:      return "Wait";
	case AIAction::Approach:  return "Approach";
	case AIAction::Retreat:   return "Retreat";
	case AIAction::Strafe:    return "Strafe";
	case AIAction::Step:      return "Step";
	case AIAction::BoostDash: return "BoostDash";
	case AIAction::Shot:      return "Shot";
	case AIAction::Melee:     return "Melee";
	}
	return "Unknown";
}

const char* AIController::GetActionName() const {
	return GetActionName(currentAction_);
}

void AIController::DrawImGui(const char* label) {
#ifdef _DEBUG
	if (!ImGui::CollapsingHeader(label)) {
		return;
	}

	ImGui::PushID(label);

	Vector3 toTarget = situation_.targetPosition - situation_.selfPosition;
	toTarget.y = 0.0f;

	ImGui::Text("Zone   : %s  (dist %.1f)", GetZoneName(), Length(toTarget));
	ImGui::Text("Action : %s  (%d F left)%s",
		GetActionName(), (std::max)(remainingFrames_, 0), holdsToken_ ? "  [TOKEN]" : "");
	ImGui::Text("Boost  : %.0f%%%s", situation_.boostRate * 100.0f,
		situation_.isActionLocked ? "   [LOCKED]" : "");

	ImGui::DragInt("Reaction Delay (F)", &parameters_.reactionDelayFrames, 1, 0, kMaxReactionDelay - 1);
	ImGui::SliderFloat("Boost Save Rate", &parameters_.boostSaveRate, 0.0f, 1.0f);

	ImGui::PopID();
#endif
}
