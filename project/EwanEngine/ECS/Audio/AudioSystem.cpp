#include "AudioSystem.h"

#include "ECS/Components.h"
#include "ECS/World.h"

using nlohmann::json;

namespace EwanEngine {

	//=============================================================================
	// AudioSource 部品
	//=============================================================================


	// ===== JSON から読む =====
	void AudioSourceComponent::Load(const json& j) {
		sound = j.value("sound", sound);
		playOnStart = j.value("playOnStart", playOnStart);
		loop = j.value("loop", loop);
		volume = j.value("volume", volume);
		pitch = j.value("pitch", pitch);
		music = j.value("music", music);
		fadeSeconds = j.value("fadeSeconds", fadeSeconds);
		destroyWhenDone = j.value("destroyWhenDone", destroyWhenDone);
	}

	// ===== JSON に書く =====
	json AudioSourceComponent::Save() const {
		return json{
			{ "sound", sound },
			{ "playOnStart", playOnStart },
			{ "loop", loop },
			{ "volume", volume },
			{ "pitch", pitch },
			{ "music", music },
			{ "fadeSeconds", fadeSeconds },
			{ "destroyWhenDone", destroyWhenDone },
		};
	}

	//=============================================================================
	// Audio システム
	//=============================================================================


	// ===== 壊すときに繰り返しの音を止める =====
	AudioSystem::~AudioSystem() {
		// シーンの読み直し・スクリプトの入れ替えで壊されるとき、繰り返している音を残さない
		for (const auto& [id, handle] : loops_) { GameAudio::Stop(handle); }
	}

	// ===== 鳴らし始め・場所を合わせる =====
	void AudioSystem::Update(World& world) {
		// --- ゲームの状態を GameAudio へ渡す ---
		const GameClock& clock = world.Clock();
		const bool simulating = world.IsSimulating();
		GameAudio::SetWorldState(simulating, clock.TimeScale(), clock.FrameDelta());
		if (!simulating) { return; } // エディタで止めている間は鳴らし始めない

		// --- AudioSource ごとに鳴らす・付いて動く ---
		std::unordered_map<EntityId, GameAudio::Handle> loops;
		world.ForEach<TransformComponent, AudioSourceComponent>([&](Entity& entity, TransformComponent& transform, AudioSourceComponent& source) {
			if (!transform.runtime.computed) { return; } // まだ行列が無い
			auto& rt = source.runtime;
			const MyMath::Matrix4x4& m = transform.runtime.world;
			const MyMath::Vector3 position = { m.m[3][0], m.m[3][1], m.m[3][2] };

			if (!rt.started) {
				rt.started = true;
				if (source.playOnStart && !source.sound.empty()) {
					if (source.music) {
						GameAudio::PlayMusic(source.sound, source.fadeSeconds, source.volume);
					} else {
						GameAudio::PlayOptions options;
						options.hasPosition = true;
						options.position = position;
						options.volume = source.volume;
						options.pitch = source.pitch;
						options.forceLoop = source.loop;
						rt.handle = GameAudio::Play(source.sound, options);
					}
				}
			}

			if (rt.handle != 0 && GameAudio::IsPlaying(rt.handle)) {
				GameAudio::SetPosition(rt.handle, position);
				loops[entity.GetId()] = rt.handle;
			} else if (rt.handle != 0) {
				rt.handle = 0;
				if (source.destroyWhenDone) { world.Destroy(entity.GetId()); }
			}
		});

		// エンティティが消えた: 繰り返しの音は止める（1回だけの音は最後まで鳴らす）
		for (const auto& [id, handle] : loops_) {
			if (!loops.contains(id)) { GameAudio::StopIfLooping(handle); }
		}
		loops_ = std::move(loops);
	}
}
