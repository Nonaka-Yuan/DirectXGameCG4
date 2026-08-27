#include "Character.h"
#include "StepClip.h"
#include "Game/Sound/SoundPlayer.h"
#include <cassert>
#include <cmath>
#include <algorithm>

using namespace EwanEngine;
using namespace MyMath;

namespace {
	constexpr float kPi = std::numbers::pi_v<float>;

	/// <summary>
	/// 地上でこの速度を超えていたら走りのクリップに切り替えます。
	/// </summary>
	/// <remarks>
	/// 入力ではなく実際の速度で見ています。歩き出しと止まり際が
	/// 慣性（groundFriction）のぶんだけ自然に前後します。
	/// </remarks>
	constexpr float kGroundMoveSpeed = 0.05f;

	/// <summary>背骨で吸収する上限。ここを超えたぶんは腕が補う</summary>
	constexpr float kMaxAimYaw = 80.0f * kPi / 180.0f;
	constexpr float kMaxAimPitch = 35.0f * kPi / 180.0f;

	/// <summary>腕まで含めて狙える上限。振り向き撃ちの閾値より少し広い</summary>
	constexpr float kMaxArmYaw = 100.0f * kPi / 180.0f;
	constexpr float kMaxArmPitch = 55.0f * kPi / 180.0f;

	/// <summary>背骨3本への配分。親から子へ積み上がるので合計が頭に届く角度になる</summary>
	constexpr float kAimWaist = 0.20f;
	constexpr float kAimBody = 0.35f;
	constexpr float kAimHead = 0.45f;

	/// <summary>上半身が狙い先へ追いつく速さ（0〜1）</summary>
	constexpr float kAimFollowRate = 0.25f;

	/// <summary>腕で補い始める・やめるときの速さ。急に構えると腕が飛んで見える</summary>
	constexpr float kAimArmFollowRate = 0.15f;

	/// <summary>真上・真下の相手で atan2 が暴れないための下限</summary>
	constexpr float kAimEpsilon = 0.001f;

	/// <summary>
	/// 上半身レイヤーの起点になるボーン。
	/// </summary>
	/// <remarks>
	/// このリグは waist の下に body（胸）と両脚が並んでいるので、body から下の部分木が
	/// ちょうど「胸・頭・両腕」になります。waist で切ると脚まで巻き込みます。
	/// </remarks>
	constexpr const char* kUpperBodyJoint = "body";

	/// <summary>射撃を撃つ腕の付け根。上半身の捻りだけでは足りないぶんをここで補う</summary>
	constexpr const char* kAimArmJoint = "R_shoulder";

	/// <summary>この角度より外を向いて撃つと振り向き撃ちになる</summary>
	constexpr float kTurnaroundYaw = 150.0f * kPi / 180.0f;

	/// <summary>角度を -π〜π に畳む</summary>
	float WrapPi(float radian) {
		while (radian > kPi) { radian -= kPi * 2.0f; }
		while (radian < -kPi) { radian += kPi * 2.0f; }
		return radian;
	}
}

