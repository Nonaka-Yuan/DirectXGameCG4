#pragma once
#include <array>

#include "Math/MyMath.h"

/// 当たり判定の形どうしの「重なっているか・どちら向きにどれだけ」。ECS にも描画にも依存しない計算だけ。
///
/// 形は2つにまとめてあります。
/// - **カプセル**: 線分＋半径。球は線分の長さが0のカプセル（素早い球の「前のフレームからの線分」もカプセルになる）。
/// - **箱**: 中心＋向き3本＋半分の大きさ。AABB は向きがワールドの X/Y/Z の箱（回転しないだけで、計算は OBB と同じ）。
/// 組み合わせは カプセル×カプセル・カプセル×箱・箱×箱 の3通りだけです。

namespace EwanEngine::Physics {

	//=============================================================================
	// 形
	//=============================================================================


	struct Shape {
		enum class Kind { Capsule, Box };
		Kind kind = Kind::Capsule;

		// --- カプセル（球は a == b） ---
		MyMath::Vector3 a = { 0.0f, 0.0f, 0.0f };
		MyMath::Vector3 b = { 0.0f, 0.0f, 0.0f };
		float radius = 0.5f;

		// --- 箱 ---
		MyMath::Vector3 center = { 0.0f, 0.0f, 0.0f };
		/// <summary>長さ1の向き（ローカルの X / Y / Z がワールドでどちらか）</summary>
		std::array<MyMath::Vector3, 3> axes = { { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } } };
		MyMath::Vector3 half = { 0.5f, 0.5f, 0.5f };

		/// <summary>全体を `delta` だけ動かす（押し出しのあと形を作り直さずに済ませる）</summary>
		void Translate(const MyMath::Vector3& delta);
	};

	//=============================================================================
	// 重なり
	//=============================================================================


	/// <summary>重なりの結果。`normal` は **A から B へ向かう**長さ1の向き（B を +normal、A を -normal に動かすと離れる）</summary>
	struct Contact {
		MyMath::Vector3 normal = { 0.0f, 1.0f, 0.0f };
		/// <summary>めり込みの深さ。`slop` で「触れているだけ」を拾ったときは 0 以下もある</summary>
		float depth = 0.0f;
		/// <summary>当たった位置（ワールド）。**だいたいの位置**です（火花を出す場所くらいに使う。挙動の根拠にしない）</summary>
		MyMath::Vector3 point = { 0.0f, 0.0f, 0.0f };
	};

	/// <summary>
	/// 重なっていれば true と結果。`slop` だけ離れていても「触れている」とみなします（押し離した直後も当たり続けるように）。
	/// </summary>
	/// <remarks>
	/// 計算は浮動小数点だけで、乱数も反復の打ち切りもない（回数は固定）ので、同じ入力なら必ず同じ結果です。
	/// </remarks>
	bool Intersect(const Shape& a, const Shape& b, Contact& out, float slop = 0.0f);

	/// <summary>形を囲む AABB（重なりそうな組を先に絞るため）</summary>
	MyMath::AABB Bounds(const Shape& shape);

	bool Overlaps(const MyMath::AABB& a, const MyMath::AABB& b, float slop = 0.0f);

	//=============================================================================
	// 光線
	//=============================================================================


	/// <summary>光線の当たり。`normal` は当たった面の外向き（長さ1）</summary>
	struct RayContact {
		float distance = 0.0f;
		MyMath::Vector3 normal = { 0.0f, 1.0f, 0.0f };
	};

	/// <summary>
	/// 光線（`direction` は長さ1）が `maxDistance` までに形に当たるなら true。
	/// </summary>
	/// <remarks>始点が形の中なら距離 0・向きは光線の逆（面がどちらか決まらないため）</remarks>
	bool Raycast(const Shape& shape, const MyMath::Vector3& origin, const MyMath::Vector3& direction, float maxDistance, RayContact& out);
}
