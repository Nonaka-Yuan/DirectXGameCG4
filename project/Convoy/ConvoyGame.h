#pragma once
#include "EwanEngine.h"
#include "GameFonts.h"

/// <summary>
/// Convoy 本体。エンジン（`EwanEngine::Run`）に差し込まれて回ります。
/// </summary>
/// <remarks>
/// やることはシーンを登録して回すことだけです。画面ごとの処理は `Scene/` のシーンに書きます。
/// 複数のシーンで共有したい重いもの（読み込みに時間のかかるステージなど）ができたら、
/// ThrustLimit の `GameContext` のように共有の置き場所を作ってシーンへ参照で渡してください。
/// </remarks>
class ConvoyGame : public EwanEngine::IGame {
public:
	const wchar_t* GetTitle() const override { return L"ビーの謎"; }

	/// <summary>`Convoy/resources` を持つフォルダが作業ディレクトリになります</summary>
	const wchar_t* GetAssetFolder() const override { return L"Convoy"; }

	/// <summary>起動したらフルスクリーン（F11 でウィンドウに戻せる）</summary>
	bool StartsFullscreen() const override { return true; }

	void Initialize() override;
	void Finalize() override;
	void Update() override;
	void Draw() override { scenes_.Draw(); }
	void DrawImGui() override;
	bool WantsQuit() const override { return scenes_.WantsQuit(); }

private:
	/// <summary>文字のフォント。どのシーンでも使うのでゲームが持つ（シーンより先に作り、後に消す）</summary>
	GameFonts fonts_;
	EwanEngine::SceneManager scenes_;
};
