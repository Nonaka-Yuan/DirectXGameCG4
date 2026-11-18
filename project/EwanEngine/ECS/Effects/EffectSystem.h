#pragma once
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "ECS/ISystem.h"
#include "EffectDrawer.h"
#include "ECS/Entity.h"
#include "Math/MyMath.h"

namespace EwanEngine {

	class EffectEmitterComponent;
	class EffectInstance;

	/// <summary>
	/// エフェクトを動かして描く（`EffectEmitter` 部品）。シーンの `"systems"` では **Render の後・UI の前**。
	/// </summary>
	/// <remarks>
	/// - **Update**（Controller）: 出す・やめる・やり直し・粒を進める。時間はエフェクトの `time` で選ぶ
	///   （"game" はゲームの時間・"ignoreHitStop" はヒットストップで止まらない・"unscaled" はスローも効かない）。
	///   エディタで止めている間は進めない。ファイルの書き換えを見て、変わったら頭からやり直す。
	/// - **Draw**（View）: 粒を読んで、描き方（sprite・ring・model・ribbon）ごとにまとめて描く（半透明は奥から、加算は絵ごとに）。粒の値は書き換えない。
	///   Render が描いた後の HDR の絵に、深さを見て（書かずに）描く。カメラは Render が最後に使ったもの。
	/// - 粒の場所はゲームのロジックから読まない（見た目だけ）。
	/// </remarks>
	class EffectSystem : public ISystem {
	public:
		// --- 作る・壊す ---
		EffectSystem();
		~EffectSystem() override;

		// --- 更新と描画 ---
		void Update(World& world) override;
		void Draw(World& world) override;
		/// <summary>止めている間も回す（ファイルの読み直しとやり直しのため）。粒は進めない</summary>
		bool RunsWhileStopped() const override { return true; }

		// --- 数を読む（窓口用） ---
		/// <summary>前の描画で描いた物の数（板・輪・モデルは1つずつ、帯は1本で1つ）（窓口の effect.stats 用）</summary>
		int GetLastDrawn() const { return lastDrawn_; }
		/// <summary>エンティティが消えた後、粒が寿命を終えるのを待っているエフェクトの数</summary>
		int GetOrphanCount() const { return static_cast<int>(orphans_.size()); }
		/// <summary>GPU で生きている粒の数（GPU から読むので少し遅れる）</summary>
		uint32_t GetGpuAlive() const { return drawer_.GetGpuAlive(); }

		// --- C# と窓口から出す ---
		/// <summary>名前のエフェクトを今すぐ出す（C# の Effect.Play・窓口の effect.play）。終わったら消えるエンティティを作り、その番号を返す</summary>
		static EntityId Play(World& world, const std::string& effect, const MyMath::Vector3& position, const MyMath::Quaternion& rotation);

	private:
		// --- 内部の道具 ---
		void Start(Entity& entity, EffectEmitterComponent& emitter);

		// --- 持っている物 ---
		/// <summary>動いているエフェクトと、そのエンティティの最後のワールド行列（次の更新で、エンティティが消えていたら残り物にする）</summary>
		struct Tracked {
			std::shared_ptr<EffectInstance> instance;
			MyMath::Matrix4x4 frame;
		};
		std::unordered_map<EntityId, Tracked> tracked_;
		/// <summary>エンティティが消えた後も、出ている粒が寿命を終えるまで動かす物（新しくは出さない）</summary>
		using Orphan = Tracked;
		std::vector<Orphan> orphans_;
		/// <summary>描く役（絵とモデルを持つ）</summary>
		EffectDrawer drawer_;
		std::unordered_set<std::string> reported_;
		int pollCounter_ = 0;
		int lastDrawn_ = 0;
	};
}
