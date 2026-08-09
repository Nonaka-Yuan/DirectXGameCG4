#pragma once
#include "Math/MyMath.h"
#include <string>
#include <vector>

/// <summary>
/// 技を出す入力の種類。
/// </summary>
enum class ActionInput {
	Shot,     ///< メイン射撃
	Sub,      ///< サブ射撃
	Melee,    ///< 格闘
	Special,  ///< 特殊射撃
};

/// <summary>
/// 弾数の回復方式。
/// </summary>
enum class ReloadType {
	/// <summary>常時リロード。撃っていなくても一定間隔で1発ずつ戻る</summary>
	Constant,
	/// <summary>マガジン式。撃ち切ってからまとめて全弾戻る</summary>
	Magazine,
};

/// <summary>
/// 技をキャンセルして出せる行動。
/// </summary>
/// <remarks>
/// M2時点で存在するのは移動系だけです。射撃→射撃や格闘派生はM4・M5で足します。
/// </remarks>
enum class CancelTarget {
	Step,
	BoostDash,
};

/// <summary>
/// 発射される弾のパラメータ。
/// </summary>
struct BulletSpec {
	/// <summary>1フレームあたりの進行距離</summary>
	float speed = 3.5f;
	/// <summary>寿命。これを過ぎると消える</summary>
	int lifeFrames = 120;
	/// <summary>当たり判定の半径（M3で使用。M2では描画サイズにのみ影響）</summary>
	float radius = 0.8f;
	/// <summary>機体ローカルでの発射位置。x:右 y:上 z:前</summary>
	MyMath::Vector3 muzzleOffset = { 0.0f, 4.0f, 1.5f };
	/// <summary>1フレームあたり進行方向を目標へ寄せる率。0で完全な直進</summary>
	float homing = 0.02f;
};

/// <summary>
/// 技1つ分のフレームデータ。
/// </summary>
/// <remarks>
/// ここに書かれた数値が挙動の唯一の真実です。アニメーションのタイムラインに
/// 発生や硬直を紐づけると、モーションを差し替えるたびにゲームが壊れます。
/// 時間はすべて60fps基準の整数フレームで、秒は一切使いません。
/// </remarks>
struct ActionData {
	std::string name;
	ActionInput input = ActionInput::Shot;

	// --- フレーム ---
	/// <summary>発生。入力から弾が出るまで</summary>
	int startup = 12;
	/// <summary>持続。弾が出ているフレーム数</summary>
	int active = 1;
	/// <summary>硬直。持続の後、行動できない時間</summary>
	int recovery = 30;

	/// <summary>技中に移動入力を受け付けるか</summary>
	bool canMove = false;

	// --- 弾数 ---
	int ammoMax = 8;
	/// <summary>1発戻るまで（Constant）／全弾戻るまで（Magazine）のフレーム数</summary>
	int reloadFrames = 180;
	ReloadType reloadType = ReloadType::Constant;

	// --- キャンセル ---
	/// <summary>技開始から数えて、このフレーム以降キャンセル可能になる</summary>
	int cancelFrom = 14;
	/// <summary>キャンセルして出せる行動。空ならキャンセル不可</summary>
	std::vector<CancelTarget> cancelInto;

	BulletSpec bullet;

	// --- 被弾側に与えるもの ---
	float damage = 75.0f;
	float downValue = 2.0f;

	/// <summary>
	/// 当てたときに強制する反応。
	/// </summary>
	/// <remarks>
	/// よろけ指定でも、相手のダウン値が上限に達していれば強制ダウンに昇格します。
	/// 判断するのは受け側（Status）なので、ここはあくまで技側の希望です。
	/// </remarks>
	bool causesDown = false;

	/// <summary>キャンセルしなかった場合の総フレーム数</summary>
	int TotalFrames() const { return startup + active + recovery; }

	/// <summary>指定のキャンセル先が許可されているか</summary>
	bool CanCancelInto(CancelTarget target) const;
};
