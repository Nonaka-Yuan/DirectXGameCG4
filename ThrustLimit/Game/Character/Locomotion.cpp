#include "Locomotion.h"
#include <algorithm>
#include <cmath>

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

using namespace MyMath;

namespace {
	/// <summary>方向ベクトルが「入力あり」とみなせるかの下限</summary>
	constexpr float kDirectionEpsilon = 0.01f;

	/// <summary>ジャンプを発動すべき入力かどうか。</summary>
	/// <remarks>
	/// boostDashTrigger を含めているのは、直前の TryStartBoostDash が
	/// 「方向入力なし」「ゲージ不足」で弾かれた場合の受け皿です。
	/// コントローラ側は2度押しを検出した時点で保留中のジャンプを捨てているため、
	/// ここで拾わないと、その場で2度押ししたときにBDもジャンプも出ずに入力が消えます。
	/// </remarks>
	bool WantsJump(const InputCommand& command) {
		return command.jumpTrigger || command.boostDashTrigger;
	}
}

void Locomotion::SlideVelocity(const Vector3& normal) {
	// 法線の長さが取れないと向きが決まらない。呼び出し側が「押されていない」ケースで
	// ゼロベクトルを渡してくるので、ここで黙って弾く
	float lengthSquared = normal.x * normal.x + normal.y * normal.y + normal.z * normal.z;
	if (lengthSquared <= kDirectionEpsilon * kDirectionEpsilon) {
		return;
	}

	Vector3 unitNormal = normal * (1.0f / std::sqrt(lengthSquared));

	// 面の外を向いている成分だけを抜く。内向き（法線と同じ側）の速度は残すので、
	// 制限から離れる操作は普通に効きます
	float intoSurface = velocity_.x * unitNormal.x + velocity_.y * unitNormal.y + velocity_.z * unitNormal.z;
	if (intoSurface >= 0.0f) {
		return;
	}

	velocity_ -= unitNormal * intoSurface;
}

void Locomotion::Initialize(const Vector3& position) {
	position_ = position;
	velocity_ = { 0.0f, 0.0f, 0.0f };
	boostGauge_ = parameters_.boostMax;
	state_ = State::Ground;
	stateFrame_ = 0;
	isOverheatLanding_ = false;
	landingStunFrames_ = parameters_.landingFrames;
	keepInertia_ = false;
	boostReleaseFrames_ = 0;
	hasLandedWhileDown_ = false;
	isDefeated_ = false;
	hasJustStoodUp_ = false;
	hasExternalVelocity_ = false;
}

