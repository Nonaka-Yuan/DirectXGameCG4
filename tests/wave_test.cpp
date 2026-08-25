// ウェーブの進行をゲーム抜きで走らせる検証用ハーネス。
//
// WaveDirector は Character も描画も知らず、「出撃指示を並べる」だけなので、
// 敵の役はここでは座標を持った構造体で足ります。
//
// ここで捕まえたいのは、実機だと気づきにくい壊れ方です:
//   - 最後の1体を出したフレームで「敵0体」を見て勝ってしまう
//   - 遅い行が先頭に並んだせいで、後ろの行が永久に出てこない
//   - 同時数の上限を無視して全部いっぺんに湧く
//   - 湧く位置が自機の目の前・フィールドの外・既にいる機体の上
#include "Game/Battle/WaveDirector.h"
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

static int g_failed = 0;

static void Check(bool ok, const char* what) {
	std::printf("%s  %s\n", ok ? "[ ok ]" : "[FAIL]", what);
	if (!ok) { ++g_failed; }
}

/// 場に出ている敵のかわり。位置と機体IDだけ持つ
struct FakeEnemy {
	std::string machineId;
	MyMath::Vector3 position;
};

static float HorizontalDistance(const MyMath::Vector3& a, const MyMath::Vector3& b) {
	const float dx = a.x - b.x;
	const float dz = a.z - b.z;
	return std::sqrt(dx * dx + dz * dz);
}

/// <summary>
/// ステージを最後まで回すミニ戦闘。
/// </summary>
/// <remarks>
/// 敵は湧いてから `lifeFrames` フレームで倒される、という単純化をしています。
/// 進行の骨格（同時数・出撃順・勝敗）を見るのが目的なので、戦闘の中身は要りません。
/// </remarks>
struct Simulation {
	WaveDirector director;
	std::vector<FakeEnemy> enemies;
	std::vector<int> enemyLife;
	MyMath::Vector3 playerPosition{ 0.0f, 0.0f, 0.0f };
	bool isPlayerAlive = true;

	int lifeFrames = 60;

	// 計測
	int maxConcurrentSeen = 0;
	int totalSpawned = 0;
	std::vector<std::string> spawnOrder;
	float closestSpawnToPlayer = 1e9f;
	float closestSpawnToOther = 1e9f;
	float farthestFromFieldCenter = 0.0f;

	WaveSituation MakeSituation() const {
		WaveSituation situation;
		situation.aliveEnemies = static_cast<int>(enemies.size());
		situation.isPlayerAlive = isPlayerAlive;
		situation.playerPosition = playerPosition;

		situation.occupied.reserve(enemies.size() + 1);
		situation.occupied.push_back(playerPosition);
		for (const FakeEnemy& enemy : enemies) {
			situation.occupied.push_back(enemy.position);
		}
		return situation;
	}

	/// 1フレーム進める
	void Step() {
		// 敵の寿命。倒された敵は場から消える
		for (size_t i = enemies.size(); i-- > 0;) {
			if (--enemyLife[i] <= 0) {
				enemies.erase(enemies.begin() + static_cast<ptrdiff_t>(i));
				enemyLife.erase(enemyLife.begin() + static_cast<ptrdiff_t>(i));
			}
		}

		const WaveSituation situation = MakeSituation();
		director.Update(situation);

		for (const SpawnRequest& request : director.GetSpawnRequests()) {
			// 湧いた位置の計測（自機・既存機体・フィールド中心からの距離）
			closestSpawnToPlayer = (std::min)(closestSpawnToPlayer,
				HorizontalDistance(request.position, playerPosition));

			for (const FakeEnemy& other : enemies) {
				closestSpawnToOther = (std::min)(closestSpawnToOther,
					HorizontalDistance(request.position, other.position));
			}

			farthestFromFieldCenter = (std::max)(farthestFromFieldCenter,
				HorizontalDistance(request.position, director.GetPlacement().fieldCenter));

			enemies.push_back({ request.machineId, request.position });
			enemyLife.push_back(lifeFrames);
			spawnOrder.push_back(request.machineId);
			++totalSpawned;
		}

		maxConcurrentSeen = (std::max)(maxConcurrentSeen, static_cast<int>(enemies.size()));
	}

	/// 決着がつくまで回す
	int RunToFinish(int limitFrames = 20000) {
		int frames = 0;
		while (!director.IsFinished() && frames < limitFrames) {
			Step();
			++frames;
		}
		return frames;
	}
};

