#include "Character.h"
#include <cassert>
#include <cmath>
#include <algorithm>

using namespace EwanEngine;
using namespace MyMath;

namespace {
	constexpr float kPi = 3.14159265358979323846f;

	/// <summary>
	/// 地上でこの速度を超えていたら走りのクリップに切り替えます。
	/// </summary>
	/// <remarks>
	/// 入力ではなく実際の速度で見ています。歩き出しと止まり際が
	/// 慣性（groundFriction）のぶんだけ自然に前後します。
	/// </remarks>
	constexpr float kGroundMoveSpeed = 0.05f;

	/// <summary>上半身の追従で許す角度。これを超える角度は捨てる</summary>
	constexpr float kMaxAimYaw = 60.0f * kPi / 180.0f;
	constexpr float kMaxAimPitch = 35.0f * kPi / 180.0f;

	/// <summary>上半身が狙い先へ追いつく速さ（0〜1）</summary>
	constexpr float kAimFollowRate = 0.25f;

	/// <summary>真上・真下の相手で atan2 が暴れないための下限</summary>
	constexpr float kAimEpsilon = 0.001f;

	/// <summary>角度を -π〜π に畳む</summary>
	float WrapPi(float radian) {
		while (radian > kPi) { radian -= kPi * 2.0f; }
		while (radian < -kPi) { radian += kPi * 2.0f; }
		return radian;
	}
}

void Character::Initialize(const std::string& modelName, IController* controller, const Vector3& position) {
	assert(controller);

	controller_ = controller;

	// 1体につき1インスタンス。共有するとアニメーション時刻まで共有されてしまう
	model_ = Model::CreateFromGLTF(modelName);
	assert(model_);

	worldTransform_.Initialize();
	worldTransform_.translation_ = position;

	locomotion_.Initialize(position);
	status_.Initialize();

	// 技表は機体ごとに1つをキャッシュから借りる。フレームデータは体数によらず同一
	const ActionTable* table = ActionTable::Acquire(modelName);
	action_.Initialize(table);

	// 技表に出てくる武器のうち、このモデルが実際に持っているものだけ覚える。
	// サーベルを書き出していないモデルでは一覧が空になり、持ち替えは何も起きない
	defaultWeapon_ = table->GetDefaultWeapon();
	CollectWeaponNames(*table);

	// 開幕の見た目を既定の武器に合わせる。currentWeapon_ は空なので必ず一度は通る
	ApplyWeapon(defaultWeapon_);

	// アニメーションは「状態の結果を見せるだけ」。
	// 硬直やキャンセル可否の判断に、再生位置やクリップ名を使わないこと
	animationDirectory_ = "resources/" + modelName;
	animationFile_ = modelName + ".glb";
	CollectClipNames();

	previousFacingYaw_ = locomotion_.GetFacingYaw();
	UpdateAnimation();
}

void Character::Update(const Camera& camera) {
	// 無敵の消化とダウン値の回復。被弾判定より先に進めておく
	status_.Update();

	// 入力の生成 → 技の解決 → 移動の解決 → 見た目への反映、の一方通行を守る
	controller_->Update();
	const InputCommand& command = controller_->GetCommand();

	ActionSystem::Context context;
	context.position = locomotion_.GetPosition();
	context.facingYaw = locomotion_.GetFacingYaw();
	context.bullets = bullets_;
	context.hittables = meleeTargets_;
	context.target = aimTarget_;
	context.isRedLock = isRedLock_;
	context.isActionLocked = locomotion_.IsActionLocked();
	context.owner = this;

	// Action層を先に回す。硬直中の移動禁止もキャンセル成立も、
	// この後 Locomotion に渡す入力の形だけで表現される
	action_.Update(command, context);

	// 格闘の突進。技が要求したフレームだけ、この1フレームの速度を差し替える。
	// Locomotion は指示の出どころを知らないので、移動層と技層の分離は保たれる
	Vector3 advance;
	if (action_.GetAdvanceVelocity(advance)) {
		locomotion_.SetExternalVelocity(advance);
	}

	// ステップの方向分けは踏み出す前の向きを基準にするので、
	// Locomotion を回して向き直りが始まる前に控えておく
	previousFacingYaw_ = locomotion_.GetFacingYaw();
	locomotion_.Update(action_.FilterCommand(command));
	UpdateStepClip();

	// 技が要求する武器へ持ち替える。技中でなければ既定の武器に戻る
	const std::string& weapon = action_.GetCurrentWeapon();
	ApplyWeapon(weapon.empty() ? defaultWeapon_ : weapon);

	// 起き上がった瞬間だけ無敵を張る。
	// 1v多数では、ここが起き攻めから抜ける唯一の逃げ道になる
	if (locomotion_.HasJustStoodUp()) {
		status_.OnStandUp();
	}

	worldTransform_.translation_ = locomotion_.GetPosition();
	worldTransform_.rotation_.y = locomotion_.GetFacingYaw() + kModelYawOffset;
	worldTransform_.UpdateMatrix();
	worldTransform_.TransferMatrix();

	if (model_) {
		UpdateUpperBodyAim();
		UpdateAnimation();
		model_->Update(worldTransform_, camera);
	}
}