void Locomotion::Update(const InputCommand& command) {
	++stateFrame_;

	// 1フレームだけ立てる合図なので、毎フレーム先頭で倒しておく
	hasJustStoodUp_ = false;

	const Vector3 inputDirection = MakeInputDirection(command);
	Vector3 facingDirection = inputDirection;
	// 既定は「向きを変えない」。動いている状態だけが Movement を立てる
	FacingMode facingMode = FacingMode::Hold;

	switch (state_) {
	case State::Ground:
	{
		// 接地してしばらく置いてからブーストが戻る。ステップ直後に全快すると
		// ステップ→BD が消費なしで繋がってしまうため。
		// 空中から降りてきた場合は Landing の硬直明けに全快済みなので、ここは素通りになる
		if (stateFrame_ >= parameters_.groundRecoveryDelay) {
			boostGauge_ = parameters_.boostMax;
		}
		velocity_.y = 0.0f;

		if (TryStartStep(command, inputDirection)) { break; }
		// 着地硬直明けに2度目の押下が来た場合でもBDを取りこぼさない
		if (TryStartBoostDash(command, inputDirection)) { break; }
		if (WantsJump(command)) {
			ChangeState(State::Rise);
			// 地上からの通常ジャンプなので慣性は引き継がない
			keepInertia_ = false;
			// この場で上昇速度を与えて地面から離す。
			// ここを次フレームに任せると、y速度0のまま接地判定に引っかかって
			// 離陸できずに着地硬直へ落ちる
			velocity_.y = parameters_.riseSpeed;
			break;
		}

		// 目標速度へ寄せる。追従率を上げるほど地上移動がキビキビする
		Vector3 target = inputDirection * parameters_.walkSpeed;
		velocity_.x = Lerp(velocity_.x, target.x, parameters_.groundFriction);
		velocity_.z = Lerp(velocity_.z, target.z, parameters_.groundFriction);
		break;
	}

	case State::Rise:
	{
		if (TryStartStep(command, inputDirection)) { break; }
		if (TryStartBoostDash(command, inputDirection)) { break; }

		// ジャンプを離した時点で上昇をやめる（ここが降りテクの土台になる）
		if (!command.jump) {
			ChangeState(State::Fall);
			break;
		}
		if (ConsumeBoost(parameters_.riseCost)) {
			ChangeState(State::Overheat);
			break;
		}

		velocity_.y = parameters_.riseSpeed;

		// 慣性ジャンプ中は水平の勢いをほとんど殺さずに上昇する。
		// 方向入力は軌道をわずかに曲げる程度にしか効かない
		float responseRate = keepInertia_
			? parameters_.inertiaRiseFriction
			: parameters_.airFriction * 4.0f;

		Vector3 target = inputDirection * parameters_.riseMoveSpeed;
		velocity_.x = Lerp(velocity_.x, target.x, responseRate);
		velocity_.z = Lerp(velocity_.z, target.z, responseRate);
		break;
	}

	case State::BoostDash:
	{
		if (TryStartStep(command, inputDirection)) { break; }

		// BD中の2度押しでBDを出し直す（方向転換つき）。
		// WantsJump は boostDashTrigger も拾ってしまうので、必ずその手前で試すこと。
		// 順番を逆にすると、BDを出そうとした2度押しが慣性ジャンプに化ける
		if (TryStartBoostDash(command, inputDirection)) { break; }

		// BD中にジャンプを押し直すと慣性ジャンプ。
		// BDの水平速度をそのまま持ち上げるので、勢いを保ったまま上昇できる
		if (WantsJump(command) && boostGauge_ > 0.0f) {
			ChangeState(State::Rise);
			keepInertia_ = true;
			velocity_.y = parameters_.riseSpeed;
			break;
		}

		// 一度BDに入ったら、ジャンプを離しても方向入力が続いているあいだは飛び続ける。
		// ボタンを押し続けなくても移動できるので、その間ジャンプボタンを
		// 慣性ジャンプや射撃の操作に回せる。
		// 猶予が効くのはジャンプも方向入力も無くなってからで、
		// これが無いと離した瞬間に落ちて慣性ジャンプの押し直しが間に合わない
		bool keepsBoosting = command.jump || Length(inputDirection) > kDirectionEpsilon;
		if (keepsBoosting) {
			boostReleaseFrames_ = 0;
		} else {
			++boostReleaseFrames_;
			if (boostReleaseFrames_ > parameters_.boostDashReleaseGraceFrames) {
				ChangeState(State::Fall);
				break;
			}
		}

		if (ConsumeBoost(parameters_.boostDashCost)) {
			ChangeState(State::Overheat);
			break;
		}

		// 方向入力があればBDの進行方向を少しずつ寄せる。
		// 角度で補間しているので、真後ろを入力してもベクトルが潰れない
		if (Length(inputDirection) > kDirectionEpsilon) {
			float currentYaw = std::atan2(lockedDirection_.x, lockedDirection_.z);
			float targetYaw = std::atan2(inputDirection.x, inputDirection.z);
			float turnedYaw = LerpShortAngle(currentYaw, targetYaw, parameters_.boostDashTurnRate);
			lockedDirection_ = { std::sin(turnedYaw), 0.0f, std::cos(turnedYaw) };
		}

		// BDは常に等速。高度は維持する
		velocity_ = lockedDirection_ * parameters_.boostDashSpeed;
		velocity_.y = 0.0f;
		facingDirection = lockedDirection_;
		facingMode = FacingMode::Movement;
		break;
	}

	case State::Step:
	{
		// ステップはBDでキャンセルできる。伸ばしている途中でも切り上げて飛べる。
		// 再ステップは受け付けない（TryStartStep 側で弾いている）
		if (TryStartBoostDash(command, inputDirection)) { break; }

		// ボタンを押し続けているあいだは伸びる。離した時点で終わるが、
		// 最低でも stepFrames は出るので、軽く押しただけでも1回ぶんのステップになる。
		// ゲージが尽きたら伸ばすのをやめる（ステップ自体は完走して、終了時にオーバーヒート）
		bool canExtend = command.step && boostGauge_ > 0.0f;
		int limit = canExtend
			? (std::max)(parameters_.stepFrames, parameters_.stepMaxFrames)
			: parameters_.stepFrames;
		if (stateFrame_ >= limit) {
			// ステップ終了時に慣性を完全に殺すのがEXVSのステップの肝
			velocity_ = { 0.0f, 0.0f, 0.0f };

			if (boostGauge_ <= 0.0f) {
				ChangeState(State::Overheat);
			} else if (position_.y <= parameters_.groundY) {
				ChangeState(State::Ground);
			} else {
				ChangeState(State::Fall);
			}
			break;
		}

		// 最短ぶんを過ぎてから伸ばしているフレームだけゲージを食う
		if (stateFrame_ >= parameters_.stepFrames) {
			ConsumeBoost(parameters_.stepExtendCost);
		}

		velocity_ = lockedDirection_ * parameters_.stepSpeed;
		velocity_.y = 0.0f;
		// ステップは相手のほうへ向き直る（EXVSのステップと同じ）。
		// ロックが無ければ踏み出した方向を向く
		facingDirection = hasLockYaw_
			? Vector3{ std::sin(lockYaw_), 0.0f, std::cos(lockYaw_) }
			: lockedDirection_;
		facingMode = FacingMode::Movement;
		break;
	}

	case State::Fall:
	{
		if (TryStartStep(command, inputDirection)) { break; }
		if (TryStartBoostDash(command, inputDirection)) { break; }
		if (WantsJump(command) && boostGauge_ > 0.0f) {
			ChangeState(State::Rise);
			// 落下中に残っている水平の勢いをそのまま持ち上げる（BD解除後の慣性ジャンプ）
			keepInertia_ = true;
			velocity_.y = parameters_.riseSpeed;
			break;
		}

		velocity_.y = (std::max)(velocity_.y - parameters_.gravity, -parameters_.maxFallSpeed);

		// 自由落下中は水平の慣性が残る（方向転換はほぼ効かない）。
		// 慣性ジャンプから落ちてきた場合はさらに勢いを残す。ここを通常と同じにすると、
		// ジャンプを離した瞬間に失速して慣性ジャンプの意味が無くなる
		{
			float fallResponse = keepInertia_
				? parameters_.inertiaFallFriction
				: parameters_.airFriction;
			velocity_.x = Lerp(velocity_.x, 0.0f, fallResponse);
			velocity_.z = Lerp(velocity_.z, 0.0f, fallResponse);
		}
		break;
	}

	case State::Landing:
	{
		// 硬直が明けるまでは一切動けない。ブーストの回復は硬直が明けてから
		// （Ground に入った時点）なので、ここでは戻さない
		velocity_ = { 0.0f, 0.0f, 0.0f };

		// 地面に着いた時点で慣性は終わり。ここで落としておかないと、
		// 次に地上から普通にジャンプしたときまで慣性が効いてしまう
		keepInertia_ = false;

		// 長さは着地した瞬間の残量で決まっている（CalculateLandingFrames）
		if (stateFrame_ >= landingStunFrames_) {
			// 硬直が明けたここで回復する。Ground 側でも毎フレーム満タンにしているが、
			// 「硬直が終わったら回復」を1フレームずらさないために、この場で戻す
			boostGauge_ = parameters_.boostMax;
			isOverheatLanding_ = false;
			ChangeState(State::Ground);
		}
		break;
	}

	case State::Overheat:
	{
		// 入力を一切受け付けずに落ちるだけ
		velocity_.y = (std::max)(velocity_.y - parameters_.gravity, -parameters_.maxFallSpeed);
		velocity_.x = Lerp(velocity_.x, 0.0f, parameters_.airFriction);
		velocity_.z = Lerp(velocity_.z, 0.0f, parameters_.airFriction);
		break;
	}

	case State::Stagger:
	{
		// よろけ。押し戻されながら短い硬直。入力は一切受け付けない
		velocity_.y = (std::max)(velocity_.y - parameters_.gravity, -parameters_.maxFallSpeed);
		velocity_.x = Lerp(velocity_.x, 0.0f, parameters_.airFriction);
		velocity_.z = Lerp(velocity_.z, 0.0f, parameters_.airFriction);

		if (stateFrame_ >= parameters_.staggerFrames) {
			ChangeState(position_.y <= parameters_.groundY ? State::Ground : State::Fall);
		}
		break;
	}

	case State::Down:
	{
		velocity_.y = (std::max)(velocity_.y - parameters_.gravity, -parameters_.maxFallSpeed);
		velocity_.x = Lerp(velocity_.x, 0.0f, parameters_.airFriction);
		velocity_.z = Lerp(velocity_.z, 0.0f, parameters_.airFriction);

		// 転がっている間は接地しても着地硬直に入れない（下の接地処理で除外している）。
		// 地面に着いてから一定時間寝てから起き上がる
		if (hasLandedWhileDown_) {
			if (isDefeated_) {
				ChangeState(State::Defeated);
			} else if (stateFrame_ >= parameters_.downLyingFrames) {
				ChangeState(State::StandUp);
			}
		}
		break;
	}

	case State::StandUp:
	{
		velocity_ = { 0.0f, 0.0f, 0.0f };
		if (stateFrame_ >= parameters_.standUpFrames) {
			// このフレームだけ立つ。Character がこれを見て無敵を張る
			hasJustStoodUp_ = true;
			ChangeState(State::Ground);
		}
		break;
	}

	case State::Defeated:
	{
		// 倒れたまま。撃破演出と再出撃はM6で入れる
		velocity_ = { 0.0f, 0.0f, 0.0f };
		break;
	}
	}

	// --- 外部からの速度上書き（格闘の突進）---
	// 状態機械が出した速度を捨てて、指示された値をそのまま使う。
	// 落下が止まるのは意図したとおりで、これが「格闘中は空中で止まる」の実体
	if (hasExternalVelocity_) {
		velocity_ = externalVelocity_;
		hasExternalVelocity_ = false;

		// 浮かされているあいだはブーストを食う。地上で振っているぶんには取らない。
		// 尽きたらオーバーヒートし、IsActionLocked が立って技も畳まれる
		if (position_.y > parameters_.groundY) {
			if (ConsumeBoost(parameters_.actionHoverCost)) {
				ChangeState(State::Overheat);
			}
		}
	}

	// --- 振り向き撃ち ---
	// ロック対象を向いて水平の勢いを殺す。落下は止めないので、空中で撃てば降りていく。
	// 「なぜ向くのか」は呼ぶ側の都合なので、ここでは理由を持たない
	// このフレームの向きをロック方向に固定したか。
	// 立っていると、後段の「進行方向を向く」がここを上書きしない
	bool facingLockedToTarget = false;
	if (turnToLockRequested_ && hasLockYaw_) {
		velocity_.x = 0.0f;
		velocity_.z = 0.0f;
		facingDirection = { std::sin(lockYaw_), 0.0f, std::cos(lockYaw_) };
		facingMode = FacingMode::Movement;
		facingLockedToTarget = true;
	} else if (faceLockRequested_ && hasLockYaw_) {
		// 向きだけロック方向へ。勢いは触らないので、撃ちながら横へ流れられる。
		// 上半身を捻れないリグ（背骨のボーンが無い機体）は、機体ごとこれで狙いを向く
		facingDirection = { std::sin(lockYaw_), 0.0f, std::cos(lockYaw_) };
		facingMode = FacingMode::Movement;
		facingLockedToTarget = true;
	}
	turnToLockRequested_ = false;
	faceLockRequested_ = false;

	// --- 位置の更新 ---
	const float previousY = position_.y;
	const float previousVelocityY = velocity_.y;
	position_ += velocity_;

	// --- 接地処理 ---
	if (position_.y <= parameters_.groundY) {
		position_.y = parameters_.groundY;
		velocity_.y = 0.0f;

		// 降りてきた時だけ着地硬直に入れる。
		// 地上ステップや離陸フレームを着地と誤判定しないための条件。
		// 地面すれすれで降下に転じた場合も拾えるよう、下向きの速度でも成立させる
		bool wasAirborne = previousY > parameters_.groundY + kDirectionEpsilon;
		bool isDescending = previousVelocityY < 0.0f;
		if (wasAirborne || isDescending) {
			switch (state_) {
			case State::Rise:
			case State::BoostDash:
			case State::Fall:
			case State::Overheat:
				isOverheatLanding_ = (state_ == State::Overheat);
				// 硬直の長さは着地したこの瞬間の残量で決まる。
				// 硬直明けに全快するので、後から計算し直すと必ず最短になってしまう
				landingStunFrames_ = CalculateLandingFrames();
				velocity_ = { 0.0f, 0.0f, 0.0f };
				ChangeState(State::Landing);
				break;

			case State::Down:
				// ダウン中は着地硬直に入れず、転がったまま寝る。
				// ここから寝ている時間を数え始めたいので経過フレームを巻き戻す
				if (!hasLandedWhileDown_) {
					hasLandedWhileDown_ = true;
					stateFrame_ = 0;
				}
				velocity_ = { 0.0f, 0.0f, 0.0f };
				break;

			default:
				break;
			}
		}
	}

	// 一定以上の速度で動いているあいだは進行方向を向く。
	// 入力ではなく速度で見ているので、慣性ジャンプのように入力を切って飛んでいる間も
	// 勢いの向きを向き続ける。減速して止まれば、その向きのまま固まる。
	// 移動入力の基準は対象のままなので、操作感は変わらず見た目の向きだけが変わる
	// ロック方向へ向かされているフレームはそちらが優先。
	// ここで進行方向に上書きすると、振り向き撃ちは振り向けず、
	// 撃ちながら横へ流れる機体は流れた方向を向いてしまう
	if (!facingLockedToTarget && (state_ == State::Ground || state_ == State::Rise || state_ == State::Fall)) {
		Vector3 horizontal = { velocity_.x, 0.0f, velocity_.z };
		if (Length(horizontal) > parameters_.movementFacingSpeed) {
			facingDirection = horizontal;
			facingMode = FacingMode::Movement;
		}
	}

	// --- 向きの更新 ---
	// 動いていないフレームは何もしない。止まった向きがそのまま残る
	if (facingMode == FacingMode::Movement && state_ != State::Landing && state_ != State::Overheat) {
		UpdateFacing(facingDirection);
	}
}

