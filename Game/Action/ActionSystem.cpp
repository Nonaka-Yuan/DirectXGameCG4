#include "ActionSystem.h"
#include <algorithm>
#include <cmath>

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

using namespace MyMath;

namespace {
	/// <summary>正規化してよいか判断するための、これ未満は0とみなす長さ</summary>
	constexpr float kDirectionEpsilon = 0.0001f;

	/// <summary>機体ローカルのオフセットを機体の向きで回して、ワールド座標にします。</summary>
	Vector3 ToWorld(const Vector3& position, float facingYaw, const Vector3& offset) {
		float sinYaw = std::sin(facingYaw);
		float cosYaw = std::cos(facingYaw);
		return {
			position.x + offset.x * cosYaw + offset.z * sinYaw,
			position.y + offset.y,
			position.z - offset.x * sinYaw + offset.z * cosYaw,
		};
	}
}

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

	pendingDerive_ = false;
	hasHitThisAction_ = false;
	hasAdvance_ = false;
	advanceReached_ = false;
	advanceHasTarget_ = false;
	isAmmoEmpty_ = false;
	muzzleFlipped_ = false;
	meleeHitCount_ = 0;

	// 連射の残りも捨てる。**枠を使い回すので、前の個体の撃ち残しを持ち込ませない**
	// （今は技を出し直すときにも消していますが、初期化で残るほうが不自然です）
	burstRemaining_ = 0;
	burstTimer_ = 0;
}

