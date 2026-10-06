#pragma once
#include "GameContext.h"
#include "EwanEngine.h"

/// <summary>
/// 戦闘。決着がつくまで戦場を回します。練習（`Mode::Practice`）もこのシーンです。
/// </summary>
/// <remarks>
/// 戦場そのものは `GameContext` が持っています。**このシーンは入るたびに `Reset` するだけ**で、作り直しません。
/// </remarks>
class BattleScene : public EwanEngine::IScene {
public:
	BattleScene(GameContext& context, BattleWorld::Mode mode) : context_(context), mode_(mode) {}

	void Initialize() override;
	void Update() override;
	void Draw() override;

	/// <summary>ポーズから戻ったとき。下げていた音量を戻すだけで、**曲は頭から鳴り直しません**</summary>
	void OnUncovered() override;

	const char* GetDebugName() const override {
		return (mode_ == BattleWorld::Mode::Practice) ? "Practice" : "Battle";
	}

private:
	GameContext& context_;
	BattleWorld::Mode mode_;
};
