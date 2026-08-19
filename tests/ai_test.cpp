// AIDirector（トークン制）と AIController（距離帯抽選）の検証用ハーネス。
// どちらも描画にも Character にも依存しないのでゲーム抜きで回せる。
#include "Game/AI/AIController.h"
#include <cstdio>
#include <map>
#include <string>

static int g_failed = 0;

static void Check(bool ok, const char* what) {
	std::printf("%s  %s\n", ok ? "[ ok ]" : "[FAIL]", what);
	if (!ok) { ++g_failed; }
}

static AISituation MakeSituation(float distance) {
	AISituation situation;
	situation.hasTarget = true;
	situation.selfPosition = { 0.0f, 0.0f, 0.0f };
	situation.targetPosition = { 0.0f, 0.0f, distance };
	situation.boostRate = 1.0f;
	return situation;
}

/// AI を n フレーム回して、選ばれた行動の回数を数える
static std::map<std::string, int> RunAndCount(AIController& ai, const AISituation& situation, int frames) {
	std::map<std::string, int> counts;
	for (int i = 0; i < frames; ++i) {
		ai.SetSituation(situation);
		ai.Update();
		counts[ai.GetActionName()]++;
	}
	return counts;
}

int main() {
	// ================= AIDirector =================
	{
		AIDirector director;
		director.Initialize();
		director.GetParameters().rangedTokens = 2;
		director.GetParameters().meleeTokens = 1;

		int a = 1, b = 2, c = 3, d = 4;

		Check(director.RequestToken(&a, AIDirector::AttackType::Ranged), "1体目は射撃権を取れる");
		Check(director.RequestToken(&b, AIDirector::AttackType::Ranged), "2体目も取れる");
		Check(!director.RequestToken(&c, AIDirector::AttackType::Ranged), "3体目は上限で弾かれる");
		Check(director.GetUsedTokens(AIDirector::AttackType::Ranged) == 2, "使用中は上限ぴったり");

		// 格闘枠は別勘定
		Check(director.RequestToken(&d, AIDirector::AttackType::Melee), "射撃が埋まっていても格闘枠は取れる");

		director.ReleaseToken(&a);
		Check(director.RequestToken(&c, AIDirector::AttackType::Ranged), "返却されれば次が取れる");
		Check(!director.HasToken(&a), "返した側は持っていない");

		// 二重取得にならない
		int usedBefore = director.GetUsedTokens(AIDirector::AttackType::Ranged);
		director.RequestToken(&b, AIDirector::AttackType::Ranged);
		Check(director.GetUsedTokens(AIDirector::AttackType::Ranged) == usedBefore,
			"同じ相手が再要求しても増えない");
	}

	// --- 掴みっぱなしは時間で回収される ---
	{
		AIDirector director;
		director.Initialize();
		director.GetParameters().rangedTokens = 1;
		director.GetParameters().holdLimitFrames = 30;

		int stuck = 1, waiting = 2;
		director.RequestToken(&stuck, AIDirector::AttackType::Ranged);
		Check(!director.RequestToken(&waiting, AIDirector::AttackType::Ranged), "埋まっている間は取れない");

		for (int i = 0; i < 31; ++i) {
			director.Update();
		}
		Check(!director.HasToken(&stuck), "上限フレームを過ぎると強制回収される");
		Check(director.RequestToken(&waiting, AIDirector::AttackType::Ranged), "回収後は他が取れる");
	}

	// ================= AIBehaviorTable =================
	const AIBehaviorTable* table = AIBehaviorTable::Acquire("OO_Frame");
	std::printf("\nzones: %zu\n", table->GetZoneCount());
	for (size_t i = 0; i < table->GetZoneCount(); ++i) {
		const AIZone& zone = table->GetZone(i);
		std::printf("  \"%s\"  maxDistance %.0f  actions %zu\n",
			zone.name.c_str(), zone.maxDistance, zone.actions.size());
	}
	std::printf("\n");

	{
		Check(table->GetZoneCount() >= 3, "JSONから距離帯が読めている");
		Check(table->SelectZone(10.0f).name == "Close", "近距離はClose帯");
		Check(table->SelectZone(80.0f).name == "Mid", "中距離はMid帯");
		Check(table->SelectZone(500.0f).name == "Far", "遠距離はFar帯");
	}

	// ================= AIController =================
	// --- 距離帯によって選ぶ行動が変わる ---
	{
		AIDirector director;
		director.Initialize();
		director.GetParameters().rangedTokens = 8;

		AIController ai;
		ai.Initialize(&director, table, 12345u);
		ai.GetParameters().reactionDelayFrames = 0;

		auto farCounts = RunAndCount(ai, MakeSituation(500.0f), 2000);
		Check(farCounts["Approach"] > 0, "遠距離では近づこうとする");
		Check(farCounts["Shot"] == 0, "遠距離では撃たない（Far帯にShotが無い）");

		AIController ai2;
		ai2.Initialize(&director, table, 999u);
		ai2.GetParameters().reactionDelayFrames = 0;
		auto midCounts = RunAndCount(ai2, MakeSituation(80.0f), 2000);
		Check(midCounts["Shot"] > 0, "中距離では撃つ");

		AIController ai3;
		ai3.Initialize(&director, table, 555u);
		ai3.GetParameters().reactionDelayFrames = 0;
		auto closeCounts = RunAndCount(ai3, MakeSituation(20.0f), 2000);
		Check(closeCounts["Retreat"] > 0, "近距離では離れようとする");
	}

	// --- トークンが無いと撃たない ---
	{
		AIDirector director;
		director.Initialize();
		director.GetParameters().rangedTokens = 0; // 誰も撃てない

		AIController ai;
		ai.Initialize(&director, table, 4242u);
		ai.GetParameters().reactionDelayFrames = 0;

		auto counts = RunAndCount(ai, MakeSituation(80.0f), 2000);
		Check(counts["Shot"] == 0, "射撃権が無ければ一発も撃たない");
		Check(counts["Strafe"] > 0, "撃てないときは棒立ちせず牽制に回る");
		Check(counts["Wait"] < 2000, "全部待機にはならない");
	}

	// --- 出力は InputCommand だけ、かつ反応遅延が効く ---
	{
		AIDirector director;
		director.Initialize();
		director.GetParameters().rangedTokens = 8;

		AIController ai;
		ai.Initialize(&director, table, 777u);
		ai.GetParameters().reactionDelayFrames = 10;

		AISituation situation = MakeSituation(80.0f);

		// 遅延ぶんは空のコマンドしか出てこない
		bool allEmptyDuringDelay = true;
		for (int i = 0; i < 10; ++i) {
			ai.SetSituation(situation);
			ai.Update();
			const InputCommand& command = ai.GetCommand();
			if (command.HasMoveInput() || command.shotTrigger || command.stepTrigger) {
				allEmptyDuringDelay = false;
			}
		}
		Check(allEmptyDuringDelay, "反応遅延の間は入力が出てこない");

		bool sawInput = false;
		for (int i = 0; i < 300; ++i) {
			ai.SetSituation(situation);
			ai.Update();
			if (ai.GetCommand().HasMoveInput() || ai.GetCommand().shotTrigger) {
				sawInput = true;
			}
		}
		Check(sawInput, "遅延を過ぎれば入力が出る");
	}

	// --- 行動不能・撃破時はトークンを返す ---
	{
		AIDirector director;
		director.Initialize();
		director.GetParameters().rangedTokens = 1;

		AIController ai;
		ai.Initialize(&director, table, 31337u);
		ai.GetParameters().reactionDelayFrames = 0;

		AISituation situation = MakeSituation(80.0f);

		// 撃つまで回してトークンを握らせる
		int guard = 0;
		while (!director.HasToken(&ai) && guard < 5000) {
			ai.SetSituation(situation);
			ai.Update();
			++guard;
		}
		Check(director.HasToken(&ai), "撃つときは射撃権を握っている");

		// 被弾して行動不能になった
		situation.isActionLocked = true;
		ai.SetSituation(situation);
		ai.Update();
		Check(!director.HasToken(&ai), "行動不能になったら射撃権を手放す");
	}

	// --- 対象がいなければ何もしない ---
	{
		AIDirector director;
		director.Initialize();

		AIController ai;
		ai.Initialize(&director, table, 8888u);
		ai.GetParameters().reactionDelayFrames = 0;

		AISituation situation;
		situation.hasTarget = false;

		bool allEmpty = true;
		for (int i = 0; i < 300; ++i) {
			ai.SetSituation(situation);
			ai.Update();
			const InputCommand& command = ai.GetCommand();
			if (command.HasMoveInput() || command.shotTrigger || command.stepTrigger
				|| command.boostDashTrigger) {
				allEmpty = false;
			}
		}
		Check(allEmpty, "狙う相手がいなければ何も入力しない");
	}

	// --- ブーストが乏しいとブーストを使う行動を選ばない ---
	{
		AIDirector director;
		director.Initialize();
		director.GetParameters().rangedTokens = 8;

		AIController ai;
		ai.Initialize(&director, table, 24680u);
		ai.GetParameters().reactionDelayFrames = 0;
		ai.GetParameters().boostSaveRate = 0.25f;

		AISituation situation = MakeSituation(500.0f); // Far帯（BoostDashを含む）
		situation.boostRate = 0.05f;                   // ほぼ空

		auto counts = RunAndCount(ai, situation, 2000);
		Check(counts["BoostDash"] == 0, "ゲージが乏しいとBDを選ばない");
		Check(counts["Step"] == 0, "ゲージが乏しいとステップも選ばない");
		Check(counts["Approach"] > 0, "代わりに歩いて詰める");
	}

	// --- 停止させると入力が止まり、解除すると戻る ---
	{
		AIDirector director;
		director.Initialize();
		director.GetParameters().rangedTokens = 8;

		AIController ai;
		ai.Initialize(&director, table, 13579u);
		ai.GetParameters().reactionDelayFrames = 0;

		AISituation situation = MakeSituation(80.0f);

		// まず普通に動くことを確かめる
		auto before = RunAndCount(ai, situation, 600);
		Check(before["Wait"] < 600, "停止前は動いている");

		director.SetPaused(true);
		Check(director.IsPaused(), "停止状態になる");

		bool allEmpty = true;
		for (int i = 0; i < 600; ++i) {
			ai.SetSituation(situation);
			ai.Update();
			const InputCommand& command = ai.GetCommand();
			if (command.HasMoveInput() || command.shotTrigger || command.stepTrigger
				|| command.boostDashTrigger) {
				allEmpty = false;
			}
		}
		Check(allEmpty, "停止中は一切入力を出さない");
		Check(director.GetUsedTokens(AIDirector::AttackType::Ranged) == 0,
			"停止中は攻撃権も握らない");

		director.SetPaused(false);
		auto after = RunAndCount(ai, situation, 600);
		Check(after["Wait"] < 600, "解除すれば元通り動く");
		Check(after["Shot"] > 0, "解除すれば撃ち直す");
	}

	AIBehaviorTable::Finalize();

	std::printf("\n%s\n", g_failed == 0 ? "すべて通過" : "失敗あり");
	return g_failed;
}
