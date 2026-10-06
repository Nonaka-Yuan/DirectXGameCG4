#pragma once
#include "GameContext.h"
#include "EwanEngine.h"

/// <summary>
/// 決着の後。しばらく戦場を動かして爆発を見せ、その後メニュー（もう一度 / タイトルへ）。
/// </summary>
class ResultScene : public EwanEngine::IScene {
public:
	explicit ResultScene(GameContext& context) : context_(context) {}

	void Initialize() override;
	void Update() override;
	void Draw() override;

	const char* GetDebugName() const override { return "Result"; }

private:
	enum class State {
		/// <summary>決着の直後。**戦場はまだ動いています**（爆発と飛んでいる弾を見せるため）</summary>
		Settle,
		/// <summary>メニュー。**戦場は止まっています**</summary>
		Menu,
	};

	/// <summary>決着後の暗転を1フレーム進めて、幕に反映します。今フレームに幕を描くかを返します</summary>
	bool AdvanceVeil();

	void ApplyBanner();

	GameContext& context_;
	State state_ = State::Settle;
	int stateFrame_ = 0;

	/// <summary>
	/// 決着してからの経過フレーム。暗転の濃さを決めます。
	/// </summary>
	/// <remarks>
	/// **`stateFrame_` とは別に持ちます。** 暗転は Settle で始まって Menu へ跨いで続くので、
	/// 状態が変わるたびに0へ戻る数え方では足りません。
	/// </remarks>
	int veilFrame_ = 0;

	/// <summary>このフレームに幕を描くか。濃さが0のあいだは描きません</summary>
	bool drawsVeil_ = false;
};