void ActionSystem::Update(const InputCommand& command, const Context& context) {
	// 突進は「技が要求したフレームだけ」立てる。前のフレームの分を持ち越すと、
	// 技が終わった後も飛び続ける
	hasAdvance_ = false;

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
		// 被弾で技が途切れた後に、溜まっていた先行入力で勝手に殴り始めないようにする
		pendingDerive_ = false;
		return;
	}

	bool startedThisFrame = false;
	if (phase_ == Phase::None) {
		if (!TryStartAction(command)) {
			return;
		}
		startedThisFrame = true;
	}

	// 入力を受けたフレームも技の1フレーム目として数える。
	// ここで数え始めないと startup=12 の技が入力から13フレーム目に出てしまい、
	// JSONに書いた発生フレームと実際が1ずれる
	++phaseFrame_;
	// 突進中は斬りかかりのフレームを数えない。
	// 距離ぶん伸びる突進をここに含めると、遠くから出した格闘ほど
	// キャンセル・派生の受付が早く閉じてしまう
	if (phase_ != Phase::Advance) {
		++actionFrame_;
	}

	// 受付が開く前に押した格闘ボタンを溜めておく。
	// 技を始めたフレームは見送る。そうしないと1段目を出した押下がそのまま
	// 2段目の先行入力になり、1回押しただけで連撃が最後まで出てしまう
	if (!startedThisFrame) {
		BufferDerive(command);
	}

	// キャンセルはフレームを進めた後の値で判定する（cancelFrom=14 なら14フレーム目から通る）。
	// 成立したら移動入力を伏せるのもやめるので、同じフレームのうちに Locomotion がステップへ入れる
	if (TryCancel(command)) {
		return;
	}

	// 技の差し替え。派生よりキャンセルを先に見るのは、格闘中に射撃を入れたときに
	// 「派生してから撃つ」ではなく「派生せずに撃つ」を選ばせるため
	if (TryCancelIntoAction(command) || TryDerive()) {
		// 差し替えたフレームを新しい技の1フレーム目として数える。
		// 出だしの扱いを TryStartAction の経路と揃えておかないと、
		// 派生した技だけ発生が1フレームずれる
		phaseFrame_ = 1;
		// 突進から始まる技は、斬りかかりに入ってから数え始める（0のまま据え置く）
		actionFrame_ = (phase_ == Phase::Advance) ? 0 : 1;
	}

	const ActionData& action = table_->Get(static_cast<size_t>(currentIndex_));

	// 突進の速度と到達判定を先に出す。ここを switch の後ろに置くと、
	// 届いている相手にも1フレームぶん余分に突進の段階が残り、
	// 連撃のたびに突進クリップが一瞬だけ挟まって見える
	UpdateAdvance(context);

	switch (phase_) {
	case Phase::Advance:
		// 相手に届いたか、上限まで伸びきったら斬りかかりへ移る。
		// 斬りかかりの1フレーム目はここから数え直す
		// 追える相手がいないときは伸ばさずにその場で振る。
		// ここを伸ばすと、当たらないと分かっている方向へ1秒以上飛び続けることになる
		if (advanceReached_ || !advanceHasTarget_ || phaseFrame_ >= action.advance.frames) {
			ChangePhase(Phase::Startup);
			actionFrame_ = 0;
		}
		break;

	case Phase::Startup:
		if (phaseFrame_ >= action.startup) {
			ChangePhase(Phase::Active);
			// 持続の初日に1発出す。発生フレームの意味をここで確定させる。
			// 格闘は弾を撃たず、持続の間ずっと近接判定を出す
			if (action.melee.enabled) {
				ResolveMeleeHit(context);
			} else {
				FireBullet(context);
				// 2発目以降を持続の間に配る。1発目の意味（発生フレームちょうど）は変えない。
				// 押しっぱなし撃ちは発数が撃った長さで決まるので burstCount を見ない
				burstRemaining_ = (action.bullet.holdFrames > 0)
					? 0
					: (std::max)(0, action.bullet.burstCount - 1);
				burstTimer_ = action.bullet.burstInterval;
				isAmmoEmpty_ = false;
			}
		}
		break;

	case Phase::Active: {
		// 持続の初日は Startup からの遷移で解決済みなので、ここは2フレーム目以降。
		// この形にしておくと判定の出ているフレームがちょうど active 個になる。
		//
		// 押しっぱなし撃ちの技は、ここが「押している間だけ伸びる長さ」に変わります
		const int activeLimit = ActiveLimit(action, command);

		// 撃っている途中で弾倉が空になったら、押していても打ち切って硬直へ移る
		if (phaseFrame_ < activeLimit && !isAmmoEmpty_) {
			ResolveMeleeHit(context);

			// 連射。持続が短くて撃ち切れない設定は ActionTable が読み込み時に警告する
			const bool sustained = action.bullet.holdFrames > 0;
			if ((sustained || burstRemaining_ > 0) && --burstTimer_ <= 0) {
				// 1発ごとに弾を食う武装は、ここで残弾を見る。
				// **技の開始時に1発ぶんは消費済み**なので、見るのは2発目以降です
				if (action.ammoPerBullet && !ConsumeAmmo(currentIndex_)) {
					isAmmoEmpty_ = true;
				} else {
					FireBullet(context);
					if (!sustained) {
						--burstRemaining_;
					}
					burstTimer_ = action.bullet.burstInterval;
				}
			}
		} else {
			ChangePhase(Phase::Recovery);
		}
		break;
	}

	case Phase::Recovery:
		if (phaseFrame_ >= action.recovery) {
			ChangePhase(Phase::None);
			currentIndex_ = -1;
			pendingDerive_ = false;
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
	if (!ConsumeAmmo(index)) {
		return false;
	}

	StartAction(index);

	// 発生0フレームの技は、この後の switch が同じフレームで Active へ送って発射します
	return true;
}

void ActionSystem::StartAction(int index) {
	currentIndex_ = index;
	actionFrame_ = 0;

	// 段が変わったら当たり直せる。ここを消すと連撃の2段目以降が当たらなくなる
	hasHitThisAction_ = false;
	// 使い切った先行入力を次の段へ持ち越さない
	pendingDerive_ = false;

	// 前の技の撃ち残しを持ち越さない。キャンセルや被弾で途中で止めたときに、
	// 次の技の持続中へ紛れ込んで勝手に1発出るのを防ぐ
	burstRemaining_ = 0;
	burstTimer_ = 0;
	isAmmoEmpty_ = false;
	// 左右の砲門は必ず同じ側から始める。持ち越すと出だしが撃つたびに変わります
	muzzleFlipped_ = false;

	// 突進する技は、相手に届くまで伸びてから斬りかかる。
	// 突進の長さは距離で変わるので、発生も受付も突進が終わってから数え始める
	advanceReached_ = false;
	advanceHasTarget_ = true;
	const ActionData& action = table_->Get(static_cast<size_t>(index));
	ChangePhase(action.advance.speed > 0.0f ? Phase::Advance : Phase::Startup);
}

bool ActionSystem::ConsumeAmmo(int index) {
	const ActionData& action = table_->Get(static_cast<size_t>(index));

	// 弾数を持たない技（格闘）。撃ち放題
	if (action.ammoMax <= 0) {
		return true;
	}

	if (ammo_[static_cast<size_t>(index)] <= 0) {
		return false;
	}

	// 撃つと決まった時点で1発減らす。発生中に撃ち直せないようにするため、
	// 発射の瞬間ではなく入力を受けた瞬間に消費する
	--ammo_[static_cast<size_t>(index)];
	return true;
}

bool ActionSystem::IsTriggered(ActionInput input, const InputCommand& command) {
	switch (input) {
	case ActionInput::Shot:    return command.shotTrigger;
	case ActionInput::Sub:     return command.subTrigger;
	case ActionInput::Special: return command.specialTrigger;
	case ActionInput::Melee:   return command.meleeTrigger;
	}
	return false;
}

bool ActionSystem::IsHeld(ActionInput input, const InputCommand& command) {
	switch (input) {
	case ActionInput::Shot:    return command.shot;
	case ActionInput::Sub:     return command.sub;
	case ActionInput::Special: return command.special;
	case ActionInput::Melee:   return command.melee;
	}
	return false;
}

int ActionSystem::ActiveLimit(const ActionData& action, const InputCommand& command) {
	// 押しっぱなし撃ちでない技は今までどおり active フレームぴったり
	if (action.bullet.holdFrames <= 0) {
		return action.active;
	}

	// 押している間は上限まで伸びる。離したら active（最低保証）まで縮み、
	// 既に active を過ぎていれば縮んだ時点で持続が終わります。
	//
	// **「離した」を状態として覚えていません。** 毎フレームの押下だけで決まるので、
	// active に届く前に押し直せば持続は続きます（同じトリガーの撃ち直しなので自然な挙動）。
	// active を過ぎてから離すと、そのフレームで硬直へ移るので押し直しても戻れません。
	return IsHeld(action.input, command) ? action.bullet.holdFrames : action.active;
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
	pendingDerive_ = false;
	return true;
}

bool ActionSystem::TryCancelIntoAction(const InputCommand& command) {
	if (currentIndex_ < 0) {
		return false;
	}

	const ActionData& action = table_->Get(static_cast<size_t>(currentIndex_));
	if (action.cancelActions.empty() || actionFrame_ < action.cancelFrom) {
		return false;
	}

	// 書いてある順に見る。同じフレームに複数のボタンが来たら先に書いたほうが勝つ
	for (const std::string& name : action.cancelActions) {
		int index = table_->IndexOfName(name);
		if (index < 0) {
			continue; // 綴り間違い。ActionTable の読み込み時に警告済み
		}

		const ActionData& next = table_->Get(static_cast<size_t>(index));
		if (!IsTriggered(next.input, command)) {
			continue;
		}
		if (!ConsumeAmmo(index)) {
			continue; // 弾切れの技へはキャンセルできない
		}

		StartAction(index);
		return true;
	}

	return false;
}

void ActionSystem::BufferDerive(const InputCommand& command) {
	if (currentIndex_ < 0 || !command.meleeTrigger) {
		return;
	}

	// 派生を持たない技で覚えても捨てるだけなので、ここで弾いておく
	if (table_->Get(static_cast<size_t>(currentIndex_)).next.empty()) {
		return;
	}

	pendingDerive_ = true;
}

bool ActionSystem::TryDerive() {
	if (!pendingDerive_ || currentIndex_ < 0) {
		return false;
	}

	const ActionData& action = table_->Get(static_cast<size_t>(currentIndex_));
	if (action.next.empty()) {
		pendingDerive_ = false;
		return false;
	}

	// 受付を過ぎた。溜めていた入力はここで捨てる
	if (actionFrame_ > action.deriveUntil) {
		pendingDerive_ = false;
		return false;
	}

	// まだ早い。押した事実は覚えたまま窓が開くのを待つ
	if (actionFrame_ < action.deriveFrom) {
		return false;
	}

	int index = table_->IndexOfName(action.next);
	if (index < 0) {
		pendingDerive_ = false;
		return false;
	}

	StartAction(index);
	return true;
}

void ActionSystem::FireBullet(const Context& context) {
	if (!context.bullets || currentIndex_ < 0) {
		return;
	}

	const ActionData& action = table_->Get(static_cast<size_t>(currentIndex_));
	const BulletSpec& spec = action.bullet;

	// 左右の砲門から交互に。頭部バルカンのように2門ある武装のためのもので、
	// 指定が無ければ x はそのまま
	Vector3 offset = spec.muzzleOffset;
	if (spec.mirrorMuzzle) {
		if (muzzleFlipped_) {
			offset.x = -offset.x;
		}
		muzzleFlipped_ = !muzzleFlipped_;
	}

	// 銃口位置。ボーンが引けたら、オフセットをそのボーンの空間で解釈する。
	// こうするとモーションと上半身の追従がそのまま乗り、銃の先から弾が出る。
	//
	// **どのボーンかは技ごとに変えられます**（手に持った銃と頭部バルカンで違うため）。
	// 技が指定していなければ、その機体の既定（技表の muzzleJoint）を使う
	const float sinYaw = std::sin(context.facingYaw);
	const float cosYaw = std::cos(context.facingYaw);

	const std::string& jointName =
		spec.muzzleJoint.empty() ? table_->GetMuzzleJoint() : spec.muzzleJoint;

	Matrix4x4 jointMatrix{};
	const bool hasJoint = !jointName.empty() && context.joints
		&& context.joints->TryGetJointWorldMatrix(jointName, jointMatrix);

	Vector3 muzzle;
	if (hasJoint) {
		muzzle = TransformVectorByMatrix(offset, jointMatrix);
	} else {
		// ボーンを持たないモデル。機体ローカルのオフセットを向きで回して足す
		muzzle = context.position;
		muzzle.x += offset.x * cosYaw + offset.z * sinYaw;
		muzzle.y += offset.y;
		muzzle.z += -offset.x * sinYaw + offset.z * cosYaw;
	}

	// 撃つ向き。
	//
	// 既定は「対象がいればその中心へ、いなければ機体の正面へ」。
	// バルカンのような撒く武装（aimAlongUpperBody）は相手を狙わず、
	// **上半身が実際に向いた方向へまっすぐ出ます**。背骨の限界を超えた相手には当たりません
	Vector3 direction = { sinYaw, 0.0f, cosYaw };
	if (spec.aimAlongUpperBody) {
		if (Length(context.upperBodyForward) > kDirectionEpsilon) {
			direction = Normalize(context.upperBodyForward);
		}
	} else if (context.target) {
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
	request.reaction = action.GetReaction();

	context.bullets->Fire(request);
}

void ActionSystem::ResolveMeleeHit(const Context& context) {
	if (currentIndex_ < 0 || !context.hittables) {
		return;
	}

	const ActionData& action = table_->Get(static_cast<size_t>(currentIndex_));
	if (!action.melee.enabled) {
		return;
	}

	// 1段につき1回だけ。持続の間ずっと判定が出ているので、これが無いと
	// 相手が判定の中に居続けるあいだ毎フレーム当たってしまう
	if (hasHitThisAction_) {
		return;
	}

	// 判定の中心。突進が目指す点でもある（UpdateAdvance と同じ点を使う）
	Vector3 center = ToWorld(context.position, context.facingYaw, action.melee.offset);

	for (IHittable* target : *context.hittables) {
		// 味方は素通し。弾と同じ関数を通すので、敵同士が殴り合う穴は
		// 対象の一覧を分けなくても塞がります
		if (!IsHostile(context.owner, target) || !target->IsHittable()) {
			continue;
		}

		Vector3 diff = target->GetCenterPosition() - center;
		if (Length(diff) > action.melee.radius + target->GetHitRadius()) {
			continue;
		}

		HitInfo hit;
		hit.damage = action.damage;
		hit.downValue = action.downValue;
		hit.reaction = action.GetReaction();

		// 吹き飛ぶ向きは水平にならす。真上や真下へ飛ばすと拾いようがなくなる
		Vector3 direction = { diff.x, 0.0f, diff.z };
		hit.direction = (Length(direction) > kDirectionEpsilon)
			? Normalize(direction)
			: Vector3{ std::sin(context.facingYaw), 0.0f, std::cos(context.facingYaw) };

		// 火花を散らす場所。刃と相手の中間に置くと、めり込みでも埋もれずに見える
		hit.position = center + diff * 0.5f;

		target->ApplyHit(hit);

		hasHitThisAction_ = true;
		++meleeHitCount_;

		// 1フレームに複数人を巻き込まない。多数を相手にする前提なので、
		// ここを開けると1振りで全員に入って壊れる
		break;
	}
}

void ActionSystem::UpdateAdvance(const Context& context) {
	// 「届いたか」「追える相手がいるか」は毎フレーム立て直す。
	// 前のフレームの結果を持ち越すと、相手が離れても突進が終わったままになる
	advanceReached_ = false;
	advanceHasTarget_ = false;

	if (currentIndex_ < 0) {
		return;
	}

	const ActionData& action = table_->Get(static_cast<size_t>(currentIndex_));
	const AdvanceSpec& advance = action.advance;
	if (advance.speed <= 0.0f) {
		return;
	}

	// 突進する技は、突進が終わった後も技のあいだ空中で自分を保持する。
	// 斬っている最中に落ちて着地硬直に入ると、技がそこで畳まれてしまう。
	// 浮いているぶんのブースト消費は Locomotion 側が持つ（技の存在を移動層に持ち込まないため）
	hasAdvance_ = true;
	advanceVelocity_ = { 0.0f, 0.0f, 0.0f };

	if (phase_ != Phase::Advance) {
		return; // 斬りかかり中はその場で浮いたまま。誘導はしない
	}

	// 追う相手がいなければ前へ出るだけで、伸ばさずにすぐ斬りかかる。
	// ロックを外して振ったときの空振りがこれ
	Vector3 forward = { std::sin(context.facingYaw), 0.0f, std::cos(context.facingYaw) };
	if (!context.target) {
		advanceVelocity_ = forward * advance.speed;
		return;
	}

	// 目指すのは「刃が届く位置」で、機体の足元ではありません。近接判定と同じ点から
	// 測ることで、高さの違いがそのまま突進の向きに乗ります。
	// ここを水平に潰すと、浮いたまま相手の頭上を素通りして空振りします
	Vector3 blade = ToWorld(context.position, context.facingYaw, action.melee.offset);
	Vector3 toTarget = context.target->GetCenterPosition() - blade;
	float distance = Length(toTarget);

	// 遠すぎる相手は追わない。「近づかないと当たらない」を成立させるための線引きで、
	// ここを外すと画面端からでも吸い付いてしまう。
	// この距離でも突進は伸びず、前へ出ながらその場で振って空振りする
	if (distance > advance.maxRange) {
		advanceVelocity_ = forward * advance.speed;
		return;
	}

	// ここまで来た相手は「追いかける対象」。届くまで突進を伸ばしてよい
	advanceHasTarget_ = true;

	// もう届いている。踏み込みを止めて相手に重ならないようにする
	if (distance <= advance.stopDistance || distance <= kDirectionEpsilon) {
		advanceReached_ = true;
		return;
	}

	// 残りが1フレームぶんの移動量以下なら、このフレームで詰め切る＝到達とみなす。
	// 「距離が stopDistance を割ってから」にすると、よろけて下がっていく相手には永久に届かない。
	// 相手が離れたぶん残り距離が戻り、こちらの踏み込みも同じだけ小さくなるので、
	// 差が縮まらないまま突進だけが上限まで続いてしまう
	float remaining = distance - advance.stopDistance;
	if (remaining <= advance.speed) {
		advanceReached_ = true;
	}

	// 行き過ぎて相手の裏に出ないよう、残りの距離で頭打ちにする
	float step = (std::min)(advance.speed, remaining);
	advanceVelocity_ = Normalize(toTarget) * step;
}

void ActionSystem::UpdateReload() {
	for (size_t i = 0; i < ammo_.size(); ++i) {
		const ActionData& action = table_->Get(i);

		// 弾数を持たない技（格闘）はリロードするものが無い
		if (action.ammoMax <= 0) {
			continue;
		}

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

		// 移動を殺すなら、移動を始めるトリガーも殺す。
		// これが無いと、キャンセルが通っていないフレームでもステップやBDで技を
		// 抜けられてしまい、cancelFrom を書いた意味が無くなる。
		// キャンセルが成立した場合は先に技が終わっているので、ここには来ません
		filtered.stepTrigger = false;
		filtered.boostDashTrigger = false;
		filtered.jumpTrigger = false;
	}

	return filtered;
}

bool ActionSystem::GetAdvanceVelocity(Vector3& out) const {
	if (!hasAdvance_) {
		return false;
	}
	out = advanceVelocity_;
	return true;
}

const ActionData* ActionSystem::GetCurrentAction() const {
	if (!table_ || currentIndex_ < 0) {
		return nullptr;
	}
	return &table_->Get(static_cast<size_t>(currentIndex_));
}

const std::string& ActionSystem::GetCurrentWeapon() const {
	static const std::string kNone;
	const ActionData* action = GetCurrentAction();
	return action ? action->weapon : kNone;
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

const std::string& ActionSystem::GetIcon(ActionInput input) const {
	// 技表を持っていない個体もあるので、返す先を1つ用意しておく
	static const std::string kNone;
	if (!table_) { return kNone; }
	int index = table_->IndexOf(input);
	return (index >= 0) ? table_->Get(static_cast<size_t>(index)).icon : kNone;
}

float ActionSystem::GetReloadRate(ActionInput input) const {
	if (!table_) { return 0.0f; }
	int index = table_->IndexOf(input);
	if (index < 0) { return 0.0f; }

	const ActionData& action = table_->Get(static_cast<size_t>(index));
	// 弾数無限の技（格闘）と、回復フレームが未設定の技は進捗を持たない
	if (action.ammoMax <= 0 || action.reloadFrames <= 0) { return 0.0f; }
	if (ammo_[static_cast<size_t>(index)] >= action.ammoMax) { return 0.0f; }

	float rate = static_cast<float>(reloadTimers_[static_cast<size_t>(index)])
		/ static_cast<float>(action.reloadFrames);
	return std::clamp(rate, 0.0f, 1.0f);
}

void ActionSystem::ChangePhase(Phase next) {
	phase_ = next;
	phaseFrame_ = 0;
}

const char* ActionSystem::GetPhaseName(Phase phase) {
	switch (phase) {
	case Phase::None:     return "None";
	case Phase::Advance:  return "Advance";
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
		bool canCancel = !action.cancelInto.empty() || !action.cancelActions.empty();
		ImGui::Text("Action: %s  %s (%d F)  total %d / %d",
			action.name.c_str(), GetPhaseName(phase_), phaseFrame_, actionFrame_, action.TotalFrames());
		ImGui::Text("        cancel %s (from %d F)",
			(actionFrame_ >= action.cancelFrom && canCancel) ? "OPEN" : "closed",
			action.cancelFrom);

		// 派生が見えないと「入力が早すぎたのか窓が閉じたのか」が切り分けられない
		if (!action.next.empty()) {
			bool inWindow = actionFrame_ >= action.deriveFrom && actionFrame_ <= action.deriveUntil;
			ImGui::Text("        derive -> %s  %s (%d - %d F)%s",
				action.next.c_str(), inWindow ? "OPEN" : "closed",
				action.deriveFrom, action.deriveUntil,
				pendingDerive_ ? "  [buffered]" : "");
		}

		if (action.melee.enabled) {
			ImGui::Text("        melee %s", hasHitThisAction_ ? "HIT" : "no hit yet");
		}
	} else {
		ImGui::Text("Action: None");
	}

	if (hasAdvance_) {
		ImGui::Text("        advance %.2f / F", Length(advanceVelocity_));
	}
	ImGui::Text("Melee hits: %d", meleeHitCount_);

	for (size_t i = 0; i < ammo_.size(); ++i) {
		const ActionData& action = table_->Get(i);

		// 弾数を持たない技は「無限」とだけ出す。0/0 と並ぶと弾切れに見える
		if (action.ammoMax <= 0) {
			ImGui::Text("  %-10s inf", action.name.c_str());
			continue;
		}

		ImGui::Text("  %-10s %d / %d", action.name.c_str(), ammo_[i], action.ammoMax);
		if (ammo_[i] < action.ammoMax) {
			ImGui::SameLine();
			ImGui::Text("(reload %d / %d F)", reloadTimers_[i], action.reloadFrames);
		}
	}
#endif
}