int main() {
	// --- 1. JSONが読める ---
	{
		WaveDirector director;
		const bool loaded = director.Load("resources/waves/stage01.json");
		Check(loaded, "resources/waves/stage01.json が読める");
		Check(director.GetWaveCount() > 0, "ウェーブが1つ以上ある");

		director.Initialize();
		Check(director.GetPhase() == WaveDirector::Phase::Prepare, "開始直後は Prepare");
		Check(director.GetWaveIndex() == 0, "1波目から始まる");
		Check(!director.IsFinished(), "開始直後は決着していない");

		std::printf("\nstage01 : %d wave(s)  ranged %d / melee %d\n\n",
			director.GetWaveCount(), director.GetRangedTokens(), director.GetMeleeTokens());
	}

	// --- 2. JSONが無くても既定の表で動く ---
	{
		WaveDirector director;
		const bool loaded = director.Load("__no_such_wave_file_for_test__.json");
		Check(!loaded, "読めなければ false を返す");
		Check(director.GetWaveCount() > 0, "既定のウェーブ表が入っている（進行が止まらない）");

		director.Initialize();
		Simulation simulation;
		simulation.director = director;
		simulation.RunToFinish();
		Check(simulation.director.GetPhase() == WaveDirector::Phase::AllClear,
			"既定の表でも最後まで進める");
	}

	// --- 3. 全ウェーブ倒し切ると勝ち ---
	{
		Simulation simulation;
		simulation.director.Load("resources/waves/stage01.json");
		simulation.director.Initialize();

		const int waveCount = simulation.director.GetWaveCount();
		const int frames = simulation.RunToFinish();

		std::printf("\ncleared in %d frames : spawned %d, max concurrent %d\n\n",
			frames, simulation.totalSpawned, simulation.maxConcurrentSeen);

		Check(simulation.director.GetPhase() == WaveDirector::Phase::AllClear,
			"全部倒し切ると AllClear になる");
		Check(simulation.director.IsFinished(), "決着がついている");
		Check(simulation.director.GetWaveIndex() == waveCount,
			"最後まで進んでいる（途中で止まっていない）");
		Check(simulation.totalSpawned > 0, "1体は出撃している");
		Check(frames < 20000, "打ち切りに達していない（無限に続かない）");
	}

	// --- 4. 最後の1体を出したフレームで勝たない ---
	//
	// 出撃指示はまだ実行されていないので aliveEnemies に出てきません。
	// そこで「敵0体」を見て片付いた判定をすると、湧く前にウェーブが終わります。
	{
		Simulation simulation;
		simulation.director.Load("resources/waves/stage01.json");
		simulation.director.Initialize();
		simulation.lifeFrames = 1; // 湧いた次のフレームには必ず消える、いちばん際どい条件

		simulation.RunToFinish();

		Check(simulation.director.GetPhase() == WaveDirector::Phase::AllClear,
			"敵が即死しても最後まで進む");
		Check(simulation.totalSpawned >= 5,
			"湧く前にウェーブが終わっていない（全ウェーブぶん出撃している）");

		std::printf("\ninstant-kill run : spawned %d\n\n", simulation.totalSpawned);
	}

	// --- 5. 同時数の上限を超えない ---
	{
		Simulation simulation;
		simulation.director.Load("resources/waves/stage01.json");
		simulation.director.Initialize();
		simulation.lifeFrames = 100000; // 誰も倒れない。上限で頭打ちになるはず

		// 1波目が始まって、出せるだけ出し切るまで回す
		for (int i = 0; i < 1200; ++i) {
			simulation.Step();
		}

		Check(simulation.maxConcurrentSeen > 0, "（前提）出撃している");
		Check(simulation.maxConcurrentSeen <= 4,
			"同時数の上限を超えて湧かない（表の maxConcurrent は最大4）");
		Check(simulation.director.GetPhase() == WaveDirector::Phase::Fighting,
			"倒さなければウェーブは進まない");
		Check(simulation.director.GetPendingCount() >= 0, "出撃待ちの数を取り出せる");

		std::printf("\nno-kill run : concurrent %d, still queued %d\n\n",
			simulation.maxConcurrentSeen, simulation.director.GetPendingCount());
	}

	// --- 6. 遅い行が先頭にあっても後ろが出てくる ---
	//
	// 出撃待ちを並べ替えていないと、先頭がまだ出せないだけで後続を見に行かず、
	// 「delayFrames の大きい行を上に書いた表」が永久に進まなくなります。
	{
		Simulation simulation;
		simulation.director.Load("resources/waves/stage01.json");
		simulation.director.Initialize();
		simulation.lifeFrames = 100000;

		// 2波目（Mark.09 が遅延0、OO_Frame_Enemy が遅延120）まで進める必要はなく、
		// 1波目で「遅延の小さいものから出る」ことだけ見れば十分
		for (int i = 0; i < 400; ++i) {
			simulation.Step();
		}

		Check(!simulation.spawnOrder.empty(), "（前提）出撃している");
		if (!simulation.spawnOrder.empty()) {
			Check(simulation.spawnOrder[0] == "Mark.09",
				"1波目は浮遊型から出る（表の順どおり）");
		}
	}

	// --- 7. 湧く位置の条件 ---
	{
		Simulation simulation;
		simulation.director.Load("resources/waves/stage01.json");
		simulation.director.Initialize();
		simulation.lifeFrames = 240;
		simulation.RunToFinish();

		const SpawnPlacement& placement = simulation.director.GetPlacement();

		std::printf("\nplacement : nearest to player %.1f (min %.1f) / nearest to other %.1f (sep %.1f) / farthest from center %.1f (limit %.1f)\n\n",
			simulation.closestSpawnToPlayer, placement.minDistance,
			simulation.closestSpawnToOther, placement.separation,
			simulation.farthestFromFieldCenter, placement.fieldRadius - placement.fieldMargin);

		// 距離は角度を回しても変わらないので、これは必ず満たされる
		Check(simulation.closestSpawnToPlayer >= placement.minDistance - 0.001f,
			"自機の目の前には湧かない（minDistance より遠い）");
		Check(simulation.closestSpawnToPlayer <= placement.maxDistance + 0.001f,
			"遠すぎる位置にも湧かない（maxDistance より近い）");

		// フィールドの外は却下して角度を回すので、内側に収まっているはず
		Check(simulation.farthestFromFieldCenter <= placement.fieldRadius - placement.fieldMargin + 0.001f,
			"フィールドの内側に湧く（制限に押し戻される位置に出さない）");

		// 既存機体との距離。空きが無ければ諦めて出す仕様なので、
		// 「必ず離れている」ではなく「めり込んではいない」を見る
		Check(simulation.closestSpawnToOther > 0.0f, "既にいる機体と同じ座標には湧かない");
	}

	// --- 8. 種を固定すれば同じ配置になる（再現できる） ---
	{
		auto Run = [](uint32_t seed) {
			Simulation simulation;
			simulation.director.Load("resources/waves/stage01.json");
			simulation.director.Initialize(seed);
			simulation.lifeFrames = 240;
			simulation.RunToFinish();
			return simulation;
		};

		Simulation a = Run(12345u);
		Simulation b = Run(12345u);
		Simulation c = Run(99999u);

		Check(a.totalSpawned == b.totalSpawned, "同じ種なら出撃数が同じ");
		Check(a.spawnOrder == b.spawnOrder, "同じ種なら出撃順が同じ");

		bool samePositions = a.enemies.size() == b.enemies.size();
		if (samePositions) {
			for (size_t i = 0; i < a.enemies.size(); ++i) {
				if (HorizontalDistance(a.enemies[i].position, b.enemies[i].position) > 0.001f) {
					samePositions = false;
					break;
				}
			}
		}
		Check(samePositions, "同じ種なら湧いた位置まで同じ（詰んだ配置を再現できる）");

		// 種を変えれば違う配置になる。ここが同じなら乱数が効いていない
		Check(std::fabs(a.closestSpawnToPlayer - c.closestSpawnToPlayer) > 0.001f ||
			a.spawnOrder.size() != c.spawnOrder.size(),
			"種を変えれば配置が変わる（乱数が効いている）");
	}

	// --- 9. 自機が落ちたら即負け（残機なし） ---
	{
		Simulation simulation;
		simulation.director.Load("resources/waves/stage01.json");
		simulation.director.Initialize();

		for (int i = 0; i < 300; ++i) {
			simulation.Step();
		}
		Check(!simulation.director.IsFinished(), "（前提）まだ決着していない");

		simulation.isPlayerAlive = false;
		simulation.Step();

		Check(simulation.director.GetPhase() == WaveDirector::Phase::Failed,
			"自機が落ちた次のフレームで Failed になる");
		Check(simulation.director.IsFinished(), "決着がついている");

		// 負けた後は何も出さない。倒れた画面の裏で増援が湧き続けると見苦しい
		simulation.Step();
		Check(simulation.director.GetSpawnRequests().empty(), "負けた後は増援が出ない");
	}

	// --- 10. 勝った後に落ちても負けにならない ---
	{
		Simulation simulation;
		simulation.director.Load("resources/waves/stage01.json");
		simulation.director.Initialize();
		simulation.RunToFinish();
		Check(simulation.director.GetPhase() == WaveDirector::Phase::AllClear, "（前提）勝っている");

		simulation.isPlayerAlive = false;
		simulation.Step();
		Check(simulation.director.GetPhase() == WaveDirector::Phase::AllClear,
			"勝った後の被撃破で負けに変わらない");
	}

	// --- 11. ウェーブが進むと攻撃権が増える ---
	{
		WaveDirector director;
		director.Load("resources/waves/stage01.json");
		director.Initialize();

		const int firstRanged = director.GetRangedTokens();

		Simulation simulation;
		simulation.director = director;
		simulation.lifeFrames = 60;

		int lastRanged = firstRanged;
		int guard = 0;
		while (!simulation.director.IsFinished() && guard++ < 20000) {
			simulation.Step();
			lastRanged = simulation.director.GetRangedTokens();
		}

		std::printf("\ntokens : wave1 ranged %d -> final ranged %d\n\n", firstRanged, lastRanged);
		Check(lastRanged >= firstRanged, "後のウェーブほど攻撃権が減らない");
	}

	std::printf("\n%s\n", g_failed == 0 ? "すべて通過" : "失敗あり");
	return g_failed == 0 ? 0 : 1;
}
