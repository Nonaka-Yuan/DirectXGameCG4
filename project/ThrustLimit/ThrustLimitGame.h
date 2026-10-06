#pragma once
#include "EwanEngine.h"
#include <memory>

struct GameContext;

/// <summary>
/// THRUST LIMIT 本体。エンジン（`EwanEngine::Run`）に差し込まれて回ります。
/// </summary>
/// <remarks>
/// 画面の流れ（タイトル → 戦闘 → 結果、ポーズ）はシーンに分かれています（`Game/Scene/*Scene`）。
/// ここがやるのは、共有の置き場所（`GameContext`）を用意して、シーンを登録することだけです。
/// </remarks>
class ThrustLimitGame : public EwanEngine::IGame {
public:
	ThrustLimitGame();
	~ThrustLimitGame() override;

	const wchar_t* GetTitle() const override { return L"THRUST LIMIT"; }
	const wchar_t* GetAssetFolder() const override { return L"ThrustLimit"; }

	void Initialize() override;
	void Finalize() override;
	void Update() override;
	void Draw() override;
	void DrawImGui() override;

	bool WantsQuit() const override { return scenes_.WantsQuit(); }

private:
	std::unique_ptr<GameContext> context_;

	/// <summary>**context_ より後に宣言します。** 先に壊れて、シーンが消えた context_ を触らないように</summary>
	EwanEngine::SceneManager scenes_;
};
