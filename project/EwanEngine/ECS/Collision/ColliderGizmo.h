#pragma once
#include "ECS/ISystem.h"
#include "ECS/Entity.h"

namespace EwanEngine {

	/// <summary>
	/// 当たり判定の形を線で描きます（MVC の View。Collision が Update で作った形を読むだけ）。
	/// </summary>
	/// <remarks>
	/// シーンの `"systems"` に `"ColliderGizmo"` を並べると使えます（並び順はどこでもよい。線はエンジンがゲームの描画のあとにまとめて描く）。
	/// 見せるかどうかは `visible`（エディタの ECS パネルの "Show colliders"、窓口の `debug.colliders`）。
	/// シーンの読み直しでシステムは作り直されるので、切り替えはシステムではなくここ（static）に持つ。
	/// 色: 触れている = 赤、solid = 緑、すり抜ける = 水色。`enabled` が false の物は描かない。
	/// エディタで選んでいる物（`selected`）は、`visible` が false でも描く。
	/// 止めている間も Collision が形を作るので、編集中も見える。
	/// </remarks>
	class ColliderGizmoSystem : public ISystem {
	public:
		void Draw(World& world) override;

		/// <summary>全部の形を見せる（Hierarchy と Collider の Inspector の「当たり判定」、窓口の `debug.colliders`）</summary>
		static inline bool visible = false;
		/// <summary>エディタで選んでいる物。`visible` でなくてもこれだけは描く（エディタが毎フレーム入れる。無ければ kInvalidEntity）</summary>
		static inline EntityId selected = kInvalidEntity;
	};
}
