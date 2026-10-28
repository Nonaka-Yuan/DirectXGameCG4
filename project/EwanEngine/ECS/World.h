#pragma once
#include "Entity.h"
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace EwanEngine {

	/// <summary>
	/// エンティティを全部持つ入れ物（参考記事の EntityManager）。作る・探す・消す・まとめて回す。
	/// </summary>
	/// <remarks>
	/// **消すのは予約だけで、実際に消えるのは `FlushDestroyed` のとき**（シーンが1回の更新の最後に呼ぶ）。
	/// `ForEach` で回している途中に消しても、回している最中の配列が壊れません。
	/// </remarks>
	class World {
	public:
		World() = default;
		World(const World&) = delete;
		World& operator=(const World&) = delete;

		Entity& Create(std::string name);

		/// <summary>消す予約。同じ更新の中ではまだ見つかります</summary>
		void Destroy(EntityId id);

		void FlushDestroyed();

		/// <summary>全部すぐ消します（シーンの読み直し用）。番号の振り出しは戻しません</summary>
		void Clear();

		Entity* Find(EntityId id) const;

		/// <summary>名前で最初に見つかったもの。シーンの JSON で親を名前で指すのに使います</summary>
		Entity* FindByName(const std::string& name) const;

		/// <summary>作った順</summary>
		const std::vector<std::unique_ptr<Entity>>& GetEntities() const { return entities_; }

		/// <summary>
		/// `Ts` を全部持っているエンティティだけを回します。`fn(Entity&, Ts&...)`
		/// </summary>
		/// <remarks>
		/// システムはこれで「自分に関係のあるもの」だけを拾います。
		/// 回している途中に `Create` したものは、この回には入りません。
		/// </remarks>
		template <class... Ts, class Fn>
		void ForEach(Fn&& fn) {
			const size_t count = entities_.size();
			for (size_t i = 0; i < count; ++i) {
				Entity& entity = *entities_[i];
				if ((entity.Has<Ts>() && ...)) {
					fn(entity, *entity.Get<Ts>()...);
				}
			}
		}

	private:
		std::vector<std::unique_ptr<Entity>> entities_;
		std::unordered_map<EntityId, Entity*> byId_;
		std::vector<EntityId> pendingDestroy_;
		EntityId nextId_ = 1;
	};
}