void Locomotion::ChangeState(State next) {
	state_ = next;
	stateFrame_ = 0;
	// 前のBDで溜まった離し猶予を次のBDへ持ち越さない
	boostReleaseFrames_ = 0;
}

Vector3 Locomotion::MakeInputDirection(const InputCommand& command) const {
	Vector3 direction = { command.move.x, 0.0f, command.move.y };
	if (std::abs(direction.x) < kDirectionEpsilon && std::abs(direction.z) < kDirectionEpsilon) {
		return { 0.0f, 0.0f, 0.0f };
	}

	// 入力を「移動の基準となる向き」へ回す。
	// M0はカメラyaw、M1以降はロック対象への向きを渡すことで相対移動になる
	direction = TransformNormal(direction, MakeRotateYMatrix(moveBasisYaw_));
	return Normalize(direction);
}

bool Locomotion::TryStartStep(const InputCommand& command, const Vector3& inputDirection) {
	if (!command.stepTrigger) { return false; }
	if (state_ == State::Step) { return false; } // ステップ中の再ステップはM2のキャンセルルートで解禁する
	if (boostGauge_ < parameters_.stepCost) { return false; }

	if (Length(inputDirection) > kDirectionEpsilon) {
		lockedDirection_ = inputDirection;
	} else {
		// 方向入力が無ければ正面へステップ
		lockedDirection_ = { std::sin(facingYaw_), 0.0f, std::cos(facingYaw_) };
	}

	// ステップは終了時に慣性を完全に殺すので、慣性ジャンプの継続もここで打ち切る
	keepInertia_ = false;

	// ゲージが尽きてもステップ自体は完走させ、終了時にオーバーヒートさせる
	ConsumeBoost(parameters_.stepCost);
	ChangeState(State::Step);
	return true;
}

