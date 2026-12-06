#pragma once
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "Entity.h"
#include "GameClock.h"
#include "PostKicks.h"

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

		// --- 作る ---
		Entity& Create(std::string name);

		/// <summary>番号を決めて作る（再生を止めて、再生する前の写しへ戻すときだけ）。その番号が使われていたら止まる</summary>
		Entity& CreateWithId(EntityId id, std::string name);

		// --- 更新の状態・時間・ポストエフェクトの上乗せ ---
		/// <summary>
		/// ゲームを進めている更新か。エディタで止めている間（編集中・一時停止）は false で、
		/// `ISystem::RunsWhileStopped` のシステムだけが回る。そのシステムの中で「ゲームを進める処理」（アニメーションなど）はこれで分ける
		/// </summary>
		bool IsSimulating() const { return simulating_; }
		void SetSimulating(bool simulating) { simulating_ = simulating; }

		/// <summary>ゲームの時間（DeltaTime・スロー・ヒットストップ）。動く物は「毎秒の値 × Clock().DeltaTime()」で進める</summary>
		GameClock& Clock() { return clock_; }
		const GameClock& Clock() const { return clock_; }

		/// <summary>ポストエフェクトの一時的な上乗せ（C# の PostEffects.Kick）。見た目だけ。Clear で消える</summary>
		PostKicks& PostEffectKicks() { return postKicks_; }
		const PostKicks& PostEffectKicks() const { return postKicks_; }

		// --- 消す ---
		/// <summary>消す予約。同じ更新の中ではまだ見つかります</summary>
		void Destroy(EntityId id);

		void FlushDestroyed();

		/// <summary>全部すぐ消します（シーンの読み直し用）。番号の振り出しは戻しません</summary>
		void Clear();

		// --- 探す・回す ---
		Entity* Find(EntityId id) const;

		/// <summary>
		/// 名前で最初に見つかったもの（World に入っている順で最初）。シーンの JSON で親を名前で指すのに使います。
		/// 索引を引くだけなので、物が多くても速い
		/// </summary>
		Entity* FindByName(const std::string& name) const;

		/// <summary>
		/// 名前を変える（名前の索引も直す）。**名前を変えるのはここだけ**。
		/// 子の `parent` は書き換えない（それもするなら `Hierarchy::Rename`）
		/// </summary>
		void Rename(Entity& entity, std::string name);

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
			// 回し始めたときの数で止める（途中で Create すると配列が伸び、作り直されることもあるので、範囲 for にしない）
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
		/// <summary>名前 → その名前の物（World に入っている順）。同じ名前が2つあることもあるので並びで持つ</summary>
		std::unordered_map<std::string, std::vector<Entity*>> byName_;
		std::vector<EntityId> pendingDestroy_;
		EntityId nextId_ = 1;
		bool simulating_ = true;
		GameClock clock_;
		PostKicks postKicks_;
		// --- 名前の索引 ---
		/// <summary>`entity` を、今の名前の並びから外す</summary>
		void UnindexName(const Entity& entity);
		/// <summary>`name` の並びを、World の中の順で作り直す（名前を変えたとき）</summary>
		void RebuildNameIndex(const std::string& name);
	};
}
