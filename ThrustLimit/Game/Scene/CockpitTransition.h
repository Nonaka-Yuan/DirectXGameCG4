#pragma once
#include "GameContext.h"
#include "EwanEngine.h"

/// <summary>
/// 戦闘へ入るときの遷移。Out で画面を暗くし、In でコックピットの扉が上下に開きます。
/// </summary>
/// <remarks>
/// 扉は真っ黒から始まるので、暗転との境目が見えません。
/// 結果からの「もう一度」は暗転を挟まず、扉だけにします（`fadeOut = false`）。
/// </remarks>
class CockpitTransition : public EwanEngine::ISceneTransition {
public:
	/// <param name="fadeOut">true なら暗転してから扉。false なら扉だけ（閉じた状態から）</param>
	CockpitTransition(GameContext& context, bool fadeOut);

	int GetFrames(Stage stage) const override;
	void Update(Stage stage, int frame) override;
	void OnCovered() override;
	void Draw(Stage stage, int frame) override;

private:
	GameContext& context_;
	bool fadeOut_;
};