void Character::Draw(const Camera& camera) {
	if (model_) {
		model_->Draw(worldTransform_, camera);
	}
}

Vector3 Character::GetWorldPosition() const {
	return {
		worldTransform_.matWorld_.m[3][0],
		worldTransform_.matWorld_.m[3][1],
		worldTransform_.matWorld_.m[3][2]
	};
}

void Character::Revive() {
	status_.Initialize();
	locomotion_.Revive();
}

void Character::ApplyHit(const HitInfo& hit) {
	// ダメージ・ダウン値・補正の計算は Status、のけぞりの動きは Locomotion。
	// どちらになるか（よろけか強制ダウンか）を決めるのは受け側なので、
	// Status の判定結果をそのまま Locomotion へ流す
	Status::HitResult result = status_.ApplyHit(hit);
	if (!result.accepted) {
		return;
	}

	locomotion_.ApplyHitReaction(
		result.causedDown ? HitReaction::Down : HitReaction::Stagger,
		hit.direction,
		result.causedDefeat);
}

void Character::CollectWeaponNames(const ActionTable& table) {
	weaponNames_.clear();
	if (!model_) {
		return;
	}

	auto add = [this](const std::string& name) {
		if (name.empty()) {
			return;
		}
		// モデルが持っていない武器は覚えない。書き出していないサーベルを毎回
		// 探しに行って警告を積み上げても意味がないため
		if (model_->FindSubMeshIndex(name) < 0) {
			return;
		}
		for (const std::string& known : weaponNames_) {
			if (known == name) {
				return;
			}
		}
		weaponNames_.push_back(name);
	};

	add(table.GetDefaultWeapon());
	for (size_t i = 0; i < table.GetCount(); ++i) {
		add(table.Get(i).weapon);
	}
}

void Character::ApplyWeapon(const std::string& weapon) {
	if (weapon == currentWeapon_) {
		return;
	}
	currentWeapon_ = weapon;

	// 技表に出てくる武器を全部隠してから、要求されたものだけ出す。
	// 該当のサブメッシュが無いモデルでは一覧が空なので、ここは素通りになる
	for (const std::string& name : weaponNames_) {
		model_->SetSubMeshVisible(name, name == weapon);
	}
}

Vector3 Character::GetCenterPosition() const {
	Vector3 position = GetWorldPosition();
	position.y += kCenterHeight;
	return position;
}

void Character::CollectClipNames() {
	clipNames_.clear();

	// パース結果はファイル単位でキャッシュされるので、ここで読んでも余分なコストは無い
	const EwanEngine::AnimationSet& clips =
		EwanEngine::Animatior::AcquireSet(animationDirectory_, animationFile_);
	for (const auto& clip : clips) {
		clipNames_.push_back(clip.first);
	}
}

bool Character::HasClip(const std::string& clipName) const {
	for (const std::string& known : clipNames_) {
		if (known == clipName) {
			return true;
		}
	}
	return false;
}

