#pragma once
#include "EwanEngine.h"
#include <memory>
#include <string>
#include "../GameFonts.h"
#include "Menu.h"

/// <summary>
/// 結果の画面（クリア・ゲームオーバー）。ゲームの上に重ねて出し、後ろのゲームは止めたまま暗く見せる。
/// </summary>
/// <remarks>
/// クリア: 「STAGE CLEAR」と、そのときのレベル・かかった時間。選べるのは「タイトルへ」だけ。
/// ゲームオーバー: 「GAME OVER」。「リトライ」でやられたステージの開始位置から、「タイトルへ」でタイトルへ。
/// </remarks>
class ResultScene : public EwanEngine::IScene {
public:
	enum class Kind {
		kClear,
		kGameOver,
	};

	/// <summary>結果に出すことと、リトライで始め直す場所</summary>
	struct Info {
		Kind kind = Kind::kGameOver;
		/// <summary>そのときのレベル</summary>
		int level = 1;
		/// <summary>始めてからの時間（フレーム）</summary>
		int playFrames = 0;
		/// <summary>リトライで始めるステージ</summary>
		std::string retryStage;
		/// <summary>リトライで始めるときのレベル</summary>
		int retryLevel = 1;
	};

	ResultScene(GameFonts& fonts, const Info& info) : fonts_(fonts), info_(info) {}

	void Initialize() override;
	void Update() override;
	void Draw() override;

	/// <summary>後ろのゲームは止めたまま、描くのは続ける</summary>
	bool DrawsBelow() const override { return true; }

	const char* GetDebugName() const override { return "Result"; }

private:
	GameFonts& fonts_;
	Info info_;

	EwanEngine::Text heading_;
	/// <summary>レベルと時間（クリアのときだけ）</summary>
	EwanEngine::Text stats_;
	Menu menu_;

	uint32_t whiteTexture_ = 0;
	std::unique_ptr<EwanEngine::Sprite> shade_;
	/// <summary>見出しの上下の線</summary>
	std::unique_ptr<EwanEngine::Sprite> lineTop_;
	std::unique_ptr<EwanEngine::Sprite> lineBottom_;

	bool hasDecided_ = false;
};
