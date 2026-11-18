#pragma once
#include <string>
#include <vector>

#include "ECS/Entity.h"

namespace EwanEngine {
	class World;
}

/// ボタンを押したことを、C# の Behaviour が読むまで控えておく所（`OnUIAction`）。
///
/// 当たり判定と同じく「C# が取りに来る」形: UISystem が押されたことを控え、次の更新の Behaviours が
/// `GetUIActions` で読む（1フレーム遅れるが、毎回同じ順で決まる）。控えは UISystem の Update の頭で空にする。
/// 押した物から親へ順に、同じ控えを入れる（近くのスクリプトが受け取る。docs/design/ui_editor.md の ①）。

namespace EwanEngine::UIEvents {

	struct Action {
		std::string action;
		/// <summary>押したボタンのエンティティ</summary>
		EntityId source = kInvalidEntity;
	};

	/// <summary>`button` を押したことにする（`button` と、その親・祖先の全部へ控える）。届けた先の数を返す</summary>
	int Click(World& world, Entity& button, const std::string& action);

	/// <summary>`entity` に届いている控え（無ければ null）</summary>
	const std::vector<Action>* Get(const World& world, EntityId entity);

	/// <summary>`world` の控えを全部消す（UISystem の Update の頭と、UISystem を壊すとき）</summary>
	void Clear(const World& world);
}