bool Locomotion::TryStartBoostDash(const InputCommand& command, const Vector3& inputDirection) {
	// ジャンプの2度押しでのみ発動する。
	// 単発の押し直しは Rise 側で慣性ジャンプとして処理される
	if (!command.boostDashTrigger) { return false; }
	if (Length(inputDirection) <= kDirectionEpsilon) { return false; }
	if (boostGauge_ < parameters_.boostDashInitialCost) { return false; }

	lockedDirection_ = inputDirection;
	ConsumeBoost(parameters_.boostDashInitialCost);
	ChangeState(State::BoostDash);
	return true;
}

void Locomotion::Revive() {
	// その場での復帰。高さだけは下の Revive が地面へ着け直す。
	// 向きは動かさない（位置が変わらないのに振り向くと瞬間移動に見えるため）
	Revive(position_, facingYaw_);
}

void Locomotion::Revive(const Vector3& position, float facingYaw) {
	isDefeated_ = false;
	hasLandedWhileDown_ = false;
	hasJustStoodUp_ = false;
	isOverheatLanding_ = false;
	keepInertia_ = false;

	velocity_ = { 0.0f, 0.0f, 0.0f };
	boostGauge_ = parameters_.boostMax;

	// 向きと、向きから作られるものを揃えて戻す。
	// ここを飛ばすと、やり直した機体が前回の最後の向きのまま立ちます
	facingYaw_ = facingYaw;
	lockedDirection_ = { std::sin(facingYaw_), 0.0f, std::cos(facingYaw_) };

	// ロック方向と、まだ消費されていない振り向きの要求も落とす。
	// 対象は Revive の後に配り直されるので、前の対象を指したまま持ち越さない
	hasLockYaw_ = false;
	lockYaw_ = 0.0f;
	turnToLockRequested_ = false;
	faceLockRequested_ = false;
	hasExternalVelocity_ = false;
	externalVelocity_ = { 0.0f, 0.0f, 0.0f };

	position_ = position;
	// 空中で復帰させると Ground のまま浮いたままになるので、足を地面に着ける。
	// 浮遊機体は groundY 自体が浮遊高度なので、これで正しい高さに出る
	position_.y = parameters_.groundY;
	ChangeState(State::Ground);
}

