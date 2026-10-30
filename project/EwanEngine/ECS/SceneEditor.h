#pragma once
#include "AssetBrowser.h"
#include "World.h"
#include <functional>
#include <string>
#include <vector>

namespace EwanEngine {

	/// <summary>
	/// 実行中に World を見て直す ImGui のパネル。**Hierarchy（親子の木）・Inspector（選んだものの部品）・Assets（素材の一覧）** の3枚。
	/// </summary>
	/// <remarks>
	/// - 値の書き換え・作る・親を変える・名前を変えるは、その場で効きます。
	///   **消す・部品を外すは予約だけして、次の `ApplyPending` で実行します**（パネルを描くのは描画の後なので、
	///   その場で消すと、もう GPU に積んだ描画が消えた物を指してしまうため）。
	/// - Hierarchy の木は Transform の `parent`（名前）から作ります。ドラッグで親を変えると、画面の上の位置はそのまま（Hierarchy::SetParent）。
	/// - パネルの文字は ASCII だけ（ImGui のフォントは日本語を持たない）。
	/// - 3枚は、初めて出すときだけ "Engine" パネルと同じ場所に重ねて出します（その後は imgui.ini の配置のまま）。
	/// </remarks>
	class SceneEditor {
	public:
		struct Callbacks {
			std::function<void()> save;
			std::function<void()> reload;
			/// <summary>別のシーンを開く（保存していない変更は捨てる）</summary>
			std::function<void(const std::string& scenePath)> open;
		};

		void DrawImGui(World& world, const char* scenePath, const std::vector<std::string>& systemNames, const Callbacks& callbacks);

		/// <summary>予約した変更を World に当てます。更新の頭で呼んでください</summary>
		void ApplyPending(World& world);

		/// <summary>選ぶ（窓口の editor.select から。見た目を確かめるため）</summary>
		void Select(EntityId id) { selected_ = id; }
		EntityId GetSelected() const { return selected_; }
		/// <summary>次に描くときに、そのパネルのタブを前に出す（窓口の editor.focus から）</summary>
		void Focus(std::string panel) { focusRequest_ = std::move(panel); }

		/// <summary>アセットを置く（カメラが見ている地面に）。置いた親を返す。窓口からも使う</summary>
		Entity* Place(World& world, const AssetBrowser::Asset& asset);
		AssetBrowser& GetAssets() { return assets_; }

	private:
		void DrawHierarchy(World& world, const char* scenePath, const std::vector<std::string>& systemNames, const Callbacks& callbacks);
		void DrawHierarchyNode(World& world, Entity& entity);
		void DrawInspector(World& world);

		EntityId selected_ = kInvalidEntity;
		std::vector<std::function<void(World&)>> pending_;
		std::string focusRequest_;
		AssetBrowser assets_;
	};
}
