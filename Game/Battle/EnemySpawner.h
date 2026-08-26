#pragma once
#include "Game/AI/AIController.h"
#include "Game/Battle/WaveDirector.h"
#include "Game/Character/Character.h"
#include <memory>
#include <string>
#include <vector>

class AIDirector;
class BulletManager;

/// <summary>
/// 敵機のプール。`WaveDirector` が出した出撃指示を、実際の機体として起こします。
/// </summary>
/// <remarks>
/// **戦闘中に機体を作りません。** `Character::Initialize` は毎回 `.glb` を読み、
/// スキニング用のバッファを確保します。噴射（`ThrusterEffect`）に至っては
/// GPUParticle のエミッターを1本ずつ占有します。ウェーブのたびに作り直すと、
/// 湧く瞬間にカクつき、確保したGPUリソースが増え続けます。
///
/// そこで**起動時に「機体IDごとの最大同時数」ぶんを作って寝かせておき**、
/// 出撃は `Character::Revive(position)` で起こすだけにしています。
///
/// 「プールで待機中か」は Character に持たせていません。Character が持っているのは
/// `IsDefeated`（挙動）・`IsHittable`（当たるか）・`IsVisible`（描くか）の3つで、
/// これは**場に出ているか**という別の話なので、外側のこのクラスが持ちます。
/// </remarks>
class EnemySpawner {
public:
	/// <summary>起こした機体に差して回るもの一式</summary>
	struct Wiring {
		/// <summary>攻撃権の配分役。AIController が握ります</summary>
		AIDirector* aiDirector = nullptr;

		/// <summary>弾のプール。差さない機体は撃てません</summary>
		BulletManager* bullets = nullptr;

		/// <summary>被弾の火花。全機で1つを共有します</summary>
		SparkEffect* sparks = nullptr;

		/// <summary>撃破の爆発。全機で1つを共有します</summary>
		ExplosionEffect* explosions = nullptr;

		/// <summary>
		/// 格闘の判定対象。**陣営で分けず、全員入りのものを渡してください。**
		/// </summary>
		/// <remarks>
		/// 味方を殴らないのは `IHittable::GetTeam()` が保証します。
		/// 参照だけを持つので、指す実体を先に壊さないでください。
		/// </remarks>
		const std::vector<IHittable*>* meleeTargets = nullptr;

		/// <summary>環境マップ。自機と同じものを差して見え方を揃えます</summary>
		uint32_t environmentTexture = 0;
		float environmentCoefficient = 0.0f;
	};

	/// <summary>プールに何をいくつ用意するか</summary>
	struct PoolEntry {
		std::string machineId;

		/// <summary>
		/// この機体IDを同時に何体まで出せるか。
		/// </summary>
		/// <remarks>
		/// **ウェーブ表の `maxConcurrent` 以上にしてください。**
		/// 足りないと出撃指示が空振りし、敵が湧かないまま
		/// 「敵0体」と見なされてウェーブが片付いてしまいます。
		/// `BuildPoolFromWaves` に任せれば自動で足ります。
		/// </remarks>
		int capacity = 1;
	};

	/// <summary>
	/// 機体を作って寝かせます。**起動時に1度だけ呼んでください。**
	/// </summary>
	/// <remarks>
	/// ここで `.glb` の読み込みとGPUリソースの確保が全部終わります。
	/// 呼んだ直後は誰も場に出ていません。
	/// </remarks>
	void Initialize(const std::vector<PoolEntry>& pool, const Wiring& wiring);

	/// <summary>
	/// ウェーブ表から必要なプールの構成を組み立てます。
	/// </summary>
	/// <remarks>
	/// 機体IDごとに「どのウェーブでも足りる数」を取ります。
	/// 表を書き換えたときにプールの数を直し忘れる、が起きなくなります。
	/// </remarks>
	static std::vector<PoolEntry> BuildPoolFromWaves(const WaveDirector& director);

	/// <summary>
	/// 1体を場へ出します。
	/// </summary>
	/// <returns>
	/// 空きが無い、または知らない機体IDなら false。
	/// **false が返ったら出撃指示は失われます。** プールの数が足りていない合図です
	/// </returns>
	bool Spawn(const SpawnRequest& request);

	/// <summary>全員をプールへ戻します（ステージのやり直し）。</summary>
	void DespawnAll();

	/// <summary>
	/// プールが抱えている機体IDを、重複なしで返します。
	/// </summary>
	/// <remarks>
	/// 練習で「全種類を1体ずつ並べる」ために使います。
	/// **並びはプールの並び順**（`BuildPoolFromWaves` が機体ID順に整えています）なので、
	/// 実行のたびに入れ替わりません。
	/// </remarks>
	std::vector<std::string> CollectMachineIds() const;

