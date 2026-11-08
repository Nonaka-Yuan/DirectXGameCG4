#pragma once
#include "ECS/ISystem.h"

namespace EwanEngine {

	/// <summary>
	/// Collider どうしの当たりを調べ、`solid` どうしを押し離します（CPU だけ。描画を知らない）。
	/// </summary>
	/// <remarks>
	/// **順番: 動かすもの（Behaviours など）→ Transform → Collision → Camera。**
	/// ワールドの位置（Transform が作る）で判定するので Transform の後。押し離したら行列を作り直すので、
	/// 押された結果はそのフレームのうちに画面に出ます。
	///
	/// 1回の更新でやること:
	/// 1. 形を作る（Transform のワールド行列から）。
	/// 2. 当たりを調べる（押す前の位置で。めり込みの深さが分かる）→ 各 Collider の `runtime.hits` に入れる。
	/// 3. `solid` どうしを押し離す（固定の回数だけ繰り返す。3体以上の団子は数フレームかけて解ける）。
	/// 4. 前の判定と比べて Enter / Stay / Exit を付ける。
	///
	/// 当たりを読むのは次の更新の Behaviours（C# の OnHitEnter など）。**反応は1フレーム後**になりますが、
	/// 毎回同じ順で決まるので、同じ入力なら同じ結果です。
	/// 組は全部の組み合わせを調べます（囲む箱で先に絞る）。数百体を超えて重くなったら、空間を区切る方式に替えます。
	///
	/// エディタで止めている間は 1. の形だけを作ります（線で見る・形をいじると線が付いてくる）。当たり・押し離し・Enter / Exit はしない。
	/// </remarks>
	class CollisionSystem : public ISystem {
	public:
		void Update(World& world) override;
		bool RunsWhileStopped() const override { return true; }
	};
}