void Character::Initialize(const std::string& modelName, IController* controller, Team team,
	const Vector3& position) {
	assert(controller);

	controller_ = controller;
	modelName_ = modelName;
	team_ = team;

	// 体の寸法。技表と同じく機体名で引いて全個体で共有する。
	// ファイルが無くても既定値（OO_Frameの値）の実体が返るので null にはならない
	spec_ = MachineTable::Acquire(modelName);

	// 1体につき1インスタンス。共有するとアニメーション時刻まで共有されてしまう
	model_ = Model::CreateFromGLTF(modelName);
	assert(model_);

	worldTransform_.Initialize();
	worldTransform_.translation_ = position;

	// 浮遊機体は「地面の高さ」そのものを上げて表現する。
	// 見た目だけずらすのではなく座標が上がるので、ロックオンも被弾判定も弾の狙い先も
	// 何も足さずについてくる。着地硬直やジャンプの基準もこの高さになる
	locomotion_.GetParameters().groundY = spec_->floatHeight;

	Vector3 spawn = position;
	spawn.y = (std::max)(spawn.y, spec_->floatHeight);
	locomotion_.Initialize(spawn);

	status_.GetParameters().maxHp = spec_->maxHp;
	status_.Initialize();

	// 技表は機体ごとに1つをキャッシュから借りる。フレームデータは体数によらず同一。
	//
	// 引くキーは機体IDではなく spec_->actions です。既定では機体IDと同じ値が入っていますが、
	// 「同じ技でモデルだけ違う」機体が元の技表を借りられるようにしてあります。
	// ここを modelName に戻すと、色違いの敵のぶんだけフレームデータが複製されます
	const ActionTable* table = ActionTable::Acquire(spec_->actions);
	action_.Initialize(table);

	// 技表に出てくる武器のうち、このモデルが実際に持っているものだけ覚える。
	// サーベルを書き出していないモデルでは一覧が空になり、持ち替えは何も起きない
	defaultWeapon_ = table->GetDefaultWeapon();
	muzzleJoint_ = table->GetMuzzleJoint();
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

	// 銃口ボーンの姿勢を引く窓口を渡す。腕のモーションと上半身の追従がそのまま発射位置に乗る。
	// **行列ではなく窓口なのは、技ごとに別のボーンから撃てるようにするため**
	// （手に持った銃と頭部バルカンでは出どころが違う）。
	// ポーズもワールド行列も前フレームの結果なので1フレーム遅れるが、
	// 技の解決を移動より先に回す以上ここは避けられない（見た目には出ない）
	context.joints = this;

	// 上半身が実際に向いている方向。バルカンのように「向いているほうへ撒く」武装が使う。
	// **ボーンの姿勢からは取りません。** そうすると弾の飛ぶ向きがモーション次第になります
	context.upperBodyForward = GetUpperBodyForward();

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
	// Locomotion を回して向き直りが始まる前に控えておく。
	// 振り向き撃ちの要求もここで出す（向きと速度を触るため）
	UpdateActionFacing();

	previousFacingYaw_ = locomotion_.GetFacingYaw();
	locomotion_.Update(action_.FilterCommand(command));
	UpdateStepClip();

	// ステップの誘導切り。**ステップが続いているあいだ毎フレーム**押し込みます。
	// 踏み出した瞬間だけにすると、ステップ中に撃たれた弾がそのまま追ってきます。
	//
	// 弾に「この相手は今ステップ中か」を聞かせる形にしないのは、
	// ITargetProvider（座標を聞くだけの窓口）に機体の内部事情を漏らさないためです。
	// 呼ぶ場所が Locomotion を回した後なのは、このフレームの状態で判断するためです
	if (bullets_ && locomotion_.IsBreakingHoming()) {
		bullets_->BreakHoming(this);
	}

	// 技が要求する武器へ持ち替える。技中でなければ既定の武器に戻る
	const std::string& weapon = action_.GetCurrentWeapon();
	ApplyWeapon(weapon.empty() ? defaultWeapon_ : weapon);

	// 起き上がった瞬間だけ無敵を張る。
	// 1v多数では、ここが起き攻めから抜ける唯一の逃げ道になる
	if (locomotion_.HasJustStoodUp()) {
		status_.OnStandUp();
		SoundPlayer::GetInstance()->PlayAt("se_standup", GetCenterPosition());
	}

	// 移動の音。**`Locomotion` からは鳴らしません。**
	// あそこは描画にも音にも依存しない層で、崩すとゲーム抜きの検証が回らなくなります。
	// 状態は外から見えるので、変わったフレームをここで拾います
	UpdateMoveSound();

	// 技と弾数の音も同じ理由でここです（`ActionSystem` は音を知りません）
	UpdateActionSound();

	// 見た目だけ modelOffsetY ぶんずらす。原点が底面に無いモデルのための補正で、
	// 浮かせるためのものではない（浮遊は floatHeight で座標そのものを上げている）
	worldTransform_.translation_ = locomotion_.GetPosition();
	worldTransform_.translation_.y += spec_->modelOffsetY;
	worldTransform_.rotation_.y = locomotion_.GetFacingYaw() + spec_->modelYawOffset;
	worldTransform_.UpdateMatrix();
	worldTransform_.TransferMatrix();

	if (model_) {
		UpdateUpperBodyAim();
		UpdateAnimation();
		model_->Update(worldTransform_, camera);

		// 噴射はポーズが決まった後。銃口と違って1フレーム遅れずに済む
		UpdateThruster();
	}
}

