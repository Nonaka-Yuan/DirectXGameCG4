#pragma once
#include "GameContext.h"
#include "EwanEngine.h"

/// <summary>
/// タイトル。何か押すまではロゴだけ、押したらメニュー（スタート / プラクティス / やめる）。
/// </summary>
/// <remarks>
/// 2つの状態は同じ背景・同じ曲を共有するので、シーンは分けずに中の状態で持ちます。
/// 決定したら `SceneManager` に切り替えを頼むだけで、暗転と扉は遷移（`CockpitTransition`）の仕事です。
/// </remarks>
class TitleScene : public EwanEngine::IScene {
public:
	explicit TitleScene(GameContext& context) : context_(context) {}

	void Initialize() override;
	void Update() override;
	void Draw() override;

	const char* GetDebugName() const override { return "Title"; }

private:
	enum class State {
		/// <summary>何か押すまでメニューを出さない</summary>
		Attract,
		Menu,
	};

	void EnterMenu();

	/// <summary>今の状態の絵を並べます（Initialize でも呼び、入った直後の描画に前の画面の配置が残らないようにする）</summary>
	void ApplyUi();

	GameContext& context_;
	State state_ = State::Attract;

	/// <summary>今の状態に入ってからのフレーム。メニューが順に開く演出に使います</summary>
	int stateFrame_ = 0;
};