	/// <summary>
	/// 場に出ている機体を返します（練習で的にするなど、外から触るため）。
	/// </summary>
	const std::vector<Character*>& GetActiveMutable() { return active_; }

	/// <summary>
	/// 敵に周囲の状況を渡します。**各機の Update より先に呼んでください。**
	/// </summary>
	/// <param name="player">狙う相手。撃破されていれば狙いを外します</param>
	/// <param name="redLockDistance">この距離の外では射撃の誘導が切れます</param>
	void UpdateAI(Character* player, float redLockDistance);

	/// <summary>場に出ている機体を1フレーム進めます。</summary>
	void Update(const EwanEngine::Camera& camera);

	/// <summary>噴射のパーティクルを進めます。機体の Update の後に呼んでください。</summary>
	void UpdateThrusters();

	void Draw(const EwanEngine::Camera& camera);

	/// <summary>噴射を描きます。**加算合成なので不透明を描き終えた後**に呼んでください。</summary>
	void DrawThrusters(const EwanEngine::Camera& camera);

	/// <summary>
	/// 撃破されてしばらく経った機体をプールへ戻します。
	/// </summary>
	/// <returns>戻した数。1以上なら対象一覧を作り直してください（`GameScene::RefreshTargets`）</returns>
	/// <remarks>
	/// **戻す前に弾の誘導先から外します**（`BulletManager::ClearHomingTarget`）。
	/// 枠を使い回すので、これを忘れると「倒した相手を追っていた弾が、
	/// 次に湧いた別の敵へ吸い込まれる」が起きます。クラッシュしないぶん厄介です。
	/// </remarks>
	int RecycleDefeated();

	/// <summary>場に出ている機体。撃破されてまだ戻していないものも含みます</summary>
	const std::vector<Character*>& GetActive() const { return active_; }

	/// <summary>撃破されていない敵の数。ウェーブの進行判定に使います</summary>
	int GetAliveCount() const;

	/// <summary>場に出ている機体の位置。湧き位置を重ねないために使います</summary>
	void CollectPositions(std::vector<MyMath::Vector3>& out) const;

	/// <summary>撃破からプールへ戻すまでのフレーム数（調整用）</summary>
	int& GetRecycleDelayFrames() { return recycleDelayFrames_; }

	/// <summary>
	/// プールの中身と、場に出ている個体の内訳を出します。
	/// </summary>
	/// <param name="viewerPosition">
	/// デバッグ用スポーンの基準になる位置（自機を渡す想定）。
	/// **ウェーブを待たずに1体出すためのものです。** 銃口やバーニアの位置合わせは
	/// その機体が目の前にいないと始まらないので、3波目まで進めずに呼び出せるようにしてあります
	/// </param>
	/// <param name="viewerYaw">基準の向き。この方向の少し先へ出します</param>
	/// <returns>デバッグ用スポーンで場に出た数。1以上なら対象一覧を作り直してください</returns>
	int DrawImGui(const MyMath::Vector3& viewerPosition, float viewerYaw);

private:
	/// <summary>プールの1枠。機体・AI・噴射を一組で持ちます</summary>
	struct Slot {
		std::unique_ptr<Character> character;
		std::unique_ptr<AIController> controller;

		/// <summary>噴射を持たない機体（`thrusterJoint` が空）は nullptr のままです</summary>
		std::unique_ptr<ThrusterEffect> thruster;

		std::string machineId;

		/// <summary>場に出ているか。**Character 側の状態とは別物です**</summary>
		bool active = false;

		/// <summary>撃破されてから何フレーム経ったか</summary>
		int defeatedFrames = 0;
	};

	/// <summary>`active_` を作り直します。出入りがあったときだけ呼びます</summary>
	void RebuildActive();

	std::vector<Slot> slots_;

	/// <summary>場に出ている機体。毎フレーム作り直さないよう、出入りのたびに更新します</summary>
	std::vector<Character*> active_;

	Wiring wiring_;

	/// <summary>
	/// 撃破からプールへ戻すまでの猶予。
	/// </summary>
	/// <remarks>
	/// 機体の絵は撃破と同時に消えている（爆発の閃光に隠す）ので、見た目のために
	/// 待つ必要はありません。同じフレームのうちに他の処理が撃破済みの機体を
	/// 見終わるのを待つための間です。
	/// </remarks>
	int recycleDelayFrames_ = 20;

	/// <summary>種を機体ごとにずらして、同じ抽選で全員が揃って動かないようにする</summary>
	uint32_t nextSeed_ = 1234u;

	/// <summary>デバッグ用スポーンで、自機の何ユニット前に出すか</summary>
	float debugSpawnDistance_ = 25.0f;
};
