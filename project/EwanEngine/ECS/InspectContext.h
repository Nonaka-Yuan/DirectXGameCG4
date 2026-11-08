#pragma once

namespace EwanEngine {

	class World;
	class Entity;

	/// <summary>
	/// Inspector が部品の `Inspect()` を呼んでいる間の World と Entity（Debug だけ）。
	/// </summary>
	/// <remarks>
	/// `Inspect()` は引数を持たないので、シーンのほかの物を見たい欄（レイヤーを選ぶ・床にならない相手を知らせる）はここから取る。
	/// Inspector の外（窓口・JsonInspector だけの所）では nullptr。**読むだけにする**（構造の変更は予約して更新の頭で）。
	/// </remarks>
	namespace InspectContext {
		inline World* world = nullptr;
		inline Entity* entity = nullptr;

		/// <summary>この間だけ world / entity を入れる</summary>
		class Scope {
		public:
			Scope(World& w, Entity& e) : previousWorld_(world), previousEntity_(entity) {
				world = &w;
				entity = &e;
			}
			~Scope() {
				world = previousWorld_;
				entity = previousEntity_;
			}
			Scope(const Scope&) = delete;
			Scope& operator=(const Scope&) = delete;

		private:
			World* previousWorld_;
			Entity* previousEntity_;
		};
	}
}
