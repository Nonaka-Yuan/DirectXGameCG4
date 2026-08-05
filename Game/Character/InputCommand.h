#pragma once
#include "Math/MyMath.h"

/// <summary>
/// 抽象化された1フレーム分の入力。
/// </summary>
/// <remarks>
/// PlayerController（人間）と AIController（CPU）の両方がこの構造体だけを出力し、
/// Character は「誰が入れた入力か」を一切知らないまま同じ処理を行います。
/// この一方通行を守ることで、CPUとプレイヤーの挙動が乖離しなくなります。
/// </remarks>
struct InputCommand {
	/// <summary>移動入力（-1〜1に正規化済み。x:左右 y:前後）</summary>
	MyMath::Vector2 move = { 0.0f, 0.0f };

	/// <summary>カメラ操作入力（右スティック相当）</summary>
	MyMath::Vector2 look = { 0.0f, 0.0f };

	// --- 押しっぱなし判定 ---
	bool jump = false;
	bool shot = false;
	bool melee = false;
	bool sub = false;
	bool special = false;

	// --- 押した瞬間の判定 ---
	bool jumpTrigger = false;
	bool shotTrigger = false;
	bool meleeTrigger = false;
	bool subTrigger = false;
	bool specialTrigger = false;

	/// <summary>ステップ要求（方向のダブルタップ or ステップボタンから生成済み）</summary>
	bool stepTrigger = false;

	/// <summary>
	/// ブーストダッシュ要求（ジャンプボタンの2度押しから生成済み）。
	/// 単発のジャンプと区別することで、押し直しを慣性ジャンプに割り当てられる。
	/// </summary>
	bool boostDashTrigger = false;

	/// <summary>ロックオン切り替え要求（M1で使用）</summary>
	bool targetSwitchTrigger = false;

	/// <summary>移動入力が入っているか</summary>
	bool HasMoveInput() const { return move.x != 0.0f || move.y != 0.0f; }
};
