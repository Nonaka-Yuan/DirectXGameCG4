#pragma once
#include <cstdint>
#include <memory>
#include <string>

#include "ECS/IComponent.h"

namespace EwanEngine {

	class EffectInstance;

	/// <summary>
	/// エフェクトを出す（`resources/effects/` の `effect` という名前のファイル）。場所と向きは同じエンティティの Transform。
	/// </summary>
	/// <remarks>
	/// - `playOnStart`: シーンが始まったら出す。`loop`: 終わったら頭からやり直す（たき火・ブースター）。
	/// - `destroyWhenDone`: 終わったらエンティティごと消す（C# の `Effect.Play` で出した物はこれが付く）。
	/// - `seed`: 乱数の種。0 ならエンティティの番号と出した回数から決める（同じシーン・同じ操作なら毎回同じ絵）。
	/// - **見た目だけ。** 粒の場所をゲームのロジックから読まない（当たる物はエンティティと Collider で作る）。
	/// - 動いている粒（runtime）は CPU の物だけ。描くのは Effects システム。
	/// </remarks>
	class EffectEmitterComponent : public IComponent {
	public:
		std::string effect;
		bool playOnStart = true;
		bool loop = false;
		bool destroyWhenDone = false;
		uint32_t seed = 0;

		struct Runtime {
			std::shared_ptr<EffectInstance> instance;
			/// <summary>今の instance を作ったときの名前と、表の読み直しの回数（変わったらやり直す）</summary>
			std::string playingName;
			uint32_t libraryVersion = 0;
			/// <summary>出した回数（種を変えるのに使う）</summary>
			uint32_t plays = 0;
			/// <summary>playOnStart を一度見たか</summary>
			bool started = false;
			/// <summary>窓口・C# からの頼み（次の更新で Effects が実行する）</summary>
			bool requestPlay = false;
			bool requestStop = false;
		} runtime;

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
	};
}
