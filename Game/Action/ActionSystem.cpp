#include "ActionSystem.h"
#include <cmath>

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

using namespace MyMath;

void ActionSystem::Initialize(const ActionTable* table) {
	table_ = table;
	phase_ = Phase::None;
	phaseFrame_ = 0;
	actionFrame_ = 0;
	currentIndex_ = -1;

	size_t count = table_ ? table_->GetCount() : 0;
	ammo_.assign(count, 0);
	reloadTimers_.assign(count, 0);

	// 開幕は満タンから始める
	for (size_t i = 0; i < count; ++i) {
		ammo_[i] = table_->Get(i).ammoMax;
	}
}

void ActionSystem::Update(const InputCommand& command, const Context& context) {
	if (!table_) {
		return;
	}

	UpdateReload();

	// 着地硬直やオーバーヒート中は技を出せない。進行中の技も畳む
	if (context.isActionLocked) {
		if (phase_ != Phase::None) {
			ChangePhase(Phase::None);
			currentIndex_ = -1;
		}
		return;
	}

	if (phase_ == Phase::None) {
		if (!TryStartAction(command)) {
			return;
		}
	}

	// 入力を受けたフレームも技の1フレーム目として数える。
	// ここで数え始めないと startup=12 の技が入力から13フレーム目に出てしまい、
	// JSONに書いた発生フレームと実際が1ずれる
	++phaseFrame_;
	++actionFrame_;

	// キャンセルはフレームを進めた後の値で判定する（cancelFrom=14 なら14フレーム目から通る）。
	// 成立したら移動入力を伏せるのもやめるので、同じフレームのうちに Locomotion がステップへ入れる
	if (TryCancel(command)) {
		return;
	}

	const ActionData& action = table_->Get(static_cast<size_t>(currentIndex_));

	switch (phase_) {
	case Phase::Startup:
		if (phaseFrame_ >= action.startup) {
			ChangePhase(Phase::Active);
			// 持続の初日に1発出す。発生フレームの意味をここで確定させる
			FireBullet(context);
		}
		break;

	case Phase::Active:
		if (phaseFrame_ >= action.active) {
			ChangePhase(Phase::Recovery);
		}
		break;

	case Phase::Recovery:
		if (phaseFrame_ >= action.recovery) {
			ChangePhase(Phase::None);
			currentIndex_ = -1;
		}
		break;

	case Phase::None:
		break;
	}
}

bool ActionSystem::TryStartAction(const InputCommand& command) {
	// 優先度は メイン → サブ → 特射 → 格闘 の順。
	// M2で実装があるのはメインだけだが、順序は先に決めておく
	if (TryStartOne(ActionInput::Shot, command.shotTrigger)) { return true; }
	if (TryStartOne(ActionInput::Sub, command.subTrigger)) { return true; }
	if (TryStartOne(ActionInput::Special, command.specialTrigger)) { return true; }
	if (TryStartOne(ActionInput::Melee, command.meleeTrigger)) { return true; }
	return false;
}

bool ActionSystem::TryStartOne(ActionInput input, bool triggered) {
	if (!triggered) {
		return false;
	}

	int index = table_->IndexOf(input);
	if (index < 0) {
		return false; // この機体はその技を持っていない
	}

	// 弾切れ。リロードを待つ
	if (ammo_[static_cast<size_t>(index)] <= 0) {
		return false;
	}

	// 撃つと決まった時点で1発減らす。発生中に撃ち直せないようにするため、
	// 発射の瞬間ではなく入力を受けた瞬間に消費する
	--ammo_[static_cast<size_t>(index)];

	currentIndex_ = index;
	actionFrame_ = 0;
	ChangePhase(Phase::Startup);

	// 発生0フレームの技は、この後の switch が同じフレームで Active へ送って発射します
	return true;
}

bool ActionSystem::TryCancel(const InputCommand& command) {
	if (currentIndex_ < 0) {
		return false;
	}

	const ActionData& action = table_->Get(static_cast<size_t>(currentIndex_));
	if (action.cancelInto.empty() || actionFrame_ < action.cancelFrom) {
		return false;
	}

	// ステップとBDのどちらかが要求されていて、かつそれが許可されていればキャンセル成立。
	// 実際にステップできるか（ゲージが足りるか）は Locomotion の判断なので、
	// ここで弾かれた場合は技だけ終わって何も出ない形になる
	bool wantsStep = command.stepTrigger && action.CanCancelInto(CancelTarget::Step);
	bool wantsBoostDash = command.boostDashTrigger && action.CanCancelInto(CancelTarget::BoostDash);
	if (!wantsStep && !wantsBoostDash) {
		return false;
	}

	ChangePhase(Phase::None);
	currentIndex_ = -1;
	return true;
}

