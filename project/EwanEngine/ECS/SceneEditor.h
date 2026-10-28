#pragma once
#include "World.h"
#include <functional>
#include <vector>

namespace EwanEngine {

	/// <summary>
	/// 実行中に World を見て直す ImGui のパネル（エンティティの一覧＋インスペクタ）。
	/// </summary>
	/// <remarks>
	/// 値の書き換えはその場で効きます。**消す・付け外しは予約だけして、次の `ApplyPending` で実行します。**
	/// パネルを描くのは描画の後なので、その場で消すと、もう GPU に積んだ描画が消えたバッファを指してしまうためです。
	/// </remarks>
	class SceneEditor {
	public:
		/// <summary>保存・読み直しのボタンが押されたら呼ばれます</summary>
		struct Callbacks {
			std::function<void()> save;
			std::function<void()> reload;
		};

		void DrawImGui(World& world, const char* scenePath, const std::vector<std::string>& systemNames, const Callbacks& callbacks);

		/// <summary>予約した変更を World に当てます。更新の頭で呼んでください</summary>
		void ApplyPending(World& world);

	private:
		void DrawEntityList(World& world);
		void DrawInspector(World& world);

		EntityId selected_ = kInvalidEntity;
		std::vector<std::function<void(World&)>> pending_;
	};
}
