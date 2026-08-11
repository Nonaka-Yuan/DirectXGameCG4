// 移動層をゲーム抜きで走らせる検証用ハーネス。
#include "Game/Character/Locomotion.h"
#include <cmath>
#include <cstdio>

static int g_failed = 0;

static void Check(bool ok, const char* what) {
	std::printf("%s  %s\n", ok ? "[ ok ]" : "[FAIL]", what);
	if (!ok) { ++g_failed; }
}

/// 前方入力つきのコマンドを作る
static InputCommand MakeCommand(bool jumpHeld, bool jumpTrigger, bool boostDash, bool hasMove) {
	InputCommand command;
	command.jump = jumpHeld;
	command.jumpTrigger = jumpTrigger;
	command.boostDashTrigger = boostDash;
	if (hasMove) {
		command.move = { 0.0f, 1.0f }; // 前へ
	}
	return command;
}

/// 地上からBDに入った状態のLocomotionを作る
static void StartBoostDash(Locomotion& locomotion) {
	locomotion.Initialize({ 0.0f, 0.0f, 0.0f });
	locomotion.Update(MakeCommand(true, true, true, true));
}

int main() {
	// --- 1. 方向入力つきの2度押しでBDに入る ---
	{
		Locomotion locomotion;
		StartBoostDash(locomotion);
		Check(locomotion.GetState() == Locomotion::State::BoostDash, "方向入力つきの2度押しでBDに入る");
		Check(locomotion.GetBoostGauge() < locomotion.GetParameters().boostMax, "BD初動でゲージが減る");
	}

	// --- 2. ジャンプを離しても方向入力があるうちはBDが続く ---
	{
		Locomotion locomotion;
		StartBoostDash(locomotion);

		const int grace = locomotion.GetParameters().boostDashReleaseGraceFrames;
		// 猶予をはるかに超える時間、ジャンプを離したまま方向だけ入れ続ける
		for (int i = 0; i < grace * 5; ++i) {
			locomotion.Update(MakeCommand(false, false, false, true));
		}
		Check(locomotion.GetState() == Locomotion::State::BoostDash,
			"ジャンプを離しても方向入力があるうちはBDが続く");

		float speed = MyMath::Length(locomotion.GetVelocity());
		Check(speed > locomotion.GetParameters().boostDashSpeed * 0.9f, "BD速度が保たれている");
	}

	// --- 3. 方向入力も切ると猶予ぶん遅れて落下に移る ---
	{
		Locomotion locomotion;
		StartBoostDash(locomotion);

		// 一度ジャンプだけ離しておく（ここではまだ落ちない）
		for (int i = 0; i < 5; ++i) {
			locomotion.Update(MakeCommand(false, false, false, true));
		}
		Check(locomotion.GetState() == Locomotion::State::BoostDash, "方向入力があるうちは維持");

		const int grace = locomotion.GetParameters().boostDashReleaseGraceFrames;

		// 入力を完全に切る。猶予のあいだはまだBD
		for (int i = 0; i < grace; ++i) {
			locomotion.Update(MakeCommand(false, false, false, false));
		}
		Check(locomotion.GetState() == Locomotion::State::BoostDash, "入力を切っても猶予中はBDのまま");

		locomotion.Update(MakeCommand(false, false, false, false));
		Check(locomotion.GetState() == Locomotion::State::Fall, "猶予を過ぎると落下に移る");
	}

	// --- 4. BD中にジャンプを押し直すと慣性ジャンプ ---
	{
		Locomotion locomotion;
		StartBoostDash(locomotion);

		// ジャンプを離して方向だけで飛び続けた後に押し直す
		for (int i = 0; i < 10; ++i) {
			locomotion.Update(MakeCommand(false, false, false, true));
		}
		MyMath::Vector3 before = locomotion.GetVelocity();

		locomotion.Update(MakeCommand(true, true, false, true));
		Check(locomotion.GetState() == Locomotion::State::Rise, "BD中の押し直しで上昇に移る");
		Check(locomotion.GetVelocity().y > 0.0f, "上向きの速度が出ている");

		float horizontalBefore = std::sqrt(before.x * before.x + before.z * before.z);
		MyMath::Vector3 after = locomotion.GetVelocity();
		float horizontalAfter = std::sqrt(after.x * after.x + after.z * after.z);
		Check(horizontalAfter > horizontalBefore * 0.9f, "水平の勢いが引き継がれている（慣性ジャンプ）");
	}

	// --- 5. BD中の2度押しでBDを出し直せる ---
	{
		Locomotion locomotion;
		StartBoostDash(locomotion);
		for (int i = 0; i < 10; ++i) {
			locomotion.Update(MakeCommand(false, false, false, true));
		}
		float gaugeBefore = locomotion.GetBoostGauge();

		// 別方向へBDを出し直す
		InputCommand redirect;
		redirect.boostDashTrigger = true;
		redirect.move = { 1.0f, 0.0f }; // 右へ
		locomotion.Update(redirect);

		Check(locomotion.GetState() == Locomotion::State::BoostDash,
			"BD中の2度押しでジャンプにならずBDのまま");
		Check(locomotion.GetBoostGauge() < gaugeBefore - 1.0f,
			"BDの初動コストが改めて引かれている（出し直せている）");

		// 出し直したフレームは進行方向を決めるだけで、速度に乗るのは次のフレームから
		InputCommand keepRight;
		keepRight.move = { 1.0f, 0.0f };
		locomotion.Update(keepRight);
		Check(locomotion.GetVelocity().x > 0.0f, "新しい入力方向へ向き直っている");
	}

	// --- 6. BD要求はジャンプ要求より先に判定される ---
	{
		Locomotion locomotion;
		StartBoostDash(locomotion);
		for (int i = 0; i < 10; ++i) {
			locomotion.Update(MakeCommand(false, false, false, true));
		}

		// 同じフレームに両方来た場合、BDが勝たないと2度押しが慣性ジャンプに化ける
		InputCommand both;
		both.boostDashTrigger = true;
		both.jumpTrigger = true;
		both.jump = true;
		both.move = { 1.0f, 0.0f };
		locomotion.Update(both);

		Check(locomotion.GetState() == Locomotion::State::BoostDash,
			"BD要求とジャンプ要求が同時でもBDが優先される");
	}

	// --- 7. 方向入力を入れ続けると最後はオーバーヒートする ---
	{
		Locomotion locomotion;
		StartBoostDash(locomotion);

		int guard = 0;
		while (locomotion.GetState() == Locomotion::State::BoostDash && guard < 100000) {
			locomotion.Update(MakeCommand(false, false, false, true));
			++guard;
		}
		Check(locomotion.GetState() == Locomotion::State::Overheat,
			"入力を入れ続けてもゲージ切れでオーバーヒートする（無限には飛べない）");
	}

	// --- 8. よろけは短い硬直だけで、転ばずに戻る ---
	{
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });
		locomotion.Update(InputCommand{});

		locomotion.ApplyHitReaction(HitReaction::Stagger, { 0.0f, 0.0f, 1.0f }, false);
		Check(locomotion.GetState() == Locomotion::State::Stagger, "よろけ状態に入る");
		Check(locomotion.IsActionLocked(), "よろけ中は行動不能（技も中断される）");

		const int staggerFrames = locomotion.GetParameters().staggerFrames;
		for (int i = 0; i < staggerFrames; ++i) {
			locomotion.Update(InputCommand{});
		}
		Check(locomotion.GetState() == Locomotion::State::Ground, "よろけが明けると地上に戻る");
		Check(!locomotion.IsActionLocked(), "明ければ行動できる");
	}

	// --- 9. よろけ中は入力を受け付けない ---
	{
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });
		locomotion.Update(InputCommand{});
		locomotion.ApplyHitReaction(HitReaction::Stagger, { 0.0f, 0.0f, 1.0f }, false);

		// よろけ中にBDを要求しても通らない
		for (int i = 0; i < 5; ++i) {
			locomotion.Update(MakeCommand(true, true, true, true));
		}
		Check(locomotion.GetState() == Locomotion::State::Stagger, "よろけ中はBDに割り込めない");
	}

	// --- 10. ダウンは浮いて落ちて、寝てから起き上がる ---
	{
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });
		locomotion.Update(InputCommand{});

		locomotion.ApplyHitReaction(HitReaction::Down, { 0.0f, 0.0f, 1.0f }, false);
		Check(locomotion.GetState() == Locomotion::State::Down, "ダウン状態に入る");
		Check(locomotion.GetVelocity().y > 0.0f, "一度浮き上がる");

		bool sawStandUp = false;
		bool sawJustStoodUp = false;
		int guard = 0;
		while (guard < 100000) {
			locomotion.Update(InputCommand{});
			if (locomotion.GetState() == Locomotion::State::StandUp) {
				sawStandUp = true;
			}
			if (locomotion.HasJustStoodUp()) {
				sawJustStoodUp = true;
				break;
			}
			++guard;
		}
		Check(sawStandUp, "着地して寝たあと起き上がりに移る");
		Check(sawJustStoodUp, "起き上がり完了のフレームが1度だけ立つ");
		Check(locomotion.GetState() == Locomotion::State::Ground, "起き上がると地上に戻る");

		locomotion.Update(InputCommand{});
		Check(!locomotion.HasJustStoodUp(), "起き上がり完了フラグは翌フレームに落ちる");
	}

	// --- 11. 撃破されると起き上がらない ---
	{
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });
		locomotion.Update(InputCommand{});

		locomotion.ApplyHitReaction(HitReaction::Down, { 0.0f, 0.0f, 1.0f }, true);

		int guard = 0;
		while (locomotion.GetState() != Locomotion::State::Defeated && guard < 100000) {
			locomotion.Update(InputCommand{});
			++guard;
		}
		Check(locomotion.GetState() == Locomotion::State::Defeated, "撃破されたら倒れたまま残る");

		// そのまま放置しても起き上がらない
		for (int i = 0; i < 600; ++i) {
			locomotion.Update(MakeCommand(true, true, true, true));
		}
		Check(locomotion.GetState() == Locomotion::State::Defeated, "撃破後は入力しても動かない");
		Check(locomotion.IsActionLocked(), "撃破後は行動不能のまま");
	}

	// --- 12. 撃破からは Revive でしか戻れない ---
	{
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });
		locomotion.Update(InputCommand{});

		locomotion.ApplyHitReaction(HitReaction::Down, { 0.0f, 0.0f, 1.0f }, true);
		int guard = 0;
		while (locomotion.GetState() != Locomotion::State::Defeated && guard < 100000) {
			locomotion.Update(InputCommand{});
			++guard;
		}
		Check(locomotion.GetState() == Locomotion::State::Defeated, "撃破されている");
		Check(locomotion.IsActionLocked(), "撃破中は行動不能");

		locomotion.Revive();
		Check(locomotion.GetState() == Locomotion::State::Ground, "Reviveで地上に戻る");
		Check(!locomotion.IsActionLocked(), "Revive後は行動できる");
		Check(!locomotion.IsDefeated(), "撃破フラグが下りている");

		// 実際に動けること
		for (int i = 0; i < 10; ++i) {
			locomotion.Update(MakeCommand(false, false, false, true));
		}
		Check(MyMath::Length(locomotion.GetVelocity()) > 0.0f, "Revive後は入力で動き出す");

		// もう一度ダウンさせられること（フラグが残っていないか）
		locomotion.ApplyHitReaction(HitReaction::Down, { 0.0f, 0.0f, 1.0f }, false);
		Check(locomotion.GetState() == Locomotion::State::Down, "Revive後も普通に被弾できる");

		guard = 0;
		bool stoodUp = false;
		while (guard < 100000) {
			locomotion.Update(InputCommand{});
			if (locomotion.HasJustStoodUp()) { stoodUp = true; break; }
			++guard;
		}
		Check(stoodUp, "撃破ではないダウンなら起き上がる（撃破フラグが残っていない）");
	}

	// --- 13. 慣性ジャンプは落下に移っても勢いが残る ---
	{
		// 「BD → 押し直して慣性ジャンプ → 離して落下」を同じ手順で再現し、
		// 落下側の減衰率だけを変えて着地までの飛距離を比べる。
		// fallFriction に airFriction と同じ値を入れれば、修正前の挙動になる
		auto MeasureGlide = [](float fallFriction) {
			Locomotion locomotion;
			locomotion.GetParameters().inertiaFallFriction = fallFriction;

			StartBoostDash(locomotion);
			for (int i = 0; i < 10; ++i) {
				locomotion.Update(MakeCommand(false, false, false, true));
			}

			// 押し直して慣性ジャンプ、少し上昇してから離す
			locomotion.Update(MakeCommand(true, true, false, true));
			for (int i = 0; i < 15; ++i) {
				locomotion.Update(MakeCommand(true, false, false, true));
			}

			MyMath::Vector3 start = locomotion.GetPosition();

			// 入力を切って落下に任せ、着地するまで回す
			int guard = 0;
			while (!locomotion.IsGrounded() && guard < 100000) {
				locomotion.Update(InputCommand{});
				++guard;
			}

			MyMath::Vector3 delta = locomotion.GetPosition() - start;
			delta.y = 0.0f;
			return MyMath::Length(delta);
			};

		Locomotion reference;
		const float oldFriction = reference.GetParameters().airFriction;
		const float newFriction = reference.GetParameters().inertiaFallFriction;

		float before = MeasureGlide(oldFriction);
		float after = MeasureGlide(newFriction);
		std::printf("       glide after inertia jump: %.1f -> %.1f  (friction %.3f -> %.3f)\n",
			before, after, oldFriction, newFriction);

		Check(after > before, "落下中の減衰を緩めると慣性ジャンプの飛距離が伸びる");
		Check(after > before * 1.1f, "体感できる程度に伸びている");
	}

	// --- 14. 着地とステップで慣性が切れる ---
	{
		Locomotion locomotion;
		StartBoostDash(locomotion);
		for (int i = 0; i < 5; ++i) {
			locomotion.Update(MakeCommand(false, false, false, true));
		}
		locomotion.Update(MakeCommand(true, true, false, true)); // 慣性ジャンプ

		// 着地するまで放置
		int guard = 0;
		while (!locomotion.IsGrounded() && guard < 100000) {
			locomotion.Update(InputCommand{});
			++guard;
		}

		// 着地したので、ここから地上ジャンプしても慣性は乗らないはず。
		// 慣性が残っていると、無入力で落ちるだけなのに水平に流れ続ける
		while (locomotion.GetState() != Locomotion::State::Ground && guard < 100000) {
			locomotion.Update(InputCommand{});
			++guard;
		}
		locomotion.Update(MakeCommand(true, true, false, false)); // その場でジャンプ

		MyMath::Vector3 start = locomotion.GetPosition();
		for (int i = 0; i < 60; ++i) {
			locomotion.Update(InputCommand{});
		}
		MyMath::Vector3 delta = locomotion.GetPosition() - start;
		delta.y = 0.0f;
		Check(MyMath::Length(delta) < 1.0f, "着地後の通常ジャンプに慣性が持ち越されない");
	}

	std::printf("\n%s\n", g_failed == 0 ? "すべて通過" : "失敗あり");
	return g_failed;
}
