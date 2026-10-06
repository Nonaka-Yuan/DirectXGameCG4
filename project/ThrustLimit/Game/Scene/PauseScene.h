#pragma once
#include "GameContext.h"
#include "EwanEngine.h"

/// <summary>
/// ポーズ。戦闘（練習）の上に重ねます。**下の戦場は描くが動かしません。**
/// </summary>
/// <remarks>
/// 戻るときは外すだけ（`Pop`）。下のシーンを作り直さないので、どちらで遊んでいたかはそのまま残ります。
/// </remarks>
class PauseScene : public EwanEngine::IScene {
public:
	explicit PauseScene(GameContext& context) : context_(context) {}

	void Initialize() override;
	void Update() override;
	void Draw() override;

	bool DrawsBelow() const override { return true; }
	const char* GetDebugName() const override { return "Pause"; }

private:
	void ApplyUi();

	GameContext& context_;
};
