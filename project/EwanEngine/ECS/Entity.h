#pragma once
#include <cassert>
#include <cstdint>
#include <memory>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>

#include "IComponent.h"
#include "Registry.h"

namespace EwanEngine {

	/// <summary>エンティティの番号。0 は「無し」。消した番号は使い回しません</summary>
	using EntityId = uint64_t;
	inline constexpr EntityId kInvalidEntity = 0;

	/// <summary>
	/// ゲームの中の「もの」1つ。**番号と名前と、コンポーネントの入れ物でしかありません。**
	/// </summary>
	/// <remarks>
	/// 部品は `ComponentRegistry` の番号で見分けます（C++ の部品も C# の部品も同じ表）。
	/// 同じ種類のコンポーネントは1つだけ持てます。
	/// 中身の持ち方（今は番号ごとの map）は後で変えるかもしれないので、外からは
	/// `Add` / `Get` / `Has` / `Remove` と `World::ForEach` だけで触ってください。
	/// </remarks>
	class Entity {
	public:
		Entity(EntityId id, std::string name) : id_(id), name_(std::move(name)) {}

		// --- 番号と名前 ---
		EntityId GetId() const { return id_; }
		const std::string& GetName() const { return name_; }
		// 名前を変えるのは World::Rename（名前の索引も直す）。子の parent も直すなら Hierarchy::Rename

		// --- 部品（型で） ---
		/// <summary>付けます。もう付いていれば作り直さずに今のものを返します。**T は登録済みであること**</summary>
		template <class T>
		T& Add() {
			static_assert(std::is_base_of_v<IComponent, T>, "T は IComponent を継承してください");
			if (T* existing = Get<T>()) { return *existing; }
			const ComponentTypeId id = ComponentRegistry::IdOf<T>();
			assert(id != kInvalidComponentType && "ComponentRegistry に登録していない型です");
			auto component = std::make_unique<T>();
			T& ref = *component;
			AddRaw(id, std::move(component));
			return ref;
		}

		/// <summary>無ければ nullptr</summary>
		template <class T>
		T* Get() const { return static_cast<T*>(GetRaw(ComponentRegistry::IdOf<T>())); }

		template <class T>
		bool Has() const { return GetRaw(ComponentRegistry::IdOf<T>()) != nullptr; }

		template <class T>
		void Remove() { RemoveRaw(ComponentRegistry::IdOf<T>()); }

		// --- 部品（番号で） ---
		/// <summary>
		/// 番号で付け外しする版。シーンの読み込みとインスペクタ、C# の部品はこちら
		/// </summary>
		void AddRaw(ComponentTypeId id, std::unique_ptr<IComponent> component);
		void RemoveRaw(ComponentTypeId id);
		IComponent* GetRaw(ComponentTypeId id) const;

		/// <summary>付いている種類。付けた順（保存とインスペクタの並びがこの順になる）</summary>
		const std::vector<ComponentTypeId>& GetComponentTypes() const { return order_; }

		// --- 登録されていない部品 ---
		/// <summary>
		/// シーンの JSON に書いてあったが、登録されていない名前のコンポーネント（名前と中身そのまま）。
		/// </summary>
		/// <remarks>
		/// **保存したときに消えないよう、読んだまま持っておいて書き戻します。**
		/// 別のゲームの部品や、まだ作っていない部品を JSON に先に書いておいても、エディタの Save で失われません。
		/// どのシステムも見ないので、動きには何も効きません。
		/// </remarks>
		std::vector<std::pair<std::string, nlohmann::json>>& GetUnregistered() { return unregistered_; }
		const std::vector<std::pair<std::string, nlohmann::json>>& GetUnregistered() const { return unregistered_; }

		// --- プレハブの印 ---
		/// <summary>
		/// プレハブから作られたものの印（Prefab.h）。`prefab` が空なら、プレハブとは関係ない。
		/// </summary>
		/// <remarks>
		/// 親（プレハブの最初の1つ）は `root` が自分。子は `root` が親の番号で、**シーンの保存では書かない**
		/// （親の "prefab" から毎回作り直す。子で変えた値は親の "children" に違う所だけ書く）。
		/// </remarks>
		struct PrefabLink {
			std::string prefab;
			/// <summary>プレハブのファイルの中での名前（出すたびに名前は付け直すので、元の名前で引けるように）</summary>
			std::string localName;
			EntityId root = 0;
		};
		const PrefabLink& GetPrefabLink() const { return prefabLink_; }
		void SetPrefabLink(PrefabLink link) { prefabLink_ = std::move(link); }
		bool IsPrefabRoot() const { return !prefabLink_.prefab.empty() && prefabLink_.root == id_; }
		bool IsPrefabChild() const { return !prefabLink_.prefab.empty() && prefabLink_.root != id_; }

	private:
		friend class World; // 名前を変えられるのは World だけ（名前の索引とずれないように）
		void SetName(std::string name) { name_ = std::move(name); }

		EntityId id_;
		std::string name_;
		std::unordered_map<ComponentTypeId, std::unique_ptr<IComponent>> components_;
		std::vector<ComponentTypeId> order_;
		std::vector<std::pair<std::string, nlohmann::json>> unregistered_;
		PrefabLink prefabLink_;
	};
}
