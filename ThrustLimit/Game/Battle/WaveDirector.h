#pragma once
#include "Math/MyMath.h"
#include <random>
#include <string>
#include <vector>

/// <summary>
/// ウェーブの進行役。「いつ・何を・どこに出すか」と「勝ったか負けたか」だけを決めます。
/// </summary>
/// <remarks>
/// **Character も描画も知りません。** 出撃の指示（`SpawnRequest`）を並べて返すだけで、
/// 実際に機体を起こすのは `EnemySpawner` の担当です。この分け方のおかげで、
/// ウェーブの進行はゲームを起動せずに `tests/wave_test.cpp` で回せます。
///
/// 乱数は自前の `std::mt19937` を持ちます。**種を固定すれば湧き位置まで再現できます。**
/// 「あの配置で詰んだ」を再現できないと、湧き位置の調整は当てずっぽうになります。
///
/// 難易度はウェーブごとの `rangedTokens` / `meleeTokens` で上げてください。
/// 個体を強くする方向は、`AIDirector` のコメントにあるとおり破綻します。
/// </remarks>

/// <summary>1体ぶんの出撃指示。`EnemySpawner` がこれを受けて機体を起こします</summary>
struct SpawnRequest {
	/// <summary>機体ID。`resources/machines/&lt;機体ID&gt;.json` のキー</summary>
	std::string machineId;

	/// <summary>湧く位置。高さは `Locomotion::Revive` が機体の浮遊高度へ着け直します</summary>
	MyMath::Vector3 position{ 0.0f, 0.0f, 0.0f };
};

/// <summary>ウェーブに含まれる「機体IDと数」の1行</summary>
struct WaveEntry {
	std::string machineId;

	/// <summary>何体出すか</summary>
	int count = 1;

	/// <summary>
	/// ウェーブ開始から何フレーム後に出し始めるか。
	/// </summary>
	/// <remarks>
	/// 同じ行の中の2体目以降は `interval` ずつ後ろへずれます。
	/// 全部を同時に出すと画面が一度に埋まって、何が来たか読めません。
	/// </remarks>
	int delayFrames = 0;

	/// <summary>同じ行の中で1体ずつずらす間隔</summary>
	int intervalFrames = 30;
};

/// <summary>ウェーブ1つぶんの定義</summary>
struct WaveDefinition {
	/// <summary>デバッグ表示用の名前</summary>
	std::string name;

	std::vector<WaveEntry> entries;

	/// <summary>
	/// 同時に場へ出しておく上限。
	/// </summary>
	/// <remarks>
	/// これを超えるぶんは、誰かが倒されるまで出撃待ちのまま並びます。
	/// **総数ではなく同時数で抑えてください。** 総数で絞ると、
	/// ウェーブを長くしたいだけなのに難易度まで一緒に動きます。
	/// </remarks>
	int maxConcurrent = 4;

	/// <summary>
	/// 残りこの数まで減らしたら次のウェーブへ進みます（0 なら全滅させるまで）。
	/// </summary>
	/// <remarks>
	/// 1以上にすると「残り1体を探して走り回る」時間を省けます。
	/// 取り残された機体はそのまま次のウェーブへ持ち越されます。
	/// </remarks>
	int clearRemaining = 0;

	/// <summary>このウェーブのあいだ同時に射撃してよい敵の数（`AIDirector`）</summary>
	int rangedTokens = 2;

	/// <summary>このウェーブのあいだ同時に格闘を仕掛けてよい敵の数（`AIDirector`）</summary>
	int meleeTokens = 1;
};

/// <summary>湧き位置の決め方</summary>
struct SpawnPlacement {
	/// <summary>
	/// 自機からこれ以上離して湧かせます。
	/// </summary>
	/// <remarks>
	/// 赤ロック距離の外に出すのが目安です。真横に湧くと、出た瞬間に殴られて理不尽になります。
	/// </remarks>
	float minDistance = 70.0f;

