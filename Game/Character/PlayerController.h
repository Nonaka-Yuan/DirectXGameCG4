#pragma once
#include "IController.h"
#include "Input/Input.h"

/// <summary>
/// キーボードとXInputパッドから InputCommand を生成するコントローラ。
/// </summary>
/// <remarks>
/// デバイス依存のコードはこのクラスだけに閉じ込めます。
/// Character 側からは Input シングルトンが見えない状態を保ってください。
/// </remarks>
class PlayerController : public IController {
public:
	void Initialize(int32_t padIndex = 0);

	void Update() override;

	const InputCommand& GetCommand() const override { return command_; }

private:
	/// <summary>キーボードから移動・ボタン入力を取り込みます。</summary>
	void ReadKeyboard();

	/// <summary>XInputパッドから移動・ボタン入力を取り込みます（接続時のみ）。</summary>
	void ReadGamePad();

	/// <summary>移動入力のダブルタップを検出して stepTrigger を立てます。</summary>
	void UpdateStepDetection();

	/// <summary>ジャンプの2度押しを検出して boostDashTrigger を立てます。</summary>
	void UpdateBoostDashDetection();

	/// <summary>スティックの生値をデッドゾーン処理して -1〜1 に正規化します。</summary>
	static float NormalizeStick(SHORT value, SHORT deadZone);

	/// <summary>移動入力を4方向に量子化します（未入力は -1）。</summary>
	static int QuantizeDirection(const MyMath::Vector2& move);

	EwanEngine::Input* input_ = nullptr;
	int32_t padIndex_ = 0;

	InputCommand command_;

	// --- ダブルタップ検出用 ---
	/// <summary>前フレームの入力方向</summary>
	int previousDirection_ = -1;
	/// <summary>直近に「入れ直された」方向</summary>
	int lastTapDirection_ = -1;
	/// <summary>直近のタップからの経過フレーム</summary>
	int framesSinceTap_ = 9999;
	/// <summary>直近のジャンプ押下からの経過フレーム</summary>
	int framesSinceJumpTap_ = 9999;

	/// <summary>ダブルタップとみなす猶予フレーム</summary>
	static constexpr int kDoubleTapFrames = 16;
	/// <summary>スティックの遊び（正規化後）</summary>
	static constexpr float kMoveDeadZone = 0.25f;
	/// <summary>トリガーを押下とみなすしきい値</summary>
	static constexpr BYTE kTriggerThreshold = 96;
};
