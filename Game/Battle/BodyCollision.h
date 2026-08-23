#pragma once
#include "Math/MyMath.h"
#include <vector>

/// <summary>
/// 機体同士の押し合い。
/// </summary>
/// <remarks>
/// 重なったまま動けると、**ロック方向が毎フレーム反転してカメラが暴れます**
/// （2機の距離が0に近づくと、向きを決める atan2 の入力が微小になるため）。
/// 見た目の問題ではなく、操作できなくなる不具合なので押し離しています。
///
/// 判定は**円柱**です。水平の距離だけで重なりを見て、高さが離れていればすれ違います。
/// 球にすると、真上に浮いた相手にも水平の押し出しが出て、地上の相手を通り抜けたのか
/// 押しのけたのか分からない動きになります。
///
/// このファイルは描画にも Character にも依存しません。ゲームを起動せずに
/// `tests/body_test.cpp` で検証できる状態を保ってください。
/// </remarks>

/// <summary>押し合いの調整値</summary>
struct BodyCollisionParameters {
	/// <summary>機体1体の太さ（半径）。2体の合計より近づけません</summary>
	float radius = 3.0f;

	/// <summary>
	/// 高さがこれ以上離れていたら押し合いません（すれ違う）。
	/// </summary>
	/// <remarks>
	/// 座標は足元なので、これは「機体の背丈」に相当します。
	/// 小さくすると頭を踏めるようになり、大きくすると真上の相手にも押されます。
	/// </remarks>
	float height = 9.0f;

	/// <summary>
	/// 1フレームで重なりのどれだけを解消するか（1で完全に離す）。
	/// </summary>
	/// <remarks>
	/// 下げると柔らかく押し合いますが、**BDで突っ込むと押し出しが追いつかず
	/// 深く重なります**（重なりが速度と釣り合うところまで進む）。
	/// カメラの暴れを止めるのが目的なので、既定は完全に解消する1.0です。
	/// </remarks>
	float pushRate = 1.0f;

	/// <summary>
	/// 押し出しの反復回数。
	/// </summary>
	/// <remarks>
	/// 3体以上が団子になると、1回の解決で別の相手と重なり直します。
	/// 数フレームかけて解ける問題なので、多くしても2〜3で十分です。
	/// </remarks>
	int iterations = 2;
};

/// <summary>押し合いに参加する1体分</summary>
struct BodyCollisionEntry {
	/// <summary>入力：今の足元座標</summary>
	MyMath::Vector3 position{ 0.0f, 0.0f, 0.0f };

	/// <summary>
	/// 入力：押されて動くか。false なら壁のように振る舞います。
	/// </summary>
	/// <remarks>
	/// 相手側が全部引き受けるので、押し出す力が消えるわけではありません。
	/// </remarks>
	bool isMovable = true;

	/// <summary>出力：このフレームに動かすべき量（水平のみ）</summary>
	MyMath::Vector3 push{ 0.0f, 0.0f, 0.0f };
};

/// <summary>
/// 重なりを解消する押し出し量を求めます。
/// </summary>
/// <remarks>
/// `position` は書き換えません。結果は各 `push` に入るので、呼ぶ側が適用してください
/// （移動層は「誰に押されたのか」を知らないままにしておくためです）。
/// </remarks>
void ResolveBodyOverlaps(std::vector<BodyCollisionEntry>& bodies, const BodyCollisionParameters& parameters);