void ActionSystem::FireBullet(const Context& context) {
	if (!context.bullets || currentIndex_ < 0) {
		return;
	}

	const ActionData& action = table_->Get(static_cast<size_t>(currentIndex_));
	const BulletSpec& spec = action.bullet;

	// 銃口位置。機体ローカルのオフセットを機体の向きで回してから足す。
	// 本来はボーンから取りたいが、Model に骨の姿勢を取り出すAPIが無いので当面はこの形
	float sinYaw = std::sin(context.facingYaw);
	float cosYaw = std::cos(context.facingYaw);
	Vector3 muzzle = context.position;
	muzzle.x += spec.muzzleOffset.x * cosYaw + spec.muzzleOffset.z * sinYaw;
	muzzle.y += spec.muzzleOffset.y;
	muzzle.z += -spec.muzzleOffset.x * sinYaw + spec.muzzleOffset.z * cosYaw;

	// 撃つ向き。対象がいればそこへ、いなければ機体の正面へ
	Vector3 direction = { sinYaw, 0.0f, cosYaw };
	if (context.target) {
		Vector3 toTarget = context.target->GetCenterPosition() - muzzle;
		if (Length(toTarget) > 0.0001f) {
			direction = Normalize(toTarget);
		}
	}

	FireRequest request;
	request.position = muzzle;
	request.direction = direction;
	request.spec = spec;

	// 緑ロック（赤ロック距離の外）では誘導しない。
	// ここが「近づかないと当たらない」というEXVSの間合いの根拠になる
	if (!context.isRedLock) {
		request.spec.homing = 0.0f;
		request.target = nullptr;
	} else {
		request.target = context.target;
	}

	request.owner = context.owner;
	request.damage = action.damage;
	request.downValue = action.downValue;
	request.causesDown = action.causesDown;

	context.bullets->Fire(request);
}

void ActionSystem::UpdateReload() {
	for (size_t i = 0; i < ammo_.size(); ++i) {
		const ActionData& action = table_->Get(i);

		if (ammo_[i] >= action.ammoMax) {
			reloadTimers_[i] = 0;
			continue;
		}

		// マガジン式は撃ち切るまで回復を始めない
		if (action.reloadType == ReloadType::Magazine && ammo_[i] > 0) {
			reloadTimers_[i] = 0;
			continue;
		}

		++reloadTimers_[i];
		if (reloadTimers_[i] < action.reloadFrames) {
			continue;
		}

		reloadTimers_[i] = 0;
		if (action.reloadType == ReloadType::Magazine) {
			ammo_[i] = action.ammoMax;
		} else {
			++ammo_[i];
		}
	}
}

InputCommand ActionSystem::FilterCommand(const InputCommand& command) const {
	InputCommand filtered = command;

	if (currentIndex_ < 0 || phase_ == Phase::None) {
		return filtered;
	}

	const ActionData& action = table_->Get(static_cast<size_t>(currentIndex_));
	if (!action.canMove) {
		// 技中は移動入力を殺す。Locomotion 側は「入力が無い」としか見えないので、
		// あちらに技の存在を知らせる必要がない
		filtered.move = { 0.0f, 0.0f };
	}

	return filtered;
}

int ActionSystem::GetAmmo(ActionInput input) const {
	if (!table_) { return 0; }
	int index = table_->IndexOf(input);
	return (index >= 0) ? ammo_[static_cast<size_t>(index)] : 0;
}

int ActionSystem::GetAmmoMax(ActionInput input) const {
	if (!table_) { return 0; }
	int index = table_->IndexOf(input);
	return (index >= 0) ? table_->Get(static_cast<size_t>(index)).ammoMax : 0;
}

void ActionSystem::ChangePhase(Phase next) {
	phase_ = next;
	phaseFrame_ = 0;
}

const char* ActionSystem::GetPhaseName(Phase phase) {
	switch (phase) {
	case Phase::None:     return "None";
	case Phase::Startup:  return "Startup";
	case Phase::Active:   return "Active";
	case Phase::Recovery: return "Recovery";
	}
	return "Unknown";
}

void ActionSystem::DrawImGui() {
#ifdef _DEBUG
	if (!table_) {
		ImGui::Text("Action: (no table)");
		return;
	}

	if (currentIndex_ >= 0) {
		const ActionData& action = table_->Get(static_cast<size_t>(currentIndex_));
		ImGui::Text("Action: %s  %s (%d F)  total %d / %d",
			action.name.c_str(), GetPhaseName(phase_), phaseFrame_, actionFrame_, action.TotalFrames());
		ImGui::Text("        cancel %s (from %d F)",
			(actionFrame_ >= action.cancelFrom && !action.cancelInto.empty()) ? "OPEN" : "closed",
			action.cancelFrom);
	} else {
		ImGui::Text("Action: None");
	}

	for (size_t i = 0; i < ammo_.size(); ++i) {
		const ActionData& action = table_->Get(i);
		ImGui::Text("  %-10s %d / %d", action.name.c_str(), ammo_[i], action.ammoMax);
		if (ammo_[i] < action.ammoMax) {
			ImGui::SameLine();
			ImGui::Text("(reload %d / %d F)", reloadTimers_[i], action.reloadFrames);
		}
	}
#endif
}
