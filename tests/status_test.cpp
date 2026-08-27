// 被弾側（ダメージ補正・ダウン値・無敵・同フレーム上限）の検証用ハーネス。
#include "Game/Character/Status.h"
#include <cmath>
#include <cstdio>

static int g_failed = 0;

static void Check(bool ok, const char* what) {
	std::printf("%s  %s\n", ok ? "[ ok ]" : "[FAIL]", what);
	if (!ok) { ++g_failed; }
}

static bool NearlyEqual(float a, float b, float tolerance = 0.001f) {
	return std::fabs(a - b) <= tolerance;
}

static HitInfo MakeHit(float damage, float downValue, HitReaction reaction = HitReaction::Stagger) {
	HitInfo hit;
	hit.damage = damage;
	hit.downValue = downValue;
	hit.reaction = reaction;
	return hit;
}

int main() {
	// --- 1. 初段は補正なし、2段目以降が目減りする ---
	{
		Status status;
		status.Initialize();
		const Status::Parameters& p = status.GetParameters();

		Status::HitResult first = status.ApplyHit(MakeHit(100.0f, 1.0f));
		Check(first.accepted, "1発目は受け付けられる");
		Check(NearlyEqual(first.appliedDamage, 100.0f), "初段は補正がかからない");

		status.Update(); // 同フレーム上限を解除
		Status::HitResult second = status.ApplyHit(MakeHit(100.0f, 1.0f));
		Check(NearlyEqual(second.appliedDamage, 100.0f * (1.0f - p.damageCorrectionStep)),
			"2発目から補正がかかる");
		Check(second.appliedDamage < first.appliedDamage, "コンボが伸びるほど威力が落ちる");
	}

	// --- 2. 同一フレームには規定数しか当たらない ---
	{
		Status status;
		status.Initialize();
		int limit = status.GetParameters().maxHitsPerFrame;

		int accepted = 0;
		for (int i = 0; i < limit + 3; ++i) {
			if (status.ApplyHit(MakeHit(10.0f, 0.1f)).accepted) {
				++accepted;
			}
		}
		Check(accepted == limit, "同一フレームのヒットは上限で頭打ちになる");

		status.Update();
		Check(status.ApplyHit(MakeHit(10.0f, 0.1f)).accepted, "次のフレームなら再び当たる");
	}

	// --- 3. ダウン値が上限に達すると、よろけ指定でも強制ダウンになる ---
	{
		Status status;
		status.Initialize();
		float limit = status.GetParameters().downValueLimit;

		bool sawDown = false;
		int guard = 0;
		while (!sawDown && guard < 1000) {
			Status::HitResult result = status.ApplyHit(MakeHit(1.0f, 1.0f, HitReaction::Stagger));
			if (result.accepted && result.causedDown) {
				sawDown = true;
			}
			status.Update();
			++guard;
		}
		Check(sawDown, "よろけ指定でもダウン値が上限に達すれば強制ダウンする");
		Check(status.GetDownValue() >= limit, "ダウン値が上限を超えている");
	}

	// --- 4. ダウン指定の技は1発で転ばせる ---
	{
		Status status;
		status.Initialize();
		Status::HitResult result = status.ApplyHit(MakeHit(50.0f, 0.5f, HitReaction::Down));
		Check(result.causedDown, "ダウン指定はダウン値に関係なく転ばせる");
	}

	// --- 5. 時間が経つとダウン値と補正が戻る ---
	{
		Status status;
		status.Initialize();
		const Status::Parameters& p = status.GetParameters();

		status.ApplyHit(MakeHit(100.0f, 2.0f));
		Check(status.GetDownValue() > 0.0f, "被弾でダウン値が溜まる");
		Check(status.GetDamageCorrection() < 1.0f, "被弾で補正が下がる");

		for (int i = 0; i < p.downValueKeepFrames + p.downValueRecoverFrames + 2; ++i) {
			status.Update();
		}
		Check(NearlyEqual(status.GetDownValue(), 0.0f), "時間が経つとダウン値が抜ける");
		Check(NearlyEqual(status.GetDamageCorrection(), 1.0f), "時間が経つと補正も戻る");
	}

	// --- 6. 起き上がり無敵の間は当たらない ---
	{
		Status status;
		status.Initialize();
		int invincible = status.GetParameters().invincibleFramesAfterDown;

		status.OnStandUp();
		Check(status.IsInvincible(), "起き上がり直後は無敵");
		Check(!status.ApplyHit(MakeHit(100.0f, 1.0f)).accepted, "無敵中は被弾しない");
		Check(NearlyEqual(status.GetHp(), status.GetParameters().maxHp), "無敵中はHPが減らない");

		for (int i = 0; i < invincible; ++i) {
			status.Update();
		}
		Check(!status.IsInvincible(), "無敵が切れる");
		Check(status.ApplyHit(MakeHit(100.0f, 1.0f)).accepted, "無敵が切れれば当たる");
	}

	// --- 7. 撃破されたらそれ以上当たらない ---
	{
		Status status;
		status.Initialize();

		bool defeated = false;
		int guard = 0;
		while (!defeated && guard < 10000) {
			Status::HitResult result = status.ApplyHit(MakeHit(1000.0f, 0.0f));
			defeated = result.causedDefeat;
			status.Update();
			++guard;
		}
		Check(defeated, "HPを削り切ると撃破になる");
		Check(NearlyEqual(status.GetHp(), 0.0f), "HPは0で止まりマイナスにならない");
		Check(!status.IsHittable(), "撃破後は当たり判定を受け付けない");
		Check(!status.ApplyHit(MakeHit(100.0f, 1.0f)).accepted, "撃破後の追撃は通らない");
	}

	// --- 8. 撃破と同時に必ず転ぶ ---
	{
		Status status;
		status.Initialize();
		status.GetParameters().maxHp = 50.0f;
		status.Initialize();

		Status::HitResult result = status.ApplyHit(MakeHit(100.0f, 0.1f, HitReaction::Stagger));
		Check(result.causedDefeat, "耐久を超えるダメージで撃破される");
		Check(result.causedDown, "撃破時はよろけ指定でも転ぶ");
	}

	// --- 9. 練習の的の指定は出撃で消える ---
	// **プールの枠は使い回されます。** ここが残ると、練習で的にした個体が
	// 次の戦闘で「削れない敵」として出てきます（実際そうなりました）
	{
		Status status;
		status.Initialize();
		status.SetInvulnerable(true);

		Status::HitResult blocked = status.ApplyHit(MakeHit(100.0f, 0.1f));
		Check(blocked.accepted, "的でもヒットそのものは通る（火花とよろけは出る）");
		Check(NearlyEqual(status.GetHp(), status.GetParameters().maxHp), "的はHPが減らない");

		// 出撃のたびに通る道。ここで旗が倒れていないと持ち越します
		status.Initialize();
		Check(!status.IsInvulnerable(), "Initialize で的の指定が消える");

		Status::HitResult after = status.ApplyHit(MakeHit(100.0f, 0.1f));
		Check(after.accepted, "出撃し直した後もヒットは通る");
		Check(status.GetHp() < status.GetParameters().maxHp, "出撃し直したらHPが減る");
	}

	std::printf("\n%s\n", g_failed == 0 ? "すべて通過" : "失敗あり");
	return g_failed;
}