void Character::UpdateStepClip() {
	// 踏み出した瞬間にだけ決める。ステップ中に測り直すと、進行方向へ向き直っていくぶん
	// 角度が変わって、1回のステップの途中でクリップが入れ替わってしまう
	if (locomotion_.GetState() != Locomotion::State::Step || locomotion_.GetStateFrame() != 0) {
		return;
	}

	const Vector3& direction = locomotion_.GetLockedDirection();
	float relative = std::atan2(direction.x, direction.z) - previousFacingYaw_;
	while (relative > kPi) { relative -= kPi * 2.0f; }
	while (relative < -kPi) { relative += kPi * 2.0f; }

	float absolute = std::abs(relative);
	if (absolute <= kPi * 0.25f) {
		stepClip_ = "Step_F";
	} else if (absolute >= kPi * 0.75f) {
		stepClip_ = "Step_B";
	} else {
		// yaw は +X 側へ増えるので、正なら機体から見て右
		stepClip_ = (relative > 0.0f) ? "Step_R" : "Step_L";
	}
}

void Character::UpdateUpperBodyAim() {
	if (!model_) {
		return;
	}

	// 狙う相手がいない、またはのけぞっているあいだは正面へ戻す
	float targetYaw = 0.0f;
	float targetPitch = 0.0f;
	if (aimTarget_ && !locomotion_.IsHitReacting() && !locomotion_.IsDefeated()) {
		Vector3 toTarget = aimTarget_->GetCenterPosition() - GetCenterPosition();
		float horizontal = std::sqrt(toTarget.x * toTarget.x + toTarget.z * toTarget.z);
		if (horizontal > kAimEpsilon) {
			// 機体の向きから見た相対角。BD中は機体が進行方向を向くので、ここが大きく開く
			targetYaw = WrapPi(std::atan2(toTarget.x, toTarget.z) - locomotion_.GetFacingYaw());
			targetPitch = std::atan2(toTarget.y, horizontal);
		}

		// 背骨3本で吸収できる範囲に収める。超えた角度は捨てる（機体ごと回るのは移動層の仕事）
		targetYaw = std::clamp(targetYaw, -kMaxAimYaw, kMaxAimYaw);
		targetPitch = std::clamp(targetPitch, -kMaxAimPitch, kMaxAimPitch);
	}

	// 急に捻れないように補間する。ロックを切り替えた瞬間に首が飛ばないための保険でもある
	aimYaw_ = Lerp(aimYaw_, targetYaw, kAimFollowRate);
	aimPitch_ = Lerp(aimPitch_, targetPitch, kAimFollowRate);

	auto aim = [](float yaw, float pitch) {
		// ヨーを先に、ピッチを後に掛ける（砲塔と同じ順番）
		return MakeRotateAxisAngleQuaternion({ 0.0f, 1.0f, 0.0f }, yaw)
			* MakeRotateAxisAngleQuaternion({ 1.0f, 0.0f, 0.0f }, pitch);
	};

	// 配分がこの手法の肝。腰は控えめ、胸で大きく、頭で仕上げる
	model_->SetJointAdditiveRotation("waist", aim(aimYaw_ * 0.25f, aimPitch_ * 0.20f));
	model_->SetJointAdditiveRotation("body", aim(aimYaw_ * 0.45f, aimPitch_ * 0.45f));
	model_->SetJointAdditiveRotation("head", aim(aimYaw_ * 0.30f, aimPitch_ * 0.35f));
}

