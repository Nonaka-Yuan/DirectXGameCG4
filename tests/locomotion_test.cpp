// 移動層をゲーム抜きで走らせる検証用ハーネス。
#include "Game/Character/Locomotion.h"
#include "Game/Character/StepClip.h"
#include <cmath>
#include <cstring>
#include <cstdio>

static int g_failed = 0;

static void Check(bool ok, const char* what) {
	std::printf("%s  %s\n", ok ? "[ ok ]" : "[FAIL]", what);
	if (!ok) { ++g_failed; }
}

static bool Near(float a, float b, float tolerance = 0.001f) {
	return std::fabs(a - b) <= tolerance;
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

	// --- 10.5 ダウン中の追撃でダウンがやり直されない（ハメ防止） ---
	{
		// まず、邪魔されずに起き上がるまでのフレーム数を測る
		Locomotion clean;
		clean.Initialize({ 0.0f, 0.0f, 0.0f });
		clean.Update(InputCommand{});
		clean.ApplyHitReaction(HitReaction::Down, { 0.0f, 0.0f, 1.0f }, false);

		int cleanFrames = 0;
		while (!clean.HasJustStoodUp() && cleanFrames < 100000) {
			clean.Update(InputCommand{});
			++cleanFrames;
		}
		Check(clean.HasJustStoodUp(), "（前提）邪魔されなければ起き上がる");

		// 同じことを、毎フレーム追撃を入れながらやる。
		// ダウンを入れ直していたら、浮き直しが続いて永久に起き上がれない
		Locomotion hammered;
		hammered.Initialize({ 0.0f, 0.0f, 0.0f });
		hammered.Update(InputCommand{});
		hammered.ApplyHitReaction(HitReaction::Down, { 0.0f, 0.0f, 1.0f }, false);

		int hammeredFrames = 0;
		while (!hammered.HasJustStoodUp() && hammeredFrames < 100000) {
			hammered.ApplyHitReaction(HitReaction::Down, { 0.0f, 0.0f, 1.0f }, false);
			hammered.Update(InputCommand{});
			++hammeredFrames;
		}
		Check(hammered.HasJustStoodUp(), "撃たれ続けても起き上がれる");
		Check(hammeredFrames == cleanFrames, "追撃してもダウンの長さが変わらない");

		// よろけからのダウンは今までどおり通る（塞いだのはダウン中だけ）
		Locomotion staggered;
		staggered.Initialize({ 0.0f, 0.0f, 0.0f });
		staggered.Update(InputCommand{});
		staggered.ApplyHitReaction(HitReaction::Stagger, { 0.0f, 0.0f, 1.0f }, false);
		staggered.ApplyHitReaction(HitReaction::Down, { 0.0f, 0.0f, 1.0f }, false);
		Check(staggered.GetState() == Locomotion::State::Down, "よろけ中の相手はダウンさせられる");
	}

	// --- 10.6 寝ているあいだは攻撃が通らない ---
	{
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });
		locomotion.Update(InputCommand{});
		locomotion.ApplyHitReaction(HitReaction::Down, { 0.0f, 0.0f, 1.0f }, false);

		// 落ちているあいだは追撃できる窓
		Check(!locomotion.IsDownInvincible(), "浮いているあいだは無敵にならない（ダウン追撃）");

		bool sawAirborneHittable = false;
		int guard = 0;
		while (guard < 100000) {
			locomotion.Update(InputCommand{});
			if (locomotion.GetState() == Locomotion::State::Down && !locomotion.IsDownInvincible()) {
				sawAirborneHittable = true;
			}
			if (locomotion.IsDownInvincible()) {
				break;
			}
			++guard;
		}
		Check(sawAirborneHittable, "落ちているあいだは当たる状態が続く");
		Check(locomotion.IsDownInvincible(), "着地した時点で無敵になる");

		// 起き上がりモーション中もそのまま無敵
		bool invincibleThroughStandUp = true;
		guard = 0;
		while (!locomotion.HasJustStoodUp() && guard < 100000) {
			locomotion.Update(InputCommand{});
			if (!locomotion.HasJustStoodUp() && !locomotion.IsDownInvincible()) {
				invincibleThroughStandUp = false;
			}
			++guard;
		}
		Check(invincibleThroughStandUp, "起き上がりモーション中も無敵のまま");

		// 立ち上がった後は Locomotion 側の無敵は切れる（そこからは Status の無敵に引き継ぐ）
		Check(!locomotion.IsDownInvincible(), "立ち上がったら Locomotion 側の無敵は終わる");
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

	// --- 12.2 ステップの誘導切りは「ステップが続いているあいだ」ずっと ---
	//
	// 踏み出した瞬間だけにすると、ステップ中に撃たれた弾がそのまま追ってきます。
	{
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });
		const Locomotion::Parameters& p = locomotion.GetParameters();

		locomotion.Update(InputCommand{});
		Check(!locomotion.IsBreakingHoming(), "地上で立っているだけでは切らない");

		InputCommand hold;
		hold.stepTrigger = true;
		hold.step = true;
		hold.move = { 1.0f, 0.0f };
		locomotion.Update(hold);
		Check(locomotion.GetState() == Locomotion::State::Step, "（前提）ステップに入る");
		Check(locomotion.IsBreakingHoming(), "踏み出したフレームから切れている");

		// 押し続けて伸ばしたぶんも切れ続けるか
		hold.stepTrigger = false;
		int frames = 1;
		bool brokeEveryFrame = true;
		while (locomotion.GetState() == Locomotion::State::Step && frames < 200) {
			if (!locomotion.IsBreakingHoming()) { brokeEveryFrame = false; }
			locomotion.Update(hold);
			++frames;
		}
		Check(brokeEveryFrame, "ステップの最初から最後まで切れ続ける");
		Check(frames == p.stepMaxFrames + 1, "（前提）押し続けて上限まで伸びている");
		Check(!locomotion.IsBreakingHoming(), "ステップが終わったら切らなくなる");

		// BDでは切らない。飛び回っているだけで当たらなくなると間合いが壊れる
		{
			Locomotion boosting;
			StartBoostDash(boosting);
			Check(boosting.GetState() == Locomotion::State::BoostDash, "（前提）BDに入っている");
			Check(!boosting.IsBreakingHoming(), "BDでは誘導を切らない");
		}

		// 短く離したステップでも、終わるまでは切れている
		{
			Locomotion tap;
			tap.Initialize({ 0.0f, 0.0f, 0.0f });
			InputCommand press;
			press.stepTrigger = true;
			press.move = { 1.0f, 0.0f }; // 押しっぱなしにはしない
			tap.Update(press);

			int guard = 0;
			bool keptBreaking = true;
			while (tap.GetState() == Locomotion::State::Step && guard++ < 200) {
				if (!tap.IsBreakingHoming()) { keptBreaking = false; }
				tap.Update(InputCommand{});
			}
			Check(keptBreaking, "単押しのステップでも終わるまで切れている");
			Check(guard == tap.GetParameters().stepFrames,
				"（前提）押していないので stepFrames で終わっている");
		}
	}

	// --- 12.5 位置を指定した再出撃（ウェーブでプールから出し直す入口） ---
	{
		// 地上機。倒れた場所とは別の座標へ出し直せること
		{
			Locomotion locomotion;
			locomotion.Initialize({ 10.0f, 0.0f, 10.0f });
			locomotion.Update(InputCommand{});

			locomotion.ApplyHitReaction(HitReaction::Down, { 0.0f, 0.0f, 1.0f }, true);
			int guard = 0;
			while (locomotion.GetState() != Locomotion::State::Defeated && guard < 100000) {
				locomotion.Update(InputCommand{});
				++guard;
			}
			Check(locomotion.IsDefeated(), "（前提）撃破されている");

			const MyMath::Vector3 spawn = { -80.0f, 0.0f, 60.0f };
			locomotion.Revive(spawn);

			Check(!locomotion.IsDefeated(), "位置指定の Revive でも撃破が解ける");
			Check(locomotion.GetState() == Locomotion::State::Ground, "指定先の地上に立つ");
			Check(Near(locomotion.GetPosition().x, spawn.x), "指定した位置へ移っている(x)");
			Check(Near(locomotion.GetPosition().z, spawn.z), "指定した位置へ移っている(z)");
			Check(!locomotion.IsActionLocked(), "再出撃後は行動できる");
			Check(Near(MyMath::Length(locomotion.GetVelocity()), 0.0f), "勢いは持ち越さない");
		}

		// 浮遊機体。空中の座標を渡しても浮遊高度に着く（高さは指定を無視する）
		{
			Locomotion locomotion;
			locomotion.GetParameters().groundY = 4.0f; // Mark.09 の floatHeight
			locomotion.Initialize({ 0.0f, 4.0f, 0.0f });
			locomotion.Update(InputCommand{});

			// 撃破せずに呼んでも動く（プールから出すときは必ずこの形になる）
			locomotion.Revive({ 30.0f, 999.0f, -30.0f });

			Check(Near(locomotion.GetPosition().y, 4.0f),
				"高さは指定を無視して浮遊高度になる（空中に置き去りにしない）");
			Check(locomotion.GetState() == Locomotion::State::Ground, "浮遊機体でも Ground 扱い");
		}

		// 引数なしの Revive は今までどおり「その場」
		{
			Locomotion locomotion;
			locomotion.Initialize({ 25.0f, 0.0f, -15.0f });
			locomotion.Update(InputCommand{});
			locomotion.Revive();

			Check(Near(locomotion.GetPosition().x, 25.0f), "引数なしなら位置は動かない(x)");
			Check(Near(locomotion.GetPosition().z, -15.0f), "引数なしなら位置は動かない(z)");
		}

		// 向きも戻ること。位置だけ戻すと、やり直した機体が前回の向きのまま立つ
		{
			Locomotion locomotion;
			locomotion.Initialize({ 0.0f, 0.0f, 0.0f });

			// 右へ歩かせて、正面から離れた向きを作る
			InputCommand walk;
			walk.move = { 1.0f, 0.0f };
			for (int i = 0; i < 120; ++i) {
				locomotion.Update(walk);
			}
			Check(std::fabs(locomotion.GetFacingYaw()) > 0.5f, "（前提）正面から外れた向きになっている");

			locomotion.Revive({ -80.0f, 0.0f, 60.0f });
			Check(Near(locomotion.GetFacingYaw(), 0.0f), "位置指定の Revive で正面に戻る");

			// 出す向きを指定できること（出撃の向きを決めたくなったとき用）
			for (int i = 0; i < 120; ++i) {
				locomotion.Update(walk);
			}
			locomotion.Revive({ 0.0f, 0.0f, 0.0f }, 1.0f);
			Check(Near(locomotion.GetFacingYaw(), 1.0f), "指定した向きで復帰する");

			// その場の復帰は向きを動かさない（位置が変わらないのに振り向かない）
			locomotion.Revive();
			Check(Near(locomotion.GetFacingYaw(), 1.0f), "引数なしなら向きは動かない");
		}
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


	// --- 15. ロックオン中でもBDだけは進行方向を向く ---
	{
		// 初期の向きは +Z。真横（+X）へBDする
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });

		InputCommand command;
		command.jump = true;
		command.jumpTrigger = true;
		command.boostDashTrigger = true;
		command.move = { 1.0f, 0.0f }; // 右へ
		locomotion.Update(command);
		Check(locomotion.GetState() == Locomotion::State::BoostDash, "横入力でBDに入る");

		command.jumpTrigger = false;
		command.boostDashTrigger = false;
		for (int i = 0; i < 30; ++i) {
			locomotion.Update(command);
		}

		// +X 方向のyawは +90度
		float yaw = locomotion.GetFacingYaw();
		Check(std::abs(yaw - 1.5708f) < 0.2f, "BD中は進行方向を向く");
	}

	// --- 16. ステップは相手のほうへ向き直る ---
	{
		// EXVSのステップと同じ。横ステップでも相手を向くので、
		// Step_L / Step_R の横向きモーションが意味を持つ
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });

		// まず右を向かせてから、対象は +Z にいると教える
		InputCommand walk;
		walk.move = { 1.0f, 0.0f };
		for (int i = 0; i < 30; ++i) {
			locomotion.Update(walk);
		}
		Check(std::abs(locomotion.GetFacingYaw() - 1.5708f) < 0.3f, "歩いて右を向いた");

		locomotion.SetLockYaw(true, 0.0f); // 対象は +Z 方向

		InputCommand command;
		command.stepTrigger = true;
		command.move = { 1.0f, 0.0f }; // 右へステップ
		locomotion.Update(command);
		Check(locomotion.GetState() == Locomotion::State::Step, "横入力でステップに入る");

		command.stepTrigger = false;
		for (int i = 0; i < 12; ++i) {
			locomotion.Update(command);
		}
		Check(std::abs(locomotion.GetFacingYaw()) < 0.1f, "ステップ中に相手のほうへ向き直る");
		Check(locomotion.GetPosition().x > 1.0f, "向きとは別に、踏み出した方向へ飛んでいる");

		// ロック方向を渡してあるので、モーションの振り分けもそこを基準にできる
		Check(locomotion.HasLockYaw(), "ロック方向を取り出せる");
		Check(std::abs(locomotion.GetLockYaw()) < 0.001f, "渡した角度がそのまま返る");
	}

	// --- 16.5 ステップのモーションが入力方向と一致する ---
	{
		constexpr float kPi = 3.14159265f;
		auto clipOf = [](float stepYaw, float baseYaw) { return SelectStepClip(stepYaw, baseYaw); };
		auto is = [](const char* actual, const char* expected) { return std::strcmp(actual, expected) == 0; };

		// 相手（＝ステップ中に向く先）が +Z にいる場合
		Check(is(clipOf(0.0f, 0.0f), "Step_F"), "相手側へ踏めば前");
		Check(is(clipOf(kPi, 0.0f), "Step_B"), "相手と反対へ踏めば後ろ");
		Check(is(clipOf(kPi * 0.5f, 0.0f), "Step_R"), "右へ踏めば右");
		Check(is(clipOf(-kPi * 0.5f, 0.0f), "Step_L"), "左へ踏めば左");

		// 基準が回っても、相手から見た前後左右は変わらない
		Check(is(clipOf(kPi * 0.5f, kPi * 0.5f), "Step_F"), "基準が回っても相手側は前");
		Check(is(clipOf(kPi, kPi * 0.5f), "Step_R"), "基準が回っても右は右");

		// 相手に背を向けて逃げている最中の横ステップ。
		// 踏み出す前の向き（背中側 = π）で測ると左右が入れ替わるので、ここが本題
		Check(is(clipOf(kPi * 0.5f, 0.0f), "Step_R"), "背を向けて逃げていても右ステップは右");
		Check(is(clipOf(-kPi * 0.5f, 0.0f), "Step_L"), "背を向けて逃げていても左ステップは左");

		// 角度の折り返しをまたいでも壊れない
		Check(is(clipOf(-kPi * 0.9f, kPi * 0.9f), "Step_F"), "±πをまたいでも前は前");
	}

	// --- 17. 上昇中も水平に流れていれば進行方向を向く ---
	{
		// 初期の向きは +Z。右へ入力しながら上昇する
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });

		InputCommand command;
		command.jump = true;
		command.jumpTrigger = true;
		command.move = { 1.0f, 0.0f }; // 右へ
		locomotion.Update(command);
		Check(locomotion.GetState() == Locomotion::State::Rise, "ジャンプで上昇に入る");

		command.jumpTrigger = false;
		for (int i = 0; i < 40; ++i) {
			locomotion.Update(command);
		}
		Check(std::abs(locomotion.GetFacingYaw() - 1.5708f) < 0.3f,
			"横へ流れながらの上昇は進行方向を向く");
	}

	// --- 18. その場で上昇するだけなら向きを保つ ---
	{
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });

		InputCommand command;
		command.jump = true;
		command.jumpTrigger = true;
		locomotion.Update(command); // 方向入力なし

		command.jumpTrigger = false;
		for (int i = 0; i < 40; ++i) {
			locomotion.Update(command);
		}
		Check(locomotion.GetState() == Locomotion::State::Rise, "上昇が続いている");
		Check(std::abs(locomotion.GetFacingYaw()) < 0.05f, "その場上昇は向きを保つ");
	}

	// --- 19. 慣性ジャンプは入力を切っても勢いの向きを向く ---
	{
		// BDで右へ飛んでからジャンプを押し直す。入力を切っても慣性で流れ続ける
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });

		InputCommand bd;
		bd.jump = true;
		bd.jumpTrigger = true;
		bd.boostDashTrigger = true;
		bd.move = { 1.0f, 0.0f };
		locomotion.Update(bd);

		bd.jumpTrigger = false;
		bd.boostDashTrigger = false;
		for (int i = 0; i < 20; ++i) {
			locomotion.Update(bd);
		}

		InputCommand jump;
		jump.jump = true;
		jump.jumpTrigger = true;
		locomotion.Update(jump); // 方向入力なしで押し直す＝慣性ジャンプ
		Check(locomotion.GetState() == Locomotion::State::Rise, "押し直しで慣性ジャンプに移る");

		jump.jumpTrigger = false;
		for (int i = 0; i < 20; ++i) {
			locomotion.Update(jump);
		}
		Check(std::abs(locomotion.GetFacingYaw() - 1.5708f) < 0.4f,
			"慣性ジャンプは入力を切っても勢いの向きを向く");
	}


	// --- 20. 地上も一定速度以上なら進行方向を向く ---
	{
		// 初期の向きは +Z。右へ歩く
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });

		InputCommand command;
		command.move = { 1.0f, 0.0f };
		for (int i = 0; i < 30; ++i) {
			locomotion.Update(command);
		}
		Check(locomotion.GetState() == Locomotion::State::Ground, "地上のまま");
		Check(std::abs(locomotion.GetFacingYaw() - 1.5708f) < 0.3f, "歩いている間は進行方向を向く");

		// 入力を切っても向きは戻らない。振り向いた向きがそのまま残る
		for (int i = 0; i < 40; ++i) {
			locomotion.Update(InputCommand{});
		}
		Check(std::abs(locomotion.GetFacingYaw() - 1.5708f) < 0.3f, "止まっても向きを保つ（対象へ向き直さない）");
	}


	// --- 21. ステップはボタンを押している間だけ伸びる ---
	{
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });
		const Locomotion::Parameters& p = locomotion.GetParameters();

		InputCommand hold;
		hold.stepTrigger = true;
		hold.step = true;
		hold.move = { 1.0f, 0.0f };
		locomotion.Update(hold);
		Check(locomotion.GetState() == Locomotion::State::Step, "ステップに入る");

		hold.stepTrigger = false;
		int frames = 1;
		while (locomotion.GetState() == Locomotion::State::Step && frames < 200) {
			locomotion.Update(hold);
			++frames;
		}
		Check(frames == p.stepMaxFrames + 1, "押し続けたら stepMaxFrames まで伸びる");

		// 離したら最短で終わる
		Locomotion quick;
		quick.Initialize({ 0.0f, 0.0f, 0.0f });
		InputCommand tap;
		tap.stepTrigger = true;
		tap.move = { 1.0f, 0.0f };
		quick.Update(tap);

		tap.stepTrigger = false;
		int quickFrames = 1;
		while (quick.GetState() == Locomotion::State::Step && quickFrames < 200) {
			quick.Update(tap);
			++quickFrames;
		}
		Check(quickFrames == p.stepFrames + 1, "押していなければ stepFrames で終わる");
		Check(quickFrames < frames, "押し続けたほうが長い");

		// 途中で離したらそこで終わる（最低 stepFrames は保証）
		Locomotion release;
		release.Initialize({ 0.0f, 0.0f, 0.0f });
		InputCommand command;
		command.stepTrigger = true;
		command.step = true;
		command.move = { 1.0f, 0.0f };
		release.Update(command);

		command.stepTrigger = false;
		for (int i = 0; i < p.stepFrames + 3; ++i) {
			release.Update(command);
		}
		Check(release.GetState() == Locomotion::State::Step, "押している間は続いている");
		command.step = false;
		release.Update(command);
		Check(release.GetState() != Locomotion::State::Step, "離した次のフレームで終わる");
	}


	// --- 22. ステップを伸ばすとブーストを食う ---
	{
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });
		const Locomotion::Parameters& p = locomotion.GetParameters();

		InputCommand hold;
		hold.stepTrigger = true;
		hold.step = true;
		hold.move = { 1.0f, 0.0f };
		locomotion.Update(hold);
		hold.stepTrigger = false;

		// 最短ぶんまではステップ1回分の消費だけ
		while (locomotion.GetState() == Locomotion::State::Step
			&& locomotion.GetStateFrame() < p.stepFrames - 1) {
			locomotion.Update(hold);
		}
		float atMinimum = locomotion.GetBoostGauge();
		Check(std::abs(atMinimum - (p.boostMax - p.stepCost)) < 0.5f,
			"最短ぶんの間は stepCost しか減らない");

		// そこから伸ばしたぶんだけ追加で減る
		while (locomotion.GetState() == Locomotion::State::Step) {
			locomotion.Update(hold);
		}
		float afterExtend = locomotion.GetBoostGauge();
		Check(afterExtend < atMinimum, "伸ばしたぶんゲージが減る");

		int extended = p.stepMaxFrames - p.stepFrames;
		Check(std::abs((atMinimum - afterExtend) - extended * p.stepExtendCost) < 1.5f,
			"減った量は伸ばしたフレーム数ぶん");
	}

	// --- 23. ゲージが尽きたら伸ばせずオーバーヒートする ---
	{
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });
		Locomotion::Parameters& p = locomotion.GetParameters();
		// ステップ1回でほぼ空になる設定にして、伸ばそうとしても伸びないことを見る
		p.stepCost = p.boostMax - 1.0f;

		InputCommand hold;
		hold.stepTrigger = true;
		hold.step = true;
		hold.move = { 1.0f, 0.0f };
		locomotion.Update(hold);
		hold.stepTrigger = false;

		int frames = 1;
		while (locomotion.GetState() == Locomotion::State::Step && frames < 200) {
			locomotion.Update(hold);
			++frames;
		}
		Check(frames <= p.stepMaxFrames, "ゲージが尽きたら上限まで伸びない");
		Check(locomotion.GetState() == Locomotion::State::Overheat,
			"ゲージを使い切ったステップはオーバーヒートに落ちる");
	}


	// --- 24. 着地硬直はブースト残量が少ないほど長い ---
	{
		// 満タンに近い状態で着地する（1フレームだけ上昇してすぐ落ちる）
		Locomotion full;
		full.Initialize({ 0.0f, 0.0f, 0.0f });
		const Locomotion::Parameters& p = full.GetParameters();

		InputCommand jump;
		jump.jump = true;
		jump.jumpTrigger = true;
		full.Update(jump);

		int guard = 0;
		while (full.GetState() != Locomotion::State::Landing && guard++ < 1000) {
			full.Update(InputCommand{});
		}
		int fullStun = 0;
		while (full.GetState() == Locomotion::State::Landing && fullStun < 200) {
			full.Update(InputCommand{});
			++fullStun;
		}
		Check(fullStun == p.landingFrames, "満タンで着地すれば最短の硬直");

		// ブーストを吐いてから着地する
		Locomotion drained;
		drained.Initialize({ 0.0f, 0.0f, 0.0f });

		InputCommand rise;
		rise.jump = true;
		rise.jumpTrigger = true;
		drained.Update(rise);
		rise.jumpTrigger = false;

		guard = 0;
		while (drained.GetBoostGauge() > p.boostMax * 0.15f && guard++ < 1000) {
			drained.Update(rise);
		}
		float gaugeAtRelease = drained.GetBoostGauge();
		Check(drained.GetState() == Locomotion::State::Rise, "まだ上昇中（オーバーヒートしていない）");

		guard = 0;
		while (drained.GetState() != Locomotion::State::Landing && guard++ < 2000) {
			drained.Update(InputCommand{});
		}
		Check(drained.GetBoostGauge() < p.boostMax, "硬直中はまだ回復していない");

		int drainedStun = 0;
		while (drained.GetState() == Locomotion::State::Landing && drainedStun < 200) {
			drained.Update(InputCommand{});
			++drainedStun;
		}
		Check(drainedStun > fullStun, "残量が少ないほど硬直が長い");
		Check(drainedStun <= p.landingFramesLow, "空に近くても landingFramesLow は超えない");

		// 硬直が明けたら全快する
		Check(drained.GetState() == Locomotion::State::Ground, "硬直が明けて地上に戻った");
		Check(drained.GetBoostGauge() == p.boostMax, "硬直が明けたらブーストが全快する");
		Check(gaugeAtRelease < p.boostMax, "（前提）着地前は減っていた");
	}


	// --- 25. ステップ直後はブーストが戻らない（ステップ→BDがタダにならない） ---
	{
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });
		const Locomotion::Parameters& p = locomotion.GetParameters();

		InputCommand step;
		step.stepTrigger = true;
		step.move = { 1.0f, 0.0f };
		locomotion.Update(step);
		step.stepTrigger = false;

		int guard = 0;
		while (locomotion.GetState() == Locomotion::State::Step && guard++ < 100) {
			locomotion.Update(step);
		}
		Check(locomotion.GetState() == Locomotion::State::Ground, "ステップが終わって地上に戻る");

		float afterStep = locomotion.GetBoostGauge();
		Check(afterStep < p.boostMax, "ステップ直後はまだ全快していない");

		// 待ちの間は戻らない
		for (int i = 0; i < p.groundRecoveryDelay - 2; ++i) {
			locomotion.Update(InputCommand{});
		}
		Check(locomotion.GetBoostGauge() == afterStep, "待っている間は回復しない");

		// 待ちを過ぎたら戻る
		for (int i = 0; i < 4; ++i) {
			locomotion.Update(InputCommand{});
		}
		Check(locomotion.GetBoostGauge() == p.boostMax, "待ちを過ぎたら全快する");
	}

	// --- 26. ステップからBDへ繋ぐとゲージを食う ---
	{
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });
		const Locomotion::Parameters& p = locomotion.GetParameters();

		InputCommand step;
		step.stepTrigger = true;
		step.move = { 1.0f, 0.0f };
		locomotion.Update(step);
		step.stepTrigger = false;

		int guard = 0;
		while (locomotion.GetState() == Locomotion::State::Step && guard++ < 100) {
			locomotion.Update(step);
		}
		float afterStep = locomotion.GetBoostGauge();

		// 地上に戻った直後にBD
		InputCommand bd;
		bd.jump = true;
		bd.jumpTrigger = true;
		bd.boostDashTrigger = true;
		bd.move = { 1.0f, 0.0f };
		locomotion.Update(bd);
		Check(locomotion.GetState() == Locomotion::State::BoostDash, "ステップからBDへ繋がる");
		Check(locomotion.GetBoostGauge() < afterStep, "ステップ後のBDはゲージを食う");
		Check(locomotion.GetBoostGauge() < p.boostMax - p.stepCost, "ステップ分の消費も残っている");
	}


	// --- 27. ステップはBDでキャンセルできる ---
	{
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });
		const Locomotion::Parameters& p = locomotion.GetParameters();

		InputCommand step;
		step.stepTrigger = true;
		step.move = { 1.0f, 0.0f };
		locomotion.Update(step);
		Check(locomotion.GetState() == Locomotion::State::Step, "ステップに入る");

		// 数フレーム進めてから、ステップの途中でBDを入れる
		step.stepTrigger = false;
		for (int i = 0; i < 4; ++i) {
			locomotion.Update(step);
		}
		float beforeCancel = locomotion.GetBoostGauge();

		InputCommand bd;
		bd.jump = true;
		bd.jumpTrigger = true;
		bd.boostDashTrigger = true;
		bd.move = { 0.0f, 1.0f }; // 別方向へBD
		locomotion.Update(bd);

		Check(locomotion.GetState() == Locomotion::State::BoostDash,
			"ステップの途中でBDへキャンセルできる");
		Check(std::abs((beforeCancel - locomotion.GetBoostGauge()) - p.boostDashInitialCost) < 0.5f,
			"キャンセルしてもBD初動ぶんはちゃんと引かれる");
		// 速度がBDのものに切り替わるのは次のフレーム（通常のBD開始と同じ）
		bd.jumpTrigger = false;
		bd.boostDashTrigger = false;
		locomotion.Update(bd);
		Check(locomotion.GetVelocity().z > 0.0f, "入力した方向へ飛び直している");
	}

	// --- 28. 方向入力が無ければステップはBDにならない ---
	{
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });

		InputCommand step;
		step.stepTrigger = true;
		step.move = { 1.0f, 0.0f };
		locomotion.Update(step);

		step.stepTrigger = false;
		for (int i = 0; i < 4; ++i) {
			locomotion.Update(step);
		}

		InputCommand bd;
		bd.jump = true;
		bd.jumpTrigger = true;
		bd.boostDashTrigger = true; // 方向入力なし
		locomotion.Update(bd);
		Check(locomotion.GetState() == Locomotion::State::Step, "方向が無ければステップのまま");
	}


	// --- 29. 振り向き撃ち: ロック方向を向いて水平の勢いが消える ---
	{
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });

		// まず右へ走って、右を向いた状態を作る
		InputCommand walk;
		walk.move = { 1.0f, 0.0f };
		for (int i = 0; i < 30; ++i) {
			locomotion.Update(walk);
		}
		Check(std::abs(locomotion.GetFacingYaw() - 1.5708f) < 0.3f, "右を向いて走っている");
		Check(std::abs(locomotion.GetVelocity().x) > 0.1f, "右へ動いている");

		// 対象は +Z。振り向き撃ちを要求する
		locomotion.SetLockYaw(true, 0.0f);
		locomotion.RequestTurnToLock();
		locomotion.Update(walk);
		Check(std::abs(locomotion.GetVelocity().x) < 0.001f, "水平の勢いが消える");

		// 要求を出し続けているあいだに向き直る
		for (int i = 0; i < 20; ++i) {
			locomotion.RequestTurnToLock();
			locomotion.Update(walk);
		}
		Check(std::abs(locomotion.GetFacingYaw()) < 0.1f, "ロック方向を向く");
		Check(MyMath::Length(locomotion.GetPosition() - MyMath::Vector3{ locomotion.GetPosition().x, 0.0f, 0.0f }) < 0.001f,
			"止まったまま向きだけ変わる");

		// 要求をやめれば、また進行方向を向いて動き出す
		for (int i = 0; i < 30; ++i) {
			locomotion.Update(walk);
		}
		Check(std::abs(locomotion.GetFacingYaw() - 1.5708f) < 0.3f, "要求をやめれば元通り動ける");
	}

	// --- 30. ロック方向を渡していなければ振り向かない ---
	{
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });

		InputCommand walk;
		walk.move = { 1.0f, 0.0f };
		for (int i = 0; i < 30; ++i) {
			locomotion.Update(walk);
		}
		float before = locomotion.GetFacingYaw();

		locomotion.RequestTurnToLock(); // SetLockYaw していない
		locomotion.Update(walk);
		Check(std::abs(locomotion.GetFacingYaw() - before) < 0.2f, "ロックが無ければ何も起きない");
		Check(std::abs(locomotion.GetVelocity().x) > 0.1f, "勢いも殺されない");
	}


	// --- 31. 技に浮かされているあいだは落ちず、ブーストを食う ---
	{
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });
		const Locomotion::Parameters& p = locomotion.GetParameters();

		// 空中まで上がる
		InputCommand rise;
		rise.jump = true;
		rise.jumpTrigger = true;
		locomotion.Update(rise);
		rise.jumpTrigger = false;
		for (int i = 0; i < 30; ++i) {
			locomotion.Update(rise);
		}
		float height = locomotion.GetPosition().y;
		float gauge = locomotion.GetBoostGauge();
		Check(height > 1.0f, "浮いている");

		// 技が「その場で保持」を指示し続ける（格闘の斬りかかり中と同じ状態）
		for (int i = 0; i < 30; ++i) {
			locomotion.SetExternalVelocity({ 0.0f, 0.0f, 0.0f });
			locomotion.Update(InputCommand{});
		}
		Check(std::abs(locomotion.GetPosition().y - height) < 0.001f, "浮かされている間は落ちない");
		Check(locomotion.GetState() != Locomotion::State::Landing, "着地硬直に入らない");
		Check(std::abs((gauge - locomotion.GetBoostGauge()) - 30.0f * p.actionHoverCost) < 1.0f,
			"浮いているフレームぶんブーストを食う");
	}

	// --- 32. 浮かされたままゲージが尽きたらオーバーヒートする ---
	{
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });

		InputCommand rise;
		rise.jump = true;
		rise.jumpTrigger = true;
		locomotion.Update(rise);
		rise.jumpTrigger = false;
		for (int i = 0; i < 30; ++i) {
			locomotion.Update(rise);
		}

		int guard = 0;
		while (locomotion.GetState() != Locomotion::State::Overheat && guard++ < 2000) {
			locomotion.SetExternalVelocity({ 0.0f, 0.0f, 0.0f });
			locomotion.Update(InputCommand{});
		}
		Check(locomotion.GetState() == Locomotion::State::Overheat,
			"浮かし続けるといつかはオーバーヒートする");

		// オーバーヒート中は指示を受け付けないので、そのまま落ちる
		float before = locomotion.GetPosition().y;
		locomotion.SetExternalVelocity({ 0.0f, 0.0f, 0.0f });
		locomotion.Update(InputCommand{});
		Check(locomotion.GetPosition().y < before, "オーバーヒート後は指示を無視して落ちる");
	}

	// --- 33. 地上で振っているぶんにはゲージを取らない ---
	{
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });
		float gauge = locomotion.GetBoostGauge();

		for (int i = 0; i < 30; ++i) {
			locomotion.SetExternalVelocity({ 0.0f, 0.0f, 0.0f });
			locomotion.Update(InputCommand{});
		}
		Check(locomotion.GetBoostGauge() == gauge, "地上では浮かしの消費が発生しない");
	}

	// --- 33.5 RequestFaceLock は向きだけ変えて勢いを残す ---
	// 上半身を捻れないリグが「撃ちながら横へ流れる」ために使う
	{
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });

		// まず右へ走って、右を向いた状態を作る
		InputCommand walk;
		walk.move = { 1.0f, 0.0f };
		for (int i = 0; i < 30; ++i) {
			locomotion.Update(walk);
		}
		Check(std::abs(locomotion.GetFacingYaw() - 1.5708f) < 0.3f, "（前提）右を向いて走っている");
		float speedBefore = locomotion.GetVelocity().x;
		Check(std::abs(speedBefore) > 0.1f, "（前提）右へ動いている");

		// 対象は +Z。向きだけ要求する
		locomotion.SetLockYaw(true, 0.0f);
		locomotion.RequestFaceLock();
		locomotion.Update(walk);
		Check(std::abs(locomotion.GetVelocity().x) > 0.1f, "勢いは殺されない（撃ちながら流れる）");

		// 要求を出し続けているあいだに向き直る
		for (int i = 0; i < 20; ++i) {
			locomotion.RequestFaceLock();
			locomotion.Update(walk);
		}
		Check(std::abs(locomotion.GetFacingYaw()) < 0.1f, "ロック方向を向く");
		Check(std::abs(locomotion.GetVelocity().x) > 0.1f, "向いても右へ流れ続けている");
	}

	// --- 33.6 要求をやめれば進行方向の向きに戻る ---
	{
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });
		locomotion.SetLockYaw(true, 0.0f);

		InputCommand walk;
		walk.move = { 1.0f, 0.0f };

		// 右へ動きながら +Z を向かせる
		for (int i = 0; i < 40; ++i) {
			locomotion.RequestFaceLock();
			locomotion.Update(walk);
		}
		Check(std::abs(locomotion.GetFacingYaw()) < 0.1f, "（前提）ロック方向を向いている");

		// 要求をやめると進行方向（右）へ戻る
		for (int i = 0; i < 30; ++i) {
			locomotion.Update(walk);
		}
		Check(std::abs(locomotion.GetFacingYaw() - 1.5708f) < 0.3f, "要求をやめれば進行方向を向き直す");
	}

	// --- 33.7 ロック方向を渡していなければ何も起きない ---
	{
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });

		InputCommand walk;
		walk.move = { 1.0f, 0.0f };
		for (int i = 0; i < 40; ++i) {
			locomotion.RequestFaceLock(); // SetLockYaw していない
			locomotion.Update(walk);
		}
		Check(std::abs(locomotion.GetFacingYaw() - 1.5708f) < 0.3f, "ロックが無ければ進行方向のまま");
	}

	// --- 33.8 振り向き撃ちのほうが強い（勢いを殺す側が優先） ---
	{
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });
		locomotion.SetLockYaw(true, 0.0f);

		InputCommand walk;
		walk.move = { 1.0f, 0.0f };
		for (int i = 0; i < 30; ++i) {
			locomotion.Update(walk);
		}
		Check(std::abs(locomotion.GetVelocity().x) > 0.1f, "（前提）右へ動いている");

		// 同じフレームに両方要求する
		locomotion.RequestFaceLock();
		locomotion.RequestTurnToLock();
		locomotion.Update(walk);
		Check(std::abs(locomotion.GetVelocity().x) < 0.001f, "両方要求されたら勢いを殺す側が勝つ");
	}

	// --- 34. SlideVelocity は面にめり込む向きの速度だけを消す ---
	// フィールド制限で壁に押し付けられたときに、外を向いたまま横滑りしないようにするための処理
	{
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });

		// +X 方向へBDして水平の速度を作る
		InputCommand dash;
		dash.move = { 1.0f, 0.0f };
		dash.jump = true;
		dash.jumpTrigger = true;
		locomotion.Update(dash);
		dash.jumpTrigger = false;
		locomotion.Update(dash);
		locomotion.Update(dash);

		Check(locomotion.GetVelocity().x > 0.0f, "（前提）+X へ動いている");
		float speedZ = locomotion.GetVelocity().z;

		// 内向き法線 -X（＝+X 側に制限がある）を渡す
		locomotion.SlideVelocity({ -1.0f, 0.0f, 0.0f });
		Check(std::fabs(locomotion.GetVelocity().x) < 0.0001f, "面へ向かう成分が消える");
		Check(std::fabs(locomotion.GetVelocity().z - speedZ) < 0.0001f, "面に沿う成分は残る（滑る）");
	}

	// --- 35. 面から離れる向きの速度は削らない ---
	{
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });

		InputCommand dash;
		dash.move = { 1.0f, 0.0f };
		dash.jump = true;
		dash.jumpTrigger = true;
		locomotion.Update(dash);
		dash.jumpTrigger = false;
		locomotion.Update(dash);

		float before = locomotion.GetVelocity().x;
		// 内向き法線 +X（＝-X 側に制限がある）。+X へ動くのは離れる向きなので触らない
		locomotion.SlideVelocity({ 1.0f, 0.0f, 0.0f });
		Check(std::fabs(locomotion.GetVelocity().x - before) < 0.0001f,
			"制限から離れる向きの速度はそのまま（脱出できる）");
	}

	// --- 36. ゼロベクトルを渡しても壊れない ---
	// 制限に触れていないフレームは法線がゼロで返ってくる
	{
		Locomotion locomotion;
		locomotion.Initialize({ 0.0f, 0.0f, 0.0f });

		InputCommand dash;
		dash.move = { 1.0f, 0.0f };
		dash.jump = true;
		dash.jumpTrigger = true;
		locomotion.Update(dash);
		dash.jumpTrigger = false;
		locomotion.Update(dash);

		float before = locomotion.GetVelocity().x;
		locomotion.SlideVelocity({ 0.0f, 0.0f, 0.0f });
		Check(locomotion.GetVelocity().x == before, "ゼロ法線は無視される（0除算しない）");
	}

	std::printf("\n%s\n", g_failed == 0 ? "すべて通過" : "失敗あり");
	return g_failed;
}
