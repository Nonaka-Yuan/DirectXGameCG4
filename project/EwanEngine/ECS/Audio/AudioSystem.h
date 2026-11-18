#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>

#include "GameAudio.h"
#include "ECS/Entity.h"
#include "ECS/IComponent.h"
#include "ECS/ISystem.h"

namespace EwanEngine {

	//=============================================================================
	// AudioSource 部品
	//=============================================================================


	/// <summary>
	/// シーンに置く音（`resources/sounds/` の `sound` という名前）。場所は同じエンティティの Transform で、動くと音も付いて動く。
	/// </summary>
	/// <remarks>
	/// - `loop` の音はエンティティが消えると止まる。1回だけの音は最後まで鳴る。
	/// - `music` なら BGM として鳴らす（前の曲からつなぐ・シーンが替わっても同じ曲なら続く）。エンティティが消えても止まらない。
	/// - `destroyWhenDone`: 鳴り終わったらエンティティごと消す。
	/// - 動かすのは Audio システム（シーンの `"systems"` では Effects の後）。
	/// </remarks>
	class AudioSourceComponent : public IComponent {
	public:
		std::string sound;
		bool playOnStart = true;
		bool loop = false;
		float volume = 1.0f;
		float pitch = 1.0f;
		bool music = false;
		float fadeSeconds = 1.0f;
		bool destroyWhenDone = false;

		struct Runtime {
			GameAudio::Handle handle = 0;
			bool started = false;
		} runtime;

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
	};

	//=============================================================================
	// Audio システム
	//=============================================================================


	/// <summary>
	/// AudioSource を鳴らし、ゲームの状態（止めているか・スロー・ヒットストップ）を GameAudio へ渡す。シーンの `"systems"` では Effects の後。
	/// </summary>
	class AudioSystem : public ISystem {
	public:
		~AudioSystem() override;
		void Update(World& world) override;
		/// <summary>止めている間も回す（音を止めるため）。鳴らし始めるのは動いている間だけ</summary>
		bool RunsWhileStopped() const override { return true; }

	private:
		/// <summary>繰り返している音（エンティティが消えたら止める）</summary>
		std::unordered_map<EntityId, GameAudio::Handle> loops_;
	};
}