void Locomotion::ApplyHitReaction(HitReaction reaction, const Vector3& direction, bool isDefeated) {
	if (state_ == State::Defeated) {
		return; // 倒れた後は何をされても動かない
	}

	isDefeated_ = isDefeated_ || isDefeated;

	// --- のけぞらない被弾（マシンガンなどの刻む弾） ---
	// ダメージとダウン値は Status 側で既に通っているので、ここでやめても削れます。
	// **1発ごとによろけを取ると、当て続けているあいだ相手が永久に動けなくなります**
	// （よろけに入り直すたびに硬直が延びるため）。
	// ダウン値が上限に達した時点で Status が Down へ昇格させるので、無力化はそちらの担当です。
	if (reaction == HitReaction::None && !isDefeated) {
		return;
	}

	// --- すでにダウンしているなら、ダウンをやり直さない ---
	// 入れ直すと hasLandedWhileDown_ が false に戻って浮き直すので、当て続けるだけで
	// 相手が永久に着地できなくなります（空中でのお手玉）。
	// ダメージと補正は Status 側で通っているので、追撃そのものは成立します。
	// **ダウンの長さと軌道を攻撃側の入力で変えさせない**、というのがここの約束です。
	if (state_ == State::Down || state_ == State::StandUp) {
		if (isDefeated) {
			// 起き上がりモーション中に撃破されたら、そこで倒れる。
			// ダウン中なら着地の処理が Defeated へ送るので、ここでは何もしない
			if (state_ == State::StandUp) {
				ChangeState(State::Defeated);
			}
		}
		return;
	}

	// 押し出しは水平方向だけ使う。弾が上下に飛んでいても、
	// のけぞりで真上に打ち上がったり地面へめり込んだりしないようにする
	Vector3 push = { direction.x, 0.0f, direction.z };
	float length = Length(push);
	push = (length > kDirectionEpsilon) ? push * (1.0f / length) : Vector3{ 0.0f, 0.0f, 0.0f };

	if (reaction == HitReaction::Down || isDefeated) {
		hasLandedWhileDown_ = false;
		velocity_ = push * parameters_.downKnockback;
		velocity_.y = parameters_.downLaunchSpeed;
		ChangeState(State::Down);
	} else {
		velocity_ = push * parameters_.staggerKnockback;
		velocity_.y = 0.0f;
		ChangeState(State::Stagger);
	}
}


