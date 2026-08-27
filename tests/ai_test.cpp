// AIDirector（トークン制）と AIController（距離帯抽選）の検証用ハーネス。
// どちらも描画にも Character にも依存しないのでゲーム抜きで回せる。
#include "Game/AI/AIController.h"
#include <algorithm>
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

	// --- BDの発動入力は「押した瞬間」だけ ---
	//
	// 立てっぱなしにすると、BD中も毎フレーム発動判定が通って初動コスト(12)が
	// 毎フレーム引かれ、ゲージ100が8フレームで空になります。
	// **実際にそうなっていて、敵はBDで近づけませんでした。**
	{
		AIDirector director;
		director.Initialize();

		AIController ai;
		ai.Initialize(&director, table, 13579u);
		ai.GetParameters().reactionDelayFrames = 0;

		AISituation situation = MakeSituation(500.0f); // Far帯（BoostDash を含む）
		situation.boostRate = 1.0f;

		int boostFrames = 0;   // BDを選んでいたフレーム数
		int triggerFrames = 0; // 発動入力が立っていたフレーム数
		int heldJumpFrames = 0;

		for (int i = 0; i < 3000; ++i) {
			ai.SetSituation(situation);
			ai.Update();

			const bool isBoost = std::string(ai.GetActionName()) == "BoostDash";
			if (isBoost) {
				++boostFrames;
				if (ai.GetCommand().boostDashTrigger) { ++triggerFrames; }
				if (ai.GetCommand().jump) { ++heldJumpFrames; }
			}
		}

		std::printf("\nBoostDash: %d frames, trigger on %d of them\n\n", boostFrames, triggerFrames);

		Check(boostFrames > 0, "（前提）BDを選んでいる");
		Check(triggerFrames > 0, "発動入力は出ている");
		Check(triggerFrames * 4 < boostFrames,
			"発動入力は押した瞬間だけ（立てっぱなしになっていない）");
		Check(heldJumpFrames == boostFrames,
			"ジャンプは押しっぱなし（これが無いとBDが続かない）");
	}

	// --- AI表と技表の噛み合い ---
	//
	// 2つのJSONは別々に読まれるので、片方だけ見ていても矛盾に気づけません。
	// 「格闘を選べる距離 ＞ 突進が届く距離」だと、遠くから突っ込んで空を斬る敵になります。
	// **実際に Glaze がそうなっていました**（Mid帯 ≤120 で突進は59.5しか進まない）。
	{
		std::printf("\n");
		const char* machines[] = { "Mark.09", "OO_Frame_Enemy", "Glaze" };

		for (const char* machine : machines) {
			const AIBehaviorTable* ai = AIBehaviorTable::Acquire(machine);
			const ActionTable* actions = ActionTable::Acquire(machine);

			const int problems = ValidateAIAgainstActions(*ai, *actions, machine);
			std::printf("%-16s : %d problem(s)\n", machine, problems);
			Check(problems == 0, "AI表と技表が噛み合っている");
		}

		// 上の検査が「いつも0を返すだけ」になっていないか、データ側からも見ます。
		//
		// **わざと壊した表を作って引っかけるほうが確実ですが、それができません。**
		// AIBehaviorTable は JSON からしか作れず（zones_ は private）、
		// 壊れた表を resources/ に置くと本番のデータに紛れます。
		// 代わりに、同じルールを技表の生の数値から独立に組み立てて突き合わせます。
		// 検査を弱めても、こちらが残っていればデータの誤りには気づけます
		for (const char* machine : machines) {
			const AIBehaviorTable* ai = AIBehaviorTable::Acquire(machine);
			const ActionTable* actions = ActionTable::Acquire(machine);

			const ActionData* melee = actions->Find(ActionInput::Melee);
			if (!melee) {
				continue;
			}

			// 突進が実際に進める距離。maxRange の外は追わないので、小さいほうが効く
			const float travel = (melee->advance.speed > 0.0f && melee->advance.frames > 0)
				? (std::min)(melee->advance.speed * static_cast<float>(melee->advance.frames),
					melee->advance.maxRange)
				: 0.0f;
			const float reach = travel + melee->melee.offset.z + melee->melee.radius;

			for (size_t i = 0; i < ai->GetZoneCount(); ++i) {
				const AIZone& zone = ai->GetZone(i);

				bool picksMelee = false;
				for (const AIActionEntry& entry : zone.actions) {
					if (entry.action == AIAction::Melee && entry.weight > 0) { picksMelee = true; }
				}
				if (!picksMelee) {
					continue;
				}

				std::printf("  %-16s %-8s picks Melee <=%6.1f  (reach %.1f)\n",
					machine, zone.name.c_str(), zone.maxDistance, reach);
				Check(zone.maxDistance <= reach, "格闘を選ぶ距離が突進の届く範囲に収まっている");
			}
		}
	}

	// ================= 出撃し直したときに前の個体の入力を持ち越さない =================
	// **プールの枠は使い回されます。** 入力は数フレーム遅らせて出す作りなので、
	// 溜まっているぶんを捨てないと、前の個体が出そうとしていた入力が
	// 次に湧いた機体から出ます（ミッション中の敵を撃たせたままプラクティスへ入ると、
	// 的が1発撃ってきました）
	{
		AIDirector director;
		director.Initialize();

		const AIBehaviorTable* table = AIBehaviorTable::Acquire("Mark.09");
		AIController ai;
		ai.Initialize(&director, table, 20260827u);

		// 撃つ距離で回して、何か入力が出ている状態を作る
		const AISituation situation = MakeSituation(60.0f);
		bool sawInput = false;
		for (int i = 0; i < 240 && !sawInput; ++i) {
			ai.SetSituation(situation);
			ai.Update();
			const InputCommand& command = ai.GetCommand();
			sawInput = command.shotTrigger || command.meleeTrigger
				|| command.jumpTrigger || command.stepTrigger
				|| command.move.x != 0.0f || command.move.y != 0.0f;
		}
		Check(sawInput, "（前提）何か入力を出している状態になった");

		// 出撃し直す。**遅延に溜まっているぶんも含めて捨てること**
		ai.Reset();

		const InputCommand& afterReset = ai.GetCommand();
		const bool clean = !afterReset.shotTrigger && !afterReset.meleeTrigger
			&& !afterReset.jumpTrigger && !afterReset.stepTrigger
			&& afterReset.move.x == 0.0f && afterReset.move.y == 0.0f;
		Check(clean, "Reset の直後は入力が空になる");

		// 溜めてある履歴も空。遅延ぶん回しても、何も出てこない
		bool leaked = false;
		for (int i = 0; i < ai.GetParameters().reactionDelayFrames; ++i) {
			ai.SetSituation(AISituation{}); // 相手が居ない＝何も選ばない
			ai.Update();
			const InputCommand& command = ai.GetCommand();
			leaked = leaked || command.shotTrigger || command.meleeTrigger;
		}
		Check(!leaked, "遅延に溜まっていた攻撃入力が後から出てこない");
	}

	AIBehaviorTable::Finalize();
	ActionTable::Finalize();

	std::printf("\n%s\n", g_failed == 0 ? "すべて通過" : "失敗あり");
	return g_failed;
}
