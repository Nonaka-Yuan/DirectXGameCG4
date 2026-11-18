#include "EffectComponent.h"

#include "EffectInstance.h"

using nlohmann::json;

namespace EwanEngine {

	//=============================================================================
	// EffectEmitter 部品
	//=============================================================================


	// ===== JSON から読む =====
	void EffectEmitterComponent::Load(const json& j) {
		effect = j.value("effect", effect);
		playOnStart = j.value("playOnStart", playOnStart);
		loop = j.value("loop", loop);
		destroyWhenDone = j.value("destroyWhenDone", destroyWhenDone);
		seed = j.value("seed", seed);
	}

	// ===== JSON に書く =====
	json EffectEmitterComponent::Save() const {
		return json{
			{ "effect", effect },
			{ "playOnStart", playOnStart },
			{ "loop", loop },
			{ "destroyWhenDone", destroyWhenDone },
			{ "seed", seed },
		};
	}
}