void Character::UpdateMoveSound() {
	const Locomotion::State state = locomotion_.GetState();

	// 足音だけは状態の変化ではなく、**地上で動いているあいだ毎フレーム要求**します。
	// 間隔は表の `cooldownFrames` が作るので、ここに歩幅を持たせません。
	//
	// **浮遊機体では鳴らしません。** 浮いている機体は `groundY` が浮遊高度なので、
	// ホバリング中もずっと `Ground` 状態です。除かないと、
	// 場に浮いている敵のぶんだけ足音が鳴り続けます
	const bool walksOnGround = (spec_ != nullptr && spec_->floatHeight <= 0.0f);
	if (walksOnGround && state == Locomotion::State::Ground) {
		const MyMath::Vector3& velocity = locomotion_.GetVelocity();
		const float speed = std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z);
		if (speed > kWalkSoundSpeed) {
			SoundPlayer::GetInstance()->PlayAt("se_walk", GetCenterPosition());
		}
	}

	// --- 続いている音（バーニア）---
	// **状態のあいだ鳴らして、抜けたら止めます。** 単発として鳴らすと、
	// 音源が状態より長いときに重なって鳴りっぱなしになります
	// （7秒のBD音を単発で鳴らして、戦闘中ずっと鳴っていました）
	SoundPlayer* sound = SoundPlayer::GetInstance();
	const std::string holdId = (state == Locomotion::State::BoostDash) ? "se_boostdash" : "";
	if (holdId != holdSoundId_) {
		sound->StopLoop(holdSoundVoice_);
		holdSoundId_ = holdId;
		if (!holdSoundId_.empty()) {
			holdSoundVoice_ = sound->PlayLoop(holdSoundId_, GetCenterPosition());
		}
	} else if (holdSoundVoice_ != 0) {
		// 動いているあいだ、距離で音量を追従させる
		sound->UpdateLoop(holdSoundVoice_, holdSoundId_, GetCenterPosition());
	}

	if (state == previousState_) {
		return; // ここから下は変わったフレームだけ
	}
	previousState_ = state;

	// 状態に入った瞬間の音。**入った先だけで決めます**（どこから来たかは見ません）。
	// 遷移の組み合わせで分けると、移動を足すたびに表が倍に増えます
	const char* id = nullptr;
	switch (state) {
	case Locomotion::State::Rise:      id = "se_jump";      break;
	case Locomotion::State::Step:      id = "se_step";      break;
	case Locomotion::State::Landing:   id = "se_land";      break;
	case Locomotion::State::Overheat:  id = "se_overheat";  break;
	case Locomotion::State::Down:      id = "se_down";      break;
	default: return; // 地上・落下・よろけ・起き上がり・撃破は鳴らさない
	}

	SoundPlayer::GetInstance()->PlayAt(id, GetCenterPosition());
}

void Character::UpdateActionSound() {
	SoundPlayer* sound = SoundPlayer::GetInstance();

	// --- 技を出した瞬間（格闘の振り）---
	// 弾の出る技は撃った瞬間に BulletManager が鳴らすので、そちらは技表で空にしてあります
	const int actionFrame = action_.GetActionFrame();
	if (actionFrame == 1 && actionFrame != previousActionFrame_) {
		if (const ActionData* current = action_.GetCurrentAction()) {
			sound->PlayAt(current->sound, GetCenterPosition());
		}
	}
	previousActionFrame_ = actionFrame;

	// --- リロード完了 ---
	// **「戻った瞬間」を `ActionSystem` は教えてくれない**ので、残弾の増加で見ます。
	// 撃って減るぶんは増加になりません（減った側は見ていない）
	size_t slot = 0;
	for (ActionInput input : kAllActionInputs) {
		if (slot >= previousAmmo_.size()) {
			break;
		}
		const int ammo = action_.GetAmmo(input);
		// -1 は「まだ見ていない」。出撃した最初のフレームで鳴らさないための印
		if (previousAmmo_[slot] >= 0 && ammo > previousAmmo_[slot]) {
			sound->PlayAt("se_reload", GetCenterPosition());
		}
		previousAmmo_[slot] = ammo;
		++slot;
	}
}

void Character::UpdateThruster() {
	if (!thruster_) {
		return;
	}

	ThrusterEffect::EmitContext context;
	context.facingYaw = locomotion_.GetFacingYaw();
	context.state = locomotion_.GetState();
	context.stateFrame = locomotion_.GetStateFrame();

	// 格闘の突進中は移動状態が地上や落下のままでも浮いているので、技側にも聞く
	MyMath::Vector3 advance;
	context.isActionHovering = action_.GetAdvanceVelocity(advance);

	MyMath::Matrix4x4 jointMatrix;
	if (!spec_->thrusterJoint.empty() && model_->TryGetJointMatrix(spec_->thrusterJoint, jointMatrix)) {
		context.hasJoint = true;
		context.jointWorldMatrix = jointMatrix * worldTransform_.matWorld_;
	}

	thruster_->Emit(context);
}

