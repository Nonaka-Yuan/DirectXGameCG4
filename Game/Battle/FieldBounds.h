#pragma once
#include "Math/MyMath.h"

/// <summary>
/// フィールド制限（円形）。
/// </summary>
/// <remarks>
/// ステージの外へ出られないようにする拘束です。判定は**水平の距離だけ**で、高さは見ません。
/// 高度はブーストゲージが先に縛っています（`boostMax 100` / `riseCost 0.55` で約181フレーム、
/// `riseSpeed 0.32` なので上昇し切っても約58ユニット）。天井を別に置く必要は今のところありません。
///
/// 押し返すだけで、ダメージもペナルティもありません。壁に沿って滑ります。
///
/// このファイルは描画にも Character にも依存しません。ゲームを起動せずに
/// `tests/field_test.cpp` で検証できる状態を保ってください。
/// </remarks>

/// <summary>フィールド制限の調整値</summary>
struct FieldBoundsParameters {
	/// <summary>フィールドの中心（水平成分のみ使います）</summary>
	MyMath::Vector3 center{ 0.0f, 0.0f, 0.0f };

	/// <summary>
	/// フィールドの半径。地面に敷く赤いリングの位置と一致させてください。
	/// </summary>
	/// <remarks>
	/// BD速度は `0.72/frame` = 43ユニット/秒なので、220 だと直径の横断に約10秒かかります。
	/// </remarks>
	float radius = 220.0f;

	/// <summary>
	/// 機体1体の太さ（半径）。`BodyCollisionParameters::radius` と揃えてください。
	/// </summary>
	/// <remarks>
	/// これがあるので、機体の**中心**ではなく**体の外側**がリングに触れて止まります。
	/// 0 にすると機体が半分はみ出して見えます。
	/// </remarks>
	float characterRadius = 3.0f;

	/// <summary>
	/// 制限のどれだけ手前から `proximity` が立ち上がるか。
	/// </summary>
	/// <remarks>
	/// リングの濃さもHUDの警告もこの帯の中で変化します。
	/// BDで突っ込むと43ユニット/秒なので、45 なら約1秒の猶予になります。
	/// </remarks>
	float warnMargin = 45.0f;
};

/// <summary>1体分の判定結果</summary>
struct FieldBoundsResult {
	/// <summary>
	/// 出力：`Locomotion::Push` へ渡す補正量。はみ出していなければゼロです。
	/// </summary>
	MyMath::Vector3 push{ 0.0f, 0.0f, 0.0f };

	/// <summary>
	/// 出力：フィールドの中心を向く水平の単位ベクトル（＝制限面の内向き法線）。
	/// </summary>
	/// <remarks>
	/// `Locomotion::SlideVelocity` へ渡すと、外へ向かう速度成分だけが消えて壁に沿って滑ります。
	/// 押し戻しだけだと速度が外を向いたまま残り、**機体が外を向いたまま横滑りします**
	/// （向きは速度から決めているため）。
	/// 中心にぴったり重なっているときは方向が決まらないのでゼロを返します。
	/// </remarks>
	MyMath::Vector3 normal{ 0.0f, 0.0f, 0.0f };

	/// <summary>
	/// 出力：制限への近さ。0＝十分内側、1＝接触。
	/// </summary>
	/// <remarks>
	/// **演出はすべてこの1つの数から作ってください。** リングの濃さ、HUDの警告、音。
	/// ここを一本化しておかないと「リングは光っているのにHUDは黙っている」がいずれ必ず起きます。
	/// </remarks>
	float proximity = 0.0f;

	/// <summary>出力：制限に触れている（押し戻しが発生した）か</summary>
	bool touching = false;
};

/// <summary>
/// 1体分のフィールド制限を解決します。
/// </summary>
/// <param name="position">今の足元座標</param>
/// <param name="parameters">調整値</param>
/// <returns>押し戻し量・法線・近さ</returns>
FieldBoundsResult ResolveFieldBounds(const MyMath::Vector3& position, const FieldBoundsParameters& parameters);

/// <summary>
/// 点がフィールドの外に出ているかだけを返します（弾の消滅判定用）。
/// </summary>
/// <param name="position">判定する座標</param>
/// <param name="parameters">調整値</param>
/// <remarks>
/// 機体と違って弾には太さの猶予を与えません（`characterRadius` を使いません）。
/// リングを越えた瞬間に消えてほしいためです。
/// </remarks>
bool IsOutsideField(const MyMath::Vector3& position, const FieldBoundsParameters& parameters);
