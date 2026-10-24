#pragma once
#include "Enemy.h"
#include "EnergyOrb.h"
#include "EnemyData.h"
#include "EwanEngine.h"
#include <array>
#include <memory>
#include <string>
#include <vector>

class Player;
class PlayerLevel;
class Stage;

/// <summary>
/// 敵の出現・更新・敵の弾・当たり判定（プレイヤーの弾と突進→敵、敵と敵の弾→プレイヤー）をまとめて持つ。
/// </summary>
/// <remarks>
/// ステージの enemies に置いた場所が画面に入ったら出す。一度出た（倒した・去った）ものは、
/// Reset するまで（プレイヤーがやり直すまで）もう出ない。
/// </remarks>
class EnemyManager {
public:
	void Initialize();

	/// <summary>ステージの置き場所から出し直す。敵と弾は全部消す</summary>
	void Reset(const Stage& stage);

	/// <summary>level はダメージ（弾・突進）を決め、倒した敵の経験値を受け取る</summary>
	void Update(const Stage& stage, Player& player, PlayerLevel& level, const EwanEngine::Camera& camera);

	/// <summary>敵の体を描く（不透明）</summary>
	void Draw(const EwanEngine::Camera& camera);

	/// <summary>敵の弾を描く（加算合成の光なので、プレイヤーなど不透明なものを全部描いたあとに呼ぶ）</summary>
	void DrawEffects(const EwanEngine::Camera& camera);

	void DrawImGui();

	/// <summary>ボスが出ていれば、その残りの体力の割合（0〜1）を入れて true</summary>
	bool GetBossHpRate(float& rate) const;

	/// <summary>ボスを倒したか（Reset で戻る）</summary>
	bool IsBossDefeated() const { return isBossDefeated_; }

	/// <summary>敵の種類名の一覧（エディタの選択肢に使う）</summary>
	std::vector<std::string> GetTypeNames() const { return table_.GetTypeNames(); }

private:
	/// <summary>ステージの置き場所1つ。出たかどうかを覚えておく</summary>
	struct Spawn {
		std::string type;
		MyMath::Vector2 position;
		bool hasSpawned = false;
	};

	struct Bullet {
		/// <summary>見た目（オレンジのエネルギー弾）</summary>
		EnergyOrb orb;
		MyMath::Vector2 position = { 0.0f, 0.0f };
		MyMath::Vector2 velocity = { 0.0f, 0.0f };
		int lifeTimer = 0;
		int damage = 1;
		bool IsActive() const { return lifeTimer > 0; }
	};

	/// <summary>画面に入った置き場所の敵を出す</summary>
	void SpawnEnemies(EnemyContext& context);
	/// <summary>敵が撃ちたい弾を空いている枠に出す</summary>
	void FireShots();
	void UpdateBullets(const Stage& stage);
	/// <summary>当たり判定をまとめて行う</summary>
	void ResolveHits(Player& player, const PlayerLevel& level);

	/// <summary>
	/// 敵を片付ける。すぐには捨てず、GPU が使い終わってから（次の描画の頭で）捨てる。
	/// </summary>
	/// <remarks>
	/// モデルのある敵は、Update の中でスキニングの命令をこのフレームの描画命令に積む。
	/// 同じフレームのうちに捨てると、命令がまだ使うリソースが消えて D3D12 のエラーになる
	/// （OBJECT_DELETED_WHILE_STILL_IN_USE。ボスを倒した瞬間に起きた）
	/// </remarks>
	void Retire(std::unique_ptr<Enemy> enemy);
	/// <summary>finished を満たす敵を enemies_ から外して Retire する</summary>
	template <typename Predicate>
	void RetireIf(Predicate finished);
	/// <summary>出ている敵を全部 Retire する</summary>
	void RetireAll();
	/// <summary>描画の頭で呼ぶ。GPU が使い終わった片付け待ちの敵を捨てる</summary>
	void ReleaseRetired();

	EnemyTable table_;
	std::vector<Spawn> spawns_;
	std::vector<std::unique_ptr<Enemy>> enemies_;

	/// <summary>片付け待ちの敵。drawsLeft 回の描画のあとで捨てる</summary>
	struct RetiredEnemy {
		std::unique_ptr<Enemy> enemy;
		int drawsLeft;
	};
	std::vector<RetiredEnemy> retired_;
	/// <summary>今フレームに敵が撃ちたい弾</summary>
	std::vector<EnemyShot> pendingShots_;
	/// <summary>敵1体分の攻撃の当たりを集める入れ物（毎フレーム作り直さないよう持っておく）</summary>
	std::vector<EnemyAttackBox> attackBoxes_;

	static constexpr size_t kMaxBullets = 32;
	std::array<Bullet, kMaxBullets> bullets_;

	std::unique_ptr<EwanEngine::Model> enemyModel_;
	/// <summary>敵の弾の見た目（ボス・flyer 共通のオレンジのエネルギー弾）</summary>
	EnergyOrb::Shared bulletVisual_;

	/// <summary>置き場所が画面の端からこれだけ外にあるうちに出す（画面の外から歩いて入ってくるように）</summary>
	float spawnMargin_ = 2.0f;
	/// <summary>敵が画面の端からこれだけ外に出たら消す（追ってこない敵を残し続けないように）</summary>
	float despawnMargin_ = 10.0f;
	/// <summary>敵の弾の大きさ（半径）</summary>
	float bulletRadius_ = 0.3f;
	/// <summary>敵の弾が飛ぶフレーム数</summary>
	int bulletLifeFrames_ = 240;

	bool isBossDefeated_ = false;
};