void Character::Draw(const Camera& camera) {
	// 撃破の爆発と同時に消える。当たり判定やロック候補から外すのは別の担当なので、
	// ここで見ているのは「絵を出すか」だけ
	if (!isVisible_) {
		return;
	}

	if (model_) {
		model_->Draw(worldTransform_, camera);
	}

#ifdef _DEBUG
	// 銃口の位置を球で出す。`Battle Debug → Muzzle` で値を動かしながらここを見る。
	//
	// **値のコピーを持ちません。技表の値をそのまま読みます。**
	// 別々に持つと、球だけ動いて弾は元の位置から出る、という食い違いが起きます
	if (drawMuzzle_ && model_ && !muzzleJoint_.empty()) {
		MyMath::Matrix4x4 jointMatrix;
		if (model_->TryGetJointMatrix(muzzleJoint_, jointMatrix)) {
			const ActionTable* table = ActionTable::Acquire(spec_->actions);
			if (const ActionData* shot = table->Find(ActionInput::Shot)) {
				Vector3 muzzle = TransformVectorByMatrix(
					shot->bullet.muzzleOffset, jointMatrix * worldTransform_.matWorld_);
				EwanEngine::PrimitiveDrawer::GetInstance()->DrawSphere(
					muzzle, 0.25f, { 1.0f, 0.3f, 0.0f, 1.0f });
			}
		}
	}
#endif
}

Vector3 Character::GetWorldPosition() const {
	// 描画行列ではなく移動層の座標を返します。
	//
	// 行列には modelOffsetY（アセットの原点ズレを埋める見た目だけの補正）が入っているので、
	// そちらを返すと**原点が底面に無いモデルだけロックオンもカメラも高さがズレます**。
	// modelOffsetY が 0 のモデルでは行列の平行移動と完全に同じ値なので、
	// 既存機体の見え方は変わりません。
	return locomotion_.GetPosition();
}

void Character::Revive() {
	Revive(locomotion_.GetPosition());
}

void Character::Revive(const Vector3& position, float facingYaw) {
	status_.Initialize();
	locomotion_.Revive(position, facingYaw);

	// 技の状態も戻す。**プールで使い回すので、前の個体の弾数とリロードを持ち越させません。**
	// 出しかけの技も畳まれます（撃破時に行動不能で畳まれてはいますが、ここでも確実にしておく）。
	// 技表はキャッシュから借りるだけなので、読み直しは起きません
	action_.Initialize(ActionTable::Acquire(spec_->actions));

	// 爆発で消していた絵を戻す。ここを忘れると復帰しても姿が見えません
	isVisible_ = true;

	// 向きの追従が前の位置から補間されないようにしておく
	previousFacingYaw_ = locomotion_.GetFacingYaw();

	// 上半身の狙いも戻す。**見た目だけの値ですが、残すと捻じれた姿勢で復帰します。**
	// 毎フレーム目標へ寄せる作りなので、放っておくと前の相手を狙ったまま出てきます
	aimYaw_ = 0.0f;
	aimPitch_ = 0.0f;
	aimArmYaw_ = 0.0f;
	aimArmPitch_ = 0.0f;
	aimArmWeight_ = 0.0f;
	isTurnaroundShot_ = false;

	// 音の「前フレーム」も忘れる。**出撃した最初のフレームに、弾が満タンへ戻ったぶんで
	// リロード音が鳴るのを避けるため**です
	previousState_ = locomotion_.GetState();
	previousActionFrame_ = 0;
	previousAmmo_.fill(-1);

	// 鳴らし続けている音も切る。**前の位置で鳴っていた音を持ち越さない**
	StopSounds();
}

void Character::StopSounds() {
	SoundPlayer::GetInstance()->StopLoop(holdSoundVoice_);
	holdSoundId_.clear();
}

bool Character::IsHittable() const {
	// 寝ているあいだは通らない。落ちているあいだは通る（ダウン追撃）
	if (locomotion_.IsDownInvincible()) {
		return false;
	}
	return status_.IsHittable();
}

