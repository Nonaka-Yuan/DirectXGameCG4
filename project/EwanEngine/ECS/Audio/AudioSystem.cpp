#include "AudioSystem.h"
#include "ECS/Components.h"
#include "ECS/World.h"

using nlohmann::json;

namespace EwanEngine {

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

	AudioSystem::~AudioSystem() {
		// シーンの読み直し・スクリプトの入れ替えで壊されるとき、繰り返している音を残さない
		for (const auto& [id, handle] : loops_) { GameAudio::Stop(handle); }
	}

	void AudioSystem::Update(World& world) {
		const GameClock& clock = world.Clock();
		const bool simulating = world.IsSimulating();
		GameAudio::SetWorldState(simulating, clock.TimeScale(), clock.FrameDelta());
		if (!simulating) { return; } // エディタで止めている間は鳴らし始めない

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