	/// <summary>自機からこれ以上は離しません。遠すぎると合流までが暇になります</summary>
	float maxDistance = 130.0f;

	/// <summary>フィールドの中心。`FieldBoundsParameters::center` と揃えてください</summary>
	MyMath::Vector3 fieldCenter{ 0.0f, 0.0f, 0.0f };

	/// <summary>フィールドの半径。`FieldBoundsParameters::radius` と揃えてください</summary>
	float fieldRadius = 220.0f;

	/// <summary>
	/// リングのさらに内側へどれだけ寄せるか。
	/// </summary>
	/// <remarks>
	/// 制限ぎりぎりに湧かせると、出た直後に押し戻しが働いて挙動が乱れます。
	/// </remarks>
	float fieldMargin = 15.0f;

	/// <summary>
	/// 既にいる機体からこれ以上離します。
	/// </summary>
	/// <remarks>
	/// 重なった状態で湧くと、押し合い（`BodyCollision`）が2体まとめて弾き飛ばします。
	/// 機体の太さ（3.0）の数倍を取ってください。
	/// </remarks>
	float separation = 14.0f;

	/// <summary>
	/// 角度をずらして空きを探す回数。
	/// </summary>
	/// <remarks>
	/// 引き直しではなく**一定角ずつ回して**探します。試行回数が読めますし、
	/// 種を固定したときに同じ配置が出ます（引き直しだと乱数の消費数が状況で変わります）。
	/// </remarks>
	int placementTries = 12;
};

/// <summary>毎フレーム WaveDirector へ渡す状況</summary>
struct WaveSituation {
	/// <summary>いま場にいる（撃破されていない）敵の数</summary>
	int aliveEnemies = 0;

	/// <summary>自機が生きているか。false になった時点で負けが確定します</summary>
	bool isPlayerAlive = true;

	/// <summary>自機の位置。湧く距離の基準です</summary>
	MyMath::Vector3 playerPosition{ 0.0f, 0.0f, 0.0f };

	/// <summary>
	/// 既に場にいる機体の位置（自機を含む）。
	/// </summary>
	/// <remarks>
	/// 重ならない場所を探すのに使います。**空のまま渡しても動きます**が、
	/// その場合は既存の機体に重ねて湧かせることがあります。
	/// </remarks>
	std::vector<MyMath::Vector3> occupied;
};

class WaveDirector {
public:
	/// <summary>ステージ全体の進行状態</summary>
	enum class Phase {
		/// <summary>次のウェーブが出るまでの待ち</summary>
		Prepare,
		/// <summary>出撃と戦闘のあいだ</summary>
		Fighting,
		/// <summary>このウェーブを片付けた直後の間（次の Prepare へ移る）</summary>
		Cleared,
		/// <summary>全ウェーブを片付けた。勝ち</summary>
		AllClear,
		/// <summary>自機が撃破された。負け</summary>
		Failed,
	};

	/// <summary>
	/// ウェーブ表をJSONから読みます。
	/// </summary>
	/// <param name="filePath">`resources/waves/&lt;ステージ名&gt;.json`</param>
	/// <returns>読めたか。失敗しても組み込みの既定表が入るので、進行自体は止まりません</returns>
	bool Load(const std::string& filePath);

	/// <summary>
	/// 進行を最初のウェーブへ戻します。
	/// </summary>
	/// <param name="randomSeed">湧き位置の種。**同じ種なら同じ配置になります**</param>
	void Initialize(uint32_t randomSeed = 20260825u);

	/// <summary>
	/// 1フレーム進めます。
	/// </summary>
	/// <remarks>
	/// このフレームに出す機体は `GetSpawnRequests()` に溜まります。
	/// **毎フレーム呼ぶ前提**で、前のフレームの指示は呼んだ時点で捨てられます。
	/// </remarks>
	void Update(const WaveSituation& situation);