int Locomotion::CalculateLandingFrames() const {
	// オーバーヒート落下からの着地だけは別枠。残量は必ず0なので混ぜても意味がない
	if (isOverheatLanding_) {
		return parameters_.overheatLandingFrames;
	}

	// 残量が少ないほど長い。ブーストを吐き切って降りると着地が重くなる
	float rate = std::clamp(boostGauge_ / parameters_.boostMax, 0.0f, 1.0f);
	float frames = Lerp(
		static_cast<float>(parameters_.landingFramesLow),
		static_cast<float>(parameters_.landingFrames),
		rate);
	return static_cast<int>(frames + 0.5f);
}

bool Locomotion::ConsumeBoost(float amount) {
	boostGauge_ -= amount;
	if (boostGauge_ <= 0.0f) {
		boostGauge_ = 0.0f;
		return true;
	}
	return false;
}


void Locomotion::RequestTurnToLock() {
	turnToLockRequested_ = true;
}

void Locomotion::RequestFaceLock() {
	faceLockRequested_ = true;
}

void Locomotion::SetLockYaw(bool hasLock, float yaw) {
	hasLockYaw_ = hasLock;
	lockYaw_ = yaw;
}

void Locomotion::SetExternalVelocity(const Vector3& velocity) {
	// 被弾中や撃破後まで押し切られると、のけぞりが無かったことになる。
	// 技側も被弾で止まるが、こちらでも受け付けないようにしておく
	if (IsActionLocked()) {
		return;
	}

	hasExternalVelocity_ = true;
	externalVelocity_ = velocity;
}

