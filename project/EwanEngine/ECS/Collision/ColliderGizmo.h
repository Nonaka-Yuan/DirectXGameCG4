#pragma once
#include "ECS/ISystem.h"

namespace EwanEngine {

	/// <summary>
	/// 当たり判定の形を線で描きます（MVC の View。Collision が Update で作った形を読むだけ）。
	/// </summary>
	/// <remarks>
	/// シーンの `"systems"` に `"ColliderGizmo"` を並べると使えます（並び順はどこでもよい。線はエンジンがゲームの描画のあとにまとめて描く）。
	/// 見せるかどうかは `visible`（エディタの ECS パネルの "Show colliders"、窓口の `debug.colliders`）。
	/// シーンの読み直しでシステムは作り直されるので、切り替えはシステムではなくここ（static）に持つ。
	/// 色: 触れている = 赤、solid = 緑、すり抜ける = 水色。`enabled` が false の物は描かない。
	/// </remarks>
	class ColliderGizmoSystem : public ISystem {
	public:
		void Draw(World& world) override;

		static inline bool visible = false;
	};
}