	/// <summary>
	/// このフレームに出す機体。`Update` のたびに作り直されます。
	/// </summary>
	const std::vector<SpawnRequest>& GetSpawnRequests() const { return spawnRequests_; }

	Phase GetPhase() const { return phase_; }

	/// <summary>いま何ウェーブ目か（0始まり）。全滅させた後は表の長さと同じ値になります</summary>
	int GetWaveIndex() const { return waveIndex_; }

	/// <summary>ウェーブの総数</summary>
	int GetWaveCount() const { return static_cast<int>(waves_.size()); }

	/// <summary>
	/// ウェーブ表そのもの。
	/// </summary>
	/// <remarks>
	/// 進行には使いません。**プールに何体ぶん用意すればいいかを数えるため**の窓口です
	/// （`EnemySpawner::BuildPoolFromWaves`）。表を書き換えたときにプールの数を
	/// 直し忘れる、を起こさないようにしてあります。
	/// </remarks>
	const std::vector<WaveDefinition>& GetWaves() const { return waves_; }

	/// <summary>まだ出撃していない機体の数。0 なら「あとは倒すだけ」</summary>
	int GetPendingCount() const { return static_cast<int>(queue_.size()); }

	/// <summary>決着がついたか（勝ちでも負けでも）。</summary>
	bool IsFinished() const { return phase_ == Phase::AllClear || phase_ == Phase::Failed; }

	/// <summary>
	/// いま適用すべき攻撃権の数。`AIDirector` へ流し込んでください。
	/// </summary>
	/// <remarks>
	/// ウェーブが変わったフレームで値が変わります。毎フレーム渡して構いません。
	/// </remarks>
	int GetRangedTokens() const;
	int GetMeleeTokens() const;

	SpawnPlacement& GetPlacement() { return placement_; }
	const SpawnPlacement& GetPlacement() const { return placement_; }

	/// <summary>ウェーブ間の待ちフレーム数（調整用）</summary>
	int& GetPrepareFrames() { return prepareFrames_; }

	void DrawImGui();

private:
	/// <summary>出撃待ちの1体</summary>
	struct PendingSpawn {
		std::string machineId;
		/// <summary>ウェーブ開始から数えて、このフレーム以降に出せる</summary>
		int spawnAtFrame = 0;
	};

	/// <summary>ウェーブを1つ読み込んで出撃待ちの列を作り直します。</summary>
	void BeginWave(int index);

	/// <summary>
	/// 湧かせる場所を1つ選びます。
	/// </summary>
	/// <returns>
	/// 空きが見つからなくても必ず座標を返します（最後に試した場所）。
	/// **出撃そのものを取り消しません。** 湧けないまま列が詰まると進行が止まるためで、
	/// 押し合いが数フレームで解いてくれる側に賭けています。
	/// </returns>
	MyMath::Vector3 PickSpawnPosition(const WaveSituation& situation,
		const std::vector<MyMath::Vector3>& alreadyPlaced);

	/// <summary>組み込みの既定表。JSONが無くても遊べる状態にしておくため</summary>
	void LoadDefaults();

	std::vector<WaveDefinition> waves_;
	std::vector<PendingSpawn> queue_;

	std::vector<SpawnRequest> spawnRequests_;

	SpawnPlacement placement_;

	Phase phase_ = Phase::Prepare;
	int waveIndex_ = 0;

	/// <summary>今の Phase に入ってから何フレーム経ったか</summary>
	int phaseFrame_ = 0;

	/// <summary>ウェーブ開始から何フレーム経ったか（出撃の遅延を測る基準）</summary>
	int waveFrame_ = 0;

	/// <summary>ウェーブが始まるまでの待ち</summary>
	int prepareFrames_ = 90;

	/// <summary>片付けてから次のウェーブへ移るまでの間</summary>
	int clearedFrames_ = 120;

	std::mt19937 random_;
	uint32_t seed_ = 20260825u;
};
