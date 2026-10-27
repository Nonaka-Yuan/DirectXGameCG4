#pragma once
#include "Enemy.h"
#include "../EnergyOrb.h"
#include <array>

/// <summary>
/// ボス（変形しない大型。プレイヤーの人型の2倍の大きさ）。
/// </summary>
/// <remarks>
/// 歩いて近づき → 間合いに入ったら近接攻撃、入らなければ狙い撃ちか叩きつけ → 隙 → また歩く、を繰り返す。
/// - 近接攻撃は人型の頭の高さを振るので、背の低い乗り物ならくぐれる
/// - 叩きつけは跳び上がってプレイヤーの真上から落ち、着地で左右に衝撃波を出す。
///   衝撃波は乗り物の背より高いので、人型でジャンプしないと避けられない（乗り物のままでいる強さへの答え）
/// - 撃つのと叩きつけは交互（slamEvery）。プレイヤーが乗り物なら叩きつけを優先する
/// - 段差に当たったり、プレイヤーが上の足場にいたりするとジャンプして追う
/// - 体力が半分を切ると、弾が扇に広がり、溜め・隙・歩く時間が短くなる
/// 予兆の色: 近接の溜めは橙、撃つ溜めは黄、叩きつけの溜めは赤で点滅する。叩きつけの落下地点には赤い印が出る。
/// モデルがあれば、近接は "melee"、撃つのは "shot"、叩きつけは "slam" のクリップを、技の区切りに合わせた速さで流す。
/// </remarks>
class BossEnemy : public Enemy {
public:
	BossEnemy();

	void OnSpawn(const EnemyContext& context) override;
	void Update(EnemyContext& context) override;
	void DrawExtra(EwanEngine::Model& model, const EwanEngine::Camera& camera) override;
	void DrawEffects(const EwanEngine::Camera& camera) override;
	void CollectAttackBoxes(std::vector<EnemyAttackBox>& out) const override;

private:
	enum class State {
		/// <summary>出てきて身構えている</summary>
		kIntro,
		/// <summary>歩いて近づく</summary>
		kWalk,
		/// <summary>近接攻撃の溜め</summary>
		kMeleeWindup,
		/// <summary>近接攻撃の当たりが出ている</summary>
		kMeleeActive,
		/// <summary>撃つ前の溜め</summary>
		kShotWindup,
		/// <summary>叩きつけの溜め（身をかがめる）</summary>
		kSlamWindup,
		/// <summary>跳び上がる</summary>
		kSlamRise,
		/// <summary>空中でプレイヤーの真上へ寄る</summary>
		kSlamTrack,
		/// <summary>真上で止まる（落ちる直前）</summary>
		kSlamHang,
		/// <summary>落ちる。着地で衝撃波</summary>
		kSlamFall,
		/// <summary>攻撃のあとの隙</summary>
		kRecover,
	};

	/// <summary>地面を左右へ這う衝撃波。position は当たりの中心。見た目はプレイヤーの弾と同じエネルギー弾の赤</summary>
	struct Shockwave {
		EnergyOrb orb;
		MyMath::Vector2 position = { 0.0f, 0.0f };
		/// <summary>這っている地面の高さ（足元）</summary>
		float groundY = 0.0f;
		/// <summary>-1（左）か +1（右）</summary>
		float direction = 1.0f;
		int lifeTimer = 0;
		bool IsActive() const { return lifeTimer > 0; }
	};

	/// <summary>どの攻撃のあとの隙か（隙のあいだに流すクリップが変わる）</summary>
	enum class RecoverKind {
		kMelee,
		kShot,
		kSlam,
	};

	void Enter(State state);

	/// <summary>
	/// 入った状態のクリップを流す（モデルがあるときだけ）。近接と撃つクリップは、
	/// 「当たりが出る・弾が出る」瞬間が状態の切り替わりにそろうよう、区間ごとに再生速度を変える
	/// </summary>
	void PlayStateClip();

	/// <summary>クリップの frames フレーム分を、ゲームの stateFrames フレームで流すときの再生速度</summary>
	static float ClipSpeed(int clipFrames, int stateFrames);

	/// <summary>体力が半分を切ったか</summary>
	bool IsAngry() const;
	/// <summary>溜め・隙などのフレーム数に、怒っているときの倍率をかける</summary>
	int ScaledFrames(int frames) const;

	/// <summary>歩き終わったときに、撃つか叩きつけるかを決めて始める</summary>
	void ChooseRangedAttack(const EnemyContext& context);

	/// <summary>プレイヤーの体の中心へ撃つ。怒っているときは扇に広げる</summary>
	void Fire(EnemyContext& context);

	/// <summary>近接攻撃の当たり（体の前、ボスの足元から meleeBottom〜meleeTop の高さ）</summary>
	void MeleeBox(MyMath::Vector2& center, MyMath::Vector2& halfSize) const;

	/// <summary>着地したところから左右へ衝撃波を出す</summary>
	void SpawnShockwaves();
	void UpdateShockwaves(const Stage& stage);

	/// <summary>真下の地面の高さ（落下地点の印を出す場所）。下に何も無ければ false</summary>
	bool FindGroundBelow(const Stage& stage, float& groundY) const;

	State state_ = State::kIntro;
	int timer_ = 0;
	/// <summary>隙の長さ。どの攻撃のあとかで変わる</summary>
	int recoverFrames_ = 0;
	RecoverKind recoverKind_ = RecoverKind::kShot;
	/// <summary>-1（左）か +1（右）。決めるときにプレイヤーの方を向く</summary>
	float facing_ = -1.0f;
	bool isGrounded_ = false;
	/// <summary>前のフレームに横でブロックに当たったか（段差を跳び越えるのに使う）</summary>
	bool wasBlocked_ = false;
	/// <summary>前に叩きつけてから撃った回数（slamEvery で叩きつけの番を決める）</summary>
	int shotsSinceSlam_ = 0;
	/// <summary>叩きつけで跳んだ高さ（足元）。ここから slamHeight 上まで跳ぶ</summary>
	float slamLaunchY_ = 0.0f;
	/// <summary>落下地点の印を出すか、その高さ</summary>
	bool hasSlamMarker_ = false;
	float slamMarkerY_ = 0.0f;

	std::array<Shockwave, 2> shockwaves_;

	/// <summary>近接攻撃の振り・落下地点の印の見た目</summary>
	EwanEngine::WorldTransform swingTransform_;
	EwanEngine::WorldTransform markerTransform_;
	EwanEngine::ObjectColor swingColor_;
	EwanEngine::ObjectColor markerColor_;
	/// <summary>衝撃波の見た目（プレイヤーの弾の EnergyOrb を赤くしたもの）</summary>
	EnergyOrb::Shared shockwaveVisual_;
};