bool Character::IsInvincible() const {
	return locomotion_.IsDownInvincible() || status_.IsInvincible();
}

void Character::ApplyHit(const HitInfo& hit) {
	// 寝ているあいだは通さない。撃つ側は IsHittable を見てから当てにきますが、
	// 見ずに呼ばれても同じ結論になるようにしておく
	if (locomotion_.IsDownInvincible()) {
		return;
	}

	// ダメージ・ダウン値・補正の計算は Status、のけぞりの動きは Locomotion。
	// どちらになるか（よろけか強制ダウンか）を決めるのは受け側なので、
	// Status の判定結果をそのまま Locomotion へ流す
	Status::HitResult result = status_.ApplyHit(hit);
	if (!result.accepted) {
		return;
	}

	// 火花は「通ったヒット」だけ。無敵や同フレーム上限で弾かれたぶんまで光ると、
	// 当たっていないのに当たったように見える
	if (spark_) {
		spark_->Spawn(hit.position, hit.direction, spark_->GetHitSpec());
	}
	// 音も火花と同じ場所で。**弾も格闘もここへ合流する**ので、武装を増やしても足す場所はありません
	SoundPlayer::GetInstance()->PlayAt("se_hit", hit.position);

	// ダウンへの昇格だけを受け側が上書きし、それ以外は技の指定をそのまま通す。
	// **ここを Stagger 決め打ちにすると、のけぞらない指定（マシンガン）が消えます**
	locomotion_.ApplyHitReaction(
		result.causedDown ? HitReaction::Down : hit.reaction,
		hit.direction,
		result.causedDefeat);

	// 撃破の爆発。**攻撃の種類を問いません**（弾も格闘もここへ合流するため、
	// 火花と同じく武装を増やしても書き足す場所はありません）。
	//
	// 中心は GetCenterPosition。centerHeight と floatHeight がすでに効いているので、
	// 浮いている機体は空中で、地上機は胸の高さで爆発します
	if (result.causedDefeat) {
		if (explosion_) {
			explosion_->Spawn(GetCenterPosition(), spec_->explosionScale);
		}
		SoundPlayer::GetInstance()->PlayAt("se_explosion", GetCenterPosition());
		// 爆発と同時に機体を消します。閃光に隠れるのでパッと消えても不自然になりません。
		// 当たり判定とロック候補は Status/Locomotion 側が既に外しているので、ここは絵だけ
		isVisible_ = false;
	}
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

bool Character::TryGetJointWorldMatrix(const std::string& name, MyMath::Matrix4x4& out) const {
	if (!model_ || name.empty()) {
		return false;
	}
	MyMath::Matrix4x4 local;
	if (!model_->TryGetJointMatrix(name, local)) {
		return false;
	}
	out = local * worldTransform_.matWorld_;
	return true;
}

Vector3 Character::GetUpperBodyForward() const {
	// 背骨は3本に角度を配分しているので、頭が実際に向くのは合計ぶんだけです
	// （腰0.20 + 胸0.35 + 頭0.25 = 0.80）。ここを aimYaw_ そのままにすると、
	// **弾だけが見た目より深く曲がって飛びます**
	constexpr float kSpineTotal = kAimWaist + kAimBody + kAimHead;

	const float yaw = locomotion_.GetFacingYaw() + aimYaw_ * kSpineTotal;
	const float pitch = aimPitch_ * kSpineTotal;

	// aimPitch_ は atan2(相手の高さ, 水平距離) から作られているので、
	// 上を向いているほど y が正になる形でそのまま組み直せる
	const float horizontal = std::cos(pitch);
	return {
		std::sin(yaw) * horizontal,
		std::sin(pitch),
		std::cos(yaw) * horizontal,
	};
}

Vector3 Character::GetCenterPosition() const {
	Vector3 position = GetWorldPosition();
	position.y += spec_->centerHeight;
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

void Character::UpdateActionFacing() {
	const ActionData* current = action_.GetCurrentAction();
	if (!current || !aimTarget_) {
		isTurnaroundShot_ = false;
		return;
	}

	if (current->faceTarget) {
		// 出した瞬間の向きで決まる。相手に背を向けていたら振り向き撃ち。
		// 毎フレーム測り直すと、振り向いている途中で条件が外れて中途半端に止まる
		if (action_.GetActionFrame() <= 1) {
			Vector3 toTarget = aimTarget_->GetCenterPosition() - GetCenterPosition();
			float delta = WrapPi(std::atan2(toTarget.x, toTarget.z) - locomotion_.GetFacingYaw());
			isTurnaroundShot_ = std::abs(delta) > kTurnaroundYaw;
		}
	} else {
		isTurnaroundShot_ = false;
	}

	if (isTurnaroundShot_) {
		// 技のあいだ、ロック方向へ向き直りつつ水平の勢いを殺す
		locomotion_.RequestTurnToLock();
		return;
	}

	// 上半身を捻れないリグは、技のあいだ機体ごと狙い先を向く。
	// 勢いは殺さないので、撃ちながら横へ流れる動きはそのまま残る。
	// 振り向き撃ちが成立しているフレームはそちらが強いので、ここへは来ない
	if (spec_->faceAimWhileActing) {
		locomotion_.RequestFaceLock();
	}
}

void Character::UpdateStepClip() {
	// 踏み出した瞬間にだけ決める。ステップ中に測り直すと、進行方向へ向き直っていくぶん
	// 角度が変わって、1回のステップの途中でクリップが入れ替わってしまう
	if (locomotion_.GetState() != Locomotion::State::Step || locomotion_.GetStateFrame() != 0) {
		return;
	}

	// 基準は「ステップ中に機体が向いている先」でなければいけません。
	// ステップ中はロック対象のほうへ向き直るので、ロックがあればその方向が基準です
	// （踏み出す前の向きで測ると、相手に背を向けて逃げている最中の横ステップが
	//  前や後ろのモーションになって、見た目と入力が食い違います）。
	// ロックが無いときは踏み出した方向を向くので、そのときだけ元の向きで測ります。
	float baseYaw = locomotion_.HasLockYaw() ? locomotion_.GetLockYaw() : previousFacingYaw_;

	const Vector3& direction = locomotion_.GetLockedDirection();
	stepClip_ = SelectStepClip(std::atan2(direction.x, direction.z), baseYaw);
}

void Character::UpdateUpperBodyAim() {
	if (!model_) {
		return;
	}

	// 狙う相手がいない、またはのけぞっているあいだは正面へ戻す
	float rawYaw = 0.0f;
	float rawPitch = 0.0f;
	if (aimTarget_ && !locomotion_.IsHitReacting() && !locomotion_.IsDefeated()) {
		Vector3 toTarget = aimTarget_->GetCenterPosition() - GetCenterPosition();
		float horizontal = std::sqrt(toTarget.x * toTarget.x + toTarget.z * toTarget.z);
		if (horizontal > kAimEpsilon) {
			// 機体の向きから見た相対角。BD中は機体が進行方向を向くので、ここが大きく開く
			rawYaw = WrapPi(std::atan2(toTarget.x, toTarget.z) - locomotion_.GetFacingYaw());
			rawPitch = std::atan2(toTarget.y, horizontal);
		}
		rawYaw = std::clamp(rawYaw, -kMaxArmYaw, kMaxArmYaw);
		rawPitch = std::clamp(rawPitch, -kMaxArmPitch, kMaxArmPitch);
	}

	// 背骨で吸収する角度。無理に捻らせないよう、腕より手前で頭打ちにする
	float torsoYaw = std::clamp(rawYaw, -kMaxAimYaw, kMaxAimYaw);
	float torsoPitch = std::clamp(rawPitch, -kMaxAimPitch, kMaxAimPitch);

	// 銃を構えているあいだだけ腕で残りを補う。撃っていないのに腕が張り付くと不気味になる。
	//
	// 条件が3つあるのは、**どれか1つでも欠けると下ろしたままの腕をねじることになる**ためです。
	//   - upperBody   : 上半身を使う技か
	//   - aimWithArm  : 腕で狙う技か（頭部バルカンのように手を使わない武装は false）
	//   - HasClip     : 構えのクリップが実際に流れているか
	//
	// **クリップの有無まで見ます。** 技のクリップが無いと上半身レイヤーは動かないので
	// （UpdateAnimation の条件と揃えてあります）、腕だけ回すと待機の姿勢の腕が
	// 最大100度ねじれて、横を向いて撃ったときに肩から下が明後日の方向へ曲がります
	const ActionData* current = action_.GetCurrentAction();
	const bool aimsWithArm = current && current->upperBody && current->aimWithArm
		&& HasClip(current->name);
	float armTarget = aimsWithArm ? 1.0f : 0.0f;

	// 急に捻れないように補間する。ロックを切り替えた瞬間に首や腕が飛ばないための保険
	aimYaw_ = Lerp(aimYaw_, torsoYaw, kAimFollowRate);
	aimPitch_ = Lerp(aimPitch_, torsoPitch, kAimFollowRate);
	aimArmYaw_ = Lerp(aimArmYaw_, rawYaw, kAimFollowRate);
	aimArmPitch_ = Lerp(aimArmPitch_, rawPitch, kAimFollowRate);
	aimArmWeight_ = Lerp(aimArmWeight_, armTarget, kAimArmFollowRate);

	auto aim = [](float yaw, float pitch) {
		// ヨーを先に、ピッチを後に掛ける（砲塔と同じ順番）
		return MakeRotateAxisAngleQuaternion({ 0.0f, 1.0f, 0.0f }, yaw)
			* MakeRotateAxisAngleQuaternion({ 1.0f, 0.0f, 0.0f }, pitch);
	};

	// 配分がこの手法の肝。腰は控えめ、胸で大きく、頭で仕上げる。
	// 親から子へ積み上がるので、頭に届く角度は3つの合計になる
	model_->SetJointAdditiveRotation("waist", aim(aimYaw_ * kAimWaist, aimPitch_ * kAimWaist));
	model_->SetJointAdditiveRotation("body", aim(aimYaw_ * kAimBody, aimPitch_ * kAimBody));
	model_->SetJointAdditiveRotation("head", aim(aimYaw_ * kAimHead, aimPitch_ * kAimHead));

	// 腕は「本当の角度 − 背骨がすでに稼いだぶん」を足して、狙い先へ正確に向ける。
	// 背骨が頭打ちでも、腕だけは相手を指し続けられる
	float spine = kAimWaist + kAimBody;
	float armYaw = (aimArmYaw_ - aimYaw_ * spine) * aimArmWeight_;
	float armPitch = (aimArmPitch_ - aimPitch_ * spine) * aimArmWeight_;
	model_->SetJointAdditiveRotation(kAimArmJoint, aim(armYaw, armPitch));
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

	// 被弾でのけぞっているあいだは技が中断されているので、よろけ・ダウン側を優先する
	// 技のクリップ。上半身だけの技は下半身を移動クリップのままにして、レイヤーに重ねる
	bool usesUpperLayer = false;
	bool actionJustStarted = false;
	if (!locomotion_.IsHitReacting() && !locomotion_.IsDefeated()) {
		if (const ActionData* current = action_.GetCurrentAction()) {
			if (current->upperBody && HasClip(current->name)) {
				// 走りながら撃つ。胸から上だけが技のクリップになる
				model_->PlayAnimationOnLayer(animationDirectory_, animationFile_, current->name,
					kUpperBodyJoint, Model::AnimationPlayback::Once);
				usesUpperLayer = true;
			} else if (action_.GetPhase() == ActionSystem::Phase::Advance && HasClip(current->advance.clip)) {
				// 突進は距離で長さが変わるので、専用クリップを Once で流して末尾の姿勢を保持する。
				// ループにすると、伸びている間ずっと繋ぎ目のポーズ飛びが繰り返される
				clip = current->advance.clip;
				playback = Model::AnimationPlayback::Once;
			} else if (HasClip(current->name)) {
				clip = current->name;
				playback = Model::AnimationPlayback::Once;
				actionJustStarted = (action_.GetActionFrame() == 1);
			}
		}
	}

	// 重ねるのをやめるのは「技が終わったら」。クリップの終わりで止めると、
	// 硬直が残っているのに腕だけ先に戻ってしまう（真実はJSONのフレーム数）
	if (!usesUpperLayer) {
		model_->StopAnimationLayer();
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
		ImGui::Text("Aim   : torso %5.1f  arm %5.1f (deg)  armWeight %.2f",
			aimYaw_ * 180.0f / kPi, aimArmYaw_ * 180.0f / kPi, aimArmWeight_);
		ImGui::Text("Shot  : %s", isTurnaroundShot_ ? "turnaround" : "-");

		// 銃口の位置合わせ。チェックを入れると発射位置に球が出る。
		// **値を動かすのは `Battle Debug → Muzzle` です**（技表は全個体で共有しているので、
		// 個体ごとに持たせず1箇所で編集して、そのまま本物の弾に効かせています）
		ImGui::Checkbox("Show Muzzle", &drawMuzzle_);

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
