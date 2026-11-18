#include "EffectSystem.h"

#include "EffectAsset.h"
#include "EffectComponent.h"
#include "EffectInstance.h"
#include "ECS/Components.h"
#include "ECS/EditorView.h"
#include "ECS/Prefab.h"
#include "ECS/World.h"
#include "Base/Logger.h"

using MyMath::Vector3;

namespace EwanEngine {

	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		/// <summary>ファイルの書き換えを見る間隔（更新の回数。0.5 秒）</summary>
		constexpr int kPollInterval = 30;

		// ===== 乱数の種を混ぜる =====
		/// <summary>種を混ぜる（エンティティの番号と出した回数から）</summary>
		uint32_t MixSeed(uint64_t a, uint32_t b) {
			// 黄金比の定数で掛けて混ぜ、xorshift と掛け算でビットをよくかき回す（近い番号でも違う種になる）
			uint32_t h = static_cast<uint32_t>(a ^ (a >> 32)) * 0x9E3779B9u ^ (b * 0x85EBCA6Bu + 0x1234567u);
			h ^= h >> 16; h *= 0x7FEB352Du; h ^= h >> 15; h *= 0x846CA68Bu; h ^= h >> 16;
			return h == 0 ? 1u : h;
		}

		// ===== この更新で進めるフレーム数 =====
		/// <summary>この更新で進めるフレーム数（エフェクトの time の決まりで）</summary>
		float FramesThisUpdate(const World& world, const EffectAsset& asset) {
			const GameClock& clock = world.Clock();
			if (asset.time == "unscaled") { return clock.UnscaledDeltaTime() / GameClock::kFrameSeconds; }
			if (asset.time == "ignoreHitStop") { return clock.UnscaledDeltaTime() * clock.TimeScale() / GameClock::kFrameSeconds; }
			return clock.FrameDelta();
		}
	}

	//=============================================================================
	// 作る・壊す
	//=============================================================================


	// ===== 作る =====
	EffectSystem::EffectSystem() = default;

	// ===== 壊す =====
	EffectSystem::~EffectSystem() = default;

	//=============================================================================
	// 更新
	//=============================================================================


	// ===== エフェクトを頭から出す =====
	void EffectSystem::Start(Entity& entity, EffectEmitterComponent& emitter) {
		auto& rt = emitter.runtime;
		rt.instance.reset();
		rt.playingName = emitter.effect;
		rt.libraryVersion = EffectLibrary::Version();
		if (emitter.effect.empty()) { return; }
		std::shared_ptr<const EffectAsset> asset = EffectLibrary::Get(emitter.effect);
		if (!asset) { return; }
		const TransformComponent* transform = entity.Get<TransformComponent>();
		const uint32_t seed = emitter.seed != 0 ? MixSeed(emitter.seed, rt.plays) : MixSeed(entity.GetId(), rt.plays);
		++rt.plays;
		rt.instance = std::make_shared<EffectInstance>(asset, seed, transform->runtime.world);
		// 絵とモデルは描く前（ここ）で読んでおく（Draw では GPU の物を作らない）
		drawer_.Prepare(*asset);
	}

	// ===== 出す・やめる・粒を進める =====
	void EffectSystem::Update(World& world) {
		// --- ファイルの書き換えを見る ---
		// ファイルの書き換えを見る（手で JSON を直すと、動いているエフェクトがやり直しで変わる）
		if (++pollCounter_ >= kPollInterval) {
			pollCounter_ = 0;
			EffectLibrary::Poll();
		}
		const bool simulating = world.IsSimulating();
		std::unordered_map<EntityId, Tracked> tracked;

		// --- エミッターごとに出す・進める ---
		world.ForEach<TransformComponent, EffectEmitterComponent>([&](Entity& entity, TransformComponent& transform, EffectEmitterComponent& emitter) {
			if (!transform.runtime.computed) { return; } // まだ行列が無い（出した更新の Transform より前）
			auto& rt = emitter.runtime;

			// 名前が変わった・ファイルが読み直された → 動いていたなら頭から
			const bool changed = rt.playingName != emitter.effect || rt.libraryVersion != EffectLibrary::Version();
			if (changed && rt.instance) { Start(entity, emitter); }
			else if (changed) { rt.playingName = emitter.effect; rt.libraryVersion = EffectLibrary::Version(); }

			if (!simulating) { return; } // エディタで止めている間は出さない・進めない

			if (rt.requestStop) {
				rt.requestStop = false;
				if (rt.instance) { rt.instance->Stop(); }
			}
			if (rt.requestPlay || (!rt.started && emitter.playOnStart)) {
				rt.requestPlay = false;
				Start(entity, emitter);
			}
			rt.started = true;
			if (!rt.instance) {
				// 出せなかった（名前が無い）物を、終わったら消す決まりなら消す（残り続けないように）
				if (emitter.destroyWhenDone && !emitter.effect.empty() && !EffectLibrary::Get(emitter.effect)) { world.Destroy(entity.GetId()); }
				return;
			}

			EffectInstance& instance = *rt.instance;
			instance.Advance(FramesThisUpdate(world, instance.Asset()), transform.runtime.world);
			drawer_.CollectGpu(instance);
			tracked[entity.GetId()] = { rt.instance, transform.runtime.world };
			if (instance.HitLimit() && reported_.insert("limit:" + instance.Asset().name).second) {
				Log("[Effect] " + instance.Asset().name + ": more than " + std::to_string(EffectInstance::kMaxParticles) + " particles at once; extra ones are skipped\n");
			}
			if (!instance.IsFinished()) { return; }
			if (emitter.loop && !instance.IsStopping()) {
				Start(entity, emitter);
			} else {
				rt.instance.reset();
				if (emitter.destroyWhenDone) { world.Destroy(entity.GetId()); }
			}
		});

		// --- エンティティが消えたエフェクト（残り物）を進める ---
		// エンティティごと消えたエフェクト（弾が当たって消えた・C# の Destroy）は、新しく出すのをやめて、出ている粒を寿命まで動かす
		// （弾の尾が、弾の消えた瞬間に消えないように）。エディタで止めたら捨てる（停止で戻した世界に残らないように）
		if (!simulating) {
			orphans_.clear();
			// 動いているエフェクトが1つも無い＝停止で世界を戻した（一時停止なら残っている）。GPU の粒も捨てる
			bool anyPlaying = false;
			world.ForEach<EffectEmitterComponent>([&](Entity&, EffectEmitterComponent& emitter) { anyPlaying |= emitter.runtime.instance != nullptr; });
			if (!anyPlaying) { drawer_.ClearGpu(); }
		} else {
			for (auto& [id, t] : tracked_) {
				if (!tracked.contains(id) && !world.Find(id) && t.instance && !t.instance->IsFinished()) {
					t.instance->Stop();
					orphans_.push_back({ t.instance, t.frame });
				}
			}
			for (Orphan& orphan : orphans_) {
				orphan.instance->Advance(FramesThisUpdate(world, orphan.instance->Asset()), orphan.frame);
				drawer_.CollectGpu(*orphan.instance);
			}
			// std::erase_if は条件に合う要素を vector から全部消す（寿命を終えた残り物を捨てる）
			std::erase_if(orphans_, [](const Orphan& o) { return o.instance->IsFinished(); });
			// GPU の粒を進めるのは次の Draw（ここは「これだけ進める」を覚えるだけ）
			const GameClock& clock = world.Clock();
			const float unscaled = clock.UnscaledDeltaTime() / GameClock::kFrameSeconds;
			drawer_.EndGpuStep(clock.FrameDelta(), unscaled * clock.TimeScale(), unscaled);
		}
		tracked_ = std::move(tracked);
	}

	//=============================================================================
	// 描画
	//=============================================================================


	// ===== 粒を読んで描く =====
	void EffectSystem::Draw(World& world) {
		lastDrawn_ = 0;
		if (!EditorView::HasLastMatrices()) { return; } // Render がまだ一度も描いていない（カメラが無い）
		std::vector<const EffectInstance*> instances;
		world.ForEach<EffectEmitterComponent>([&](Entity&, EffectEmitterComponent& emitter) {
			if (emitter.runtime.instance) { instances.push_back(emitter.runtime.instance.get()); }
		});
		for (const Orphan& orphan : orphans_) { instances.push_back(orphan.instance.get()); }
		// Render が使ったのと同じカメラで、Render が描いた絵に重ねる
		lastDrawn_ = drawer_.Draw(instances, EffectCamera::FromMatrices(EditorView::GetLastView(), EditorView::GetLastProjection()));
	}

	//=============================================================================
	// C# と窓口から出す
	//=============================================================================


	// ===== 終わったら消えるエンティティでエフェクトを出す =====
	EntityId EffectSystem::Play(World& world, const std::string& effect, const Vector3& position, const MyMath::Quaternion& rotation) {
		Entity& entity = world.Create(Prefab::UniqueName(world, effect.empty() ? std::string("Effect") : effect));
		TransformComponent& transform = entity.Add<TransformComponent>();
		transform.position = position;
		transform.rotation = rotation;
		EffectEmitterComponent& emitter = entity.Add<EffectEmitterComponent>();
		emitter.effect = effect;
		emitter.playOnStart = true;
		emitter.destroyWhenDone = true;
		return entity.GetId();
	}
}