void Locomotion::UpdateFacing(const Vector3& direction) {
	// 向きは進行方向だけで決まる。動いていないフレームは何もしない＝今の向きを保つ。
	// ロック対象のほうへ勝手に回らないので、振り向いた向きがそのまま残る
	if (Length(direction) <= kDirectionEpsilon) {
		return;
	}

	float targetYaw = std::atan2(direction.x, direction.z);
	facingYaw_ = LerpShortAngle(facingYaw_, targetYaw, parameters_.turnRate);
}

const char* Locomotion::GetStateName(State state) {
	switch (state) {
	case State::Ground:    return "Ground";
	case State::Rise:      return "Rise";
	case State::BoostDash: return "BoostDash";
	case State::Step:      return "Step";
	case State::Fall:      return "Fall";
	case State::Landing:   return "Landing";
	case State::Overheat:  return "Overheat";
	case State::Stagger:   return "Stagger";
	case State::Down:      return "Down";
	case State::StandUp:   return "StandUp";
	case State::Defeated:  return "Defeated";
	}
	return "Unknown";
}

void Locomotion::DrawImGui() {
#ifdef _DEBUG
	ImGui::Text("State : %s (%d F)%s", GetStateName(state_), stateFrame_,
		// 落下中も慣性が効き続けるので、そちらでも出す
		((state_ == State::Rise || state_ == State::Fall) && keepInertia_) ? "  [Inertia]" : "");
	if (state_ == State::BoostDash && boostReleaseFrames_ > 0) {
		// 慣性ジャンプの受付が今どれだけ残っているか
		ImGui::Text("        release grace %d / %d F", boostReleaseFrames_, parameters_.boostDashReleaseGraceFrames);
	}
	ImGui::Text("Pos   : %.2f, %.2f, %.2f", position_.x, position_.y, position_.z);
	ImGui::Text("Vel   : %.2f, %.2f, %.2f", velocity_.x, velocity_.y, velocity_.z);

	// ブーストゲージ。オーバーヒートが近いほど赤くする
	float rate = GetBoostRate();
	ImVec4 gaugeColor = (rate <= 0.0f) ? ImVec4(1.0f, 0.2f, 0.2f, 1.0f)
		: (rate < 0.3f) ? ImVec4(1.0f, 0.6f, 0.1f, 1.0f)
		: ImVec4(0.3f, 0.8f, 1.0f, 1.0f);
	ImGui::PushStyleColor(ImGuiCol_PlotHistogram, gaugeColor);
	ImGui::ProgressBar(rate, ImVec2(-1.0f, 0.0f));
	ImGui::PopStyleColor();

	if (ImGui::TreeNode("Parameters")) {
		ImGui::SeparatorText("Boost");
		ImGui::DragFloat("Boost Max", &parameters_.boostMax, 1.0f, 1.0f, 500.0f);
		ImGui::DragInt("Ground Recovery Delay", &parameters_.groundRecoveryDelay, 1, 0, 120);
		ImGui::DragFloat("Rise Cost / F", &parameters_.riseCost, 0.01f, 0.0f, 5.0f);
		ImGui::DragFloat("BD Initial Cost", &parameters_.boostDashInitialCost, 0.1f, 0.0f, 50.0f);
		ImGui::DragFloat("BD Cost / F", &parameters_.boostDashCost, 0.01f, 0.0f, 5.0f);
		ImGui::DragFloat("Step Cost", &parameters_.stepCost, 0.1f, 0.0f, 50.0f);
		ImGui::DragFloat("Step Extend Cost", &parameters_.stepExtendCost, 0.01f, 0.0f, 5.0f);
		ImGui::DragFloat("Action Hover Cost", &parameters_.actionHoverCost, 0.01f, 0.0f, 5.0f);

		ImGui::SeparatorText("Speed");
		ImGui::DragFloat("Walk Speed", &parameters_.walkSpeed, 0.01f, 0.0f, 3.0f);
		ImGui::DragFloat("Rise Speed", &parameters_.riseSpeed, 0.01f, 0.0f, 3.0f);
		ImGui::DragFloat("Rise Move Speed", &parameters_.riseMoveSpeed, 0.01f, 0.0f, 3.0f);
		ImGui::DragFloat("BD Speed", &parameters_.boostDashSpeed, 0.01f, 0.0f, 3.0f);
		ImGui::DragFloat("Step Speed", &parameters_.stepSpeed, 0.01f, 0.0f, 3.0f);

		ImGui::SeparatorText("Fall / Frames");
		ImGui::DragFloat("Gravity", &parameters_.gravity, 0.001f, 0.0f, 0.5f, "%.4f");
		ImGui::DragFloat("Max Fall Speed", &parameters_.maxFallSpeed, 0.01f, 0.0f, 3.0f);
		ImGui::DragInt("Step Frames", &parameters_.stepFrames, 1, 1, 60);
		ImGui::DragInt("Step Max Frames", &parameters_.stepMaxFrames, 1, 1, 90);
		ImGui::DragInt("BD Release Grace", &parameters_.boostDashReleaseGraceFrames, 1, 0, 60);
		// ImGuiのフォントが日本語を持っていないので、表示文字列はASCIIにすること
		ImGui::SetItemTooltip("Frames to keep BD after releasing jump (window for inertia jump re-press)");
		ImGui::DragInt("Landing Frames", &parameters_.landingFrames, 1, 0, 120);
		ImGui::DragInt("Landing Frames Low", &parameters_.landingFramesLow, 1, 1, 90);
		ImGui::DragInt("Overheat Landing Frames", &parameters_.overheatLandingFrames, 1, 0, 240);

		ImGui::SeparatorText("Feel");
		ImGui::SliderFloat("Ground Response", &parameters_.groundFriction, 0.01f, 1.0f);
		ImGui::SliderFloat("Air Response", &parameters_.airFriction, 0.001f, 1.0f);
		ImGui::SliderFloat("Turn Rate", &parameters_.turnRate, 0.01f, 1.0f);
		ImGui::SliderFloat("BD Turn Rate", &parameters_.boostDashTurnRate, 0.0f, 0.5f);
		ImGui::SliderFloat("Inertia Rise Friction", &parameters_.inertiaRiseFriction, 0.0f, 0.2f, "%.4f");
		ImGui::SliderFloat("Inertia Fall Friction", &parameters_.inertiaFallFriction, 0.0f, 0.2f, "%.4f");
		ImGui::SetItemTooltip("Lower = inertia jump glides further after releasing jump");

		ImGui::TreePop();
	}
#endif
}