void Character::UpdateAnimation() {
	if (!model_) {
		return;
	}

	std::string clip = "Idle";
	Model::AnimationPlayback playback = Model::AnimationPlayback::Loop;

	// 待機からの遷移を含むクリップは Once にする。
	// 末尾で止まって最後の姿勢を保持するので、その状態が続くあいだ姿勢が維持される
	switch (locomotion_.GetState()) {
	case Locomotion::State::Ground:
	{
		const Vector3& velocity = locomotion_.GetVelocity();
		bool moving = std::abs(velocity.x) > kGroundMoveSpeed || std::abs(velocity.z) > kGroundMoveSpeed;
		clip = moving ? "Run" : "Idle";
		break;
	}
	case Locomotion::State::Rise:      clip = "Boost";     playback = Model::AnimationPlayback::Once; break;
	case Locomotion::State::BoostDash: clip = "BoostDash"; playback = Model::AnimationPlayback::Once; break;
	case Locomotion::State::Step:      clip = stepClip_;   playback = Model::AnimationPlayback::Once; break;
	case Locomotion::State::Fall:      clip = "Fall";      playback = Model::AnimationPlayback::Once; break;
	case Locomotion::State::Landing:   clip = "Landing";   playback = Model::AnimationPlayback::Once; break;
	case Locomotion::State::Overheat:  clip = "Overheat";  playback = Model::AnimationPlayback::Once; break;
	case Locomotion::State::Stagger:   clip = "Stagger";   playback = Model::AnimationPlayback::Once; break;
	case Locomotion::State::Down:      clip = "Down";      playback = Model::AnimationPlayback::Once; break;
	case Locomotion::State::StandUp:   clip = "StandUp";   playback = Model::AnimationPlayback::Once; break;
	// 撃破専用のモーションはまだ無いので、倒れた姿勢で止まるダウンを流用する
	case Locomotion::State::Defeated:  clip = "Down";      playback = Model::AnimationPlayback::Once; break;
	}

	// 技中はその技名のクリップを出す。JSONの技名がそのままクリップ名になる。
	// 被弾でのけぞっているあいだは技が中断されているので、よろけ・ダウン側を優先する
	bool actionJustStarted = false;
	if (!locomotion_.IsHitReacting() && !locomotion_.IsDefeated()) {
		if (const ActionData* current = action_.GetCurrentAction()) {
			// 突進は距離で長さが変わるので、専用クリップを Once で流して末尾の姿勢を保持する。
			// ループにすると、伸びている間ずっと繋ぎ目のポーズ飛びが繰り返される。
			// 指定が無ければ技のクリップをそのまま流す（斬りかかりの絵で突っ込む形になる）
			if (action_.GetPhase() == ActionSystem::Phase::Advance && HasClip(current->advance.clip)) {
				clip = current->advance.clip;
				playback = Model::AnimationPlayback::Once;
			} else if (HasClip(current->name)) {
				clip = current->name;
				playback = Model::AnimationPlayback::Once;
				actionJustStarted = (action_.GetActionFrame() == 1);
			}
		}
	}

	// 書き出していないクリップは要求しない。要求すると警告が毎フレーム積まれるうえ、
	// どのみち今の姿勢が続くだけなので、ここで黙って据え置く
	if (!HasClip(clip)) {
		return;
	}

	// PlayAnimation はクリップも再生方法も同じなら何もしない。
	// 同じ状態へ入り直したとき（よろけ中の再被弾など）はここで明示的に巻き戻す
	bool sameClip = (clip == currentClip_);
	model_->PlayAnimation(animationDirectory_, animationFile_, clip, playback);
	if (sameClip && (locomotion_.GetStateFrame() == 0 || actionJustStarted)) {
		model_->RestartAnimation();
	}

	currentClip_ = clip;
}

void Character::DrawImGui(const char* label) {
#ifdef _DEBUG
	if (ImGui::CollapsingHeader(label)) {
		ImGui::PushID(label);
		status_.DrawImGui();
		ImGui::Separator();
		locomotion_.DrawImGui();
		ImGui::Separator();
		action_.DrawImGui();
		ImGui::Separator();
		// 状態→クリップの対応が意図通りか、その場で確かめるための表示
		ImGui::Text("Clip  : %s", currentClip_.c_str());
		ImGui::Text("Aim   : yaw %5.1f  pitch %5.1f (deg)", aimYaw_ * 180.0f / kPi, aimPitch_ * 180.0f / kPi);

		// 武器の出し分けに使う名前を確認・試行するための一覧。
		// Blenderのオブジェクト名がそのまま出るので、付け間違いにここで気づける
		if (model_ && model_->GetSubMeshCount() > 0) {
			if (ImGui::TreeNode("Sub Meshes")) {
				for (size_t i = 0; i < model_->GetSubMeshCount(); ++i) {
					bool visible = model_->IsSubMeshVisible(i);
					std::string label = model_->GetSubMeshName(i);
					if (label.empty()) {
						label = "(no name) " + std::to_string(i);
					}
					if (ImGui::Checkbox(label.c_str(), &visible)) {
						model_->SetSubMeshVisible(i, visible);
					}
				}
				ImGui::TreePop();
			}
		}

		ImGui::PopID();
	}
#endif
}
