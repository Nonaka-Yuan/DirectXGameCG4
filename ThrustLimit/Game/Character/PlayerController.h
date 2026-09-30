#pragma once
#include "IController.h"
#include "Input/Input.h"

/// <summary>
/// 操作説明をどちらの絵で出すか。
/// </summary>
/// <remarks>
/// **入力の生成そのものには一切使いません。** キーボードもパッドも同じ `InputCommand` に
/// 合流させる作りは変えていません。これは「今どちらを触っているか」を表示側へ伝えるためだけの値です。
/// </remarks>
enum class InputDevice {
	Keyboard,
	Gamepad,
};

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

	/// <summary>
	/// 最後に実際に入力があったデバイス。操作説明の絵を選ぶのに使います。
	/// </summary>
	/// <remarks>
	/// **どちらにも触っていないフレームでは前の値を保ちます。** 手を止めた瞬間に
	/// 絵が切り替わると、ただのちらつきになるためです。
	/// 起動直後はキーボードです（パッドが挿さっていない場合の既定）。
	/// </remarks>
	InputDevice GetLastDevice() const { return lastDevice_; }

	/// <summary>
	/// 入力を受け付けるか。false のあいだは空の `InputCommand` を出します。
	/// </summary>
	/// <remarks>
	/// 決着の後に操作を止めるためのものです。**機体そのものは動き続けます** —
	/// 技の硬直も落下も進むので、止めるのは「新しい指示」だけです。
	///
	/// 最後に触ったデバイスは止めているあいだも更新します。
	/// 操作説明の絵が決着の瞬間に切り替わると不自然なためです。
	/// </remarks>
	void SetEnabled(bool enabled) { isEnabled_ = enabled; }

private:
	/// <summary>キーボードから移動・ボタン入力を取り込みます。</summary>
	void ReadKeyboard();

	/// <summary>XInputパッドから移動・ボタン入力を取り込みます（接続時のみ）。</summary>
	void ReadGamePad();

	/// <summary>移動入力のダブルタップを検出して stepTrigger を立てます。</summary>
	void UpdateStepDetection();

	/// <summary>ジャンプ押下を単押し／2度押しに振り分けて jumpTrigger / boostDashTrigger を立てます。</summary>
	void UpdateJumpDetection();

	/// <summary>スティックの生値をデッドゾーン処理して -1〜1 に正規化します。</summary>
	static float NormalizeStick(SHORT value, SHORT deadZone);

	/// <summary>移動入力を4方向に量子化します（未入力は -1）。</summary>
	static int QuantizeDirection(const MyMath::Vector2& move);

	/// <summary>
	/// この `InputCommand` に何か入っているか（どちらのデバイスが動いたかの判定用）。
	/// </summary>
	/// <remarks>
	/// 移動はデッドゾーンを通す前の生の値で見ます。スティックをわずかに倒しただけでも
	/// 「パッドを触っている」と判断したいためです。
	/// </remarks>
	static bool HasAnyInput(const InputCommand& command);

	EwanEngine::Input* input_ = nullptr;
	int32_t padIndex_ = 0;

	/// <summary>操作説明の絵を選ぶための、最後に触ったデバイス</summary>
	InputDevice lastDevice_ = InputDevice::Keyboard;

	/// <summary>入力を受け付けるか。false なら空のコマンドを出す</summary>
	bool isEnabled_ = true;

	InputCommand command_;

	// --- ダブルタップ検出用 ---
	/// <summary>前フレームの入力方向</summary>
	int previousDirection_ = -1;
	/// <summary>直近に「入れ直された」方向</summary>
	int lastTapDirection_ = -1;
	/// <summary>直近のタップからの経過フレーム</summary>
	int framesSinceTap_ = 9999;

	/// <summary>
	/// ダブルタップで出したステップの方向。入れっぱなしのあいだステップを伸ばします。
	/// </summary>
	/// <remarks>
	/// ステップボタンで出した場合はボタンの押しっぱなしが伸ばす条件になるので、
	/// こちらはダブルタップ経路の専用です。-1 は「伸ばす対象なし」。
	/// </remarks>
	int stepHoldDirection_ = -1;

	/// <summary>
	/// 発火を保留しているジャンプ押下の経過フレーム。-1 なら保留なし。
	/// </summary>
	/// <remarks>
	/// 「2度押しならブースト、単押しならジャンプ」は、猶予が切れるまでどちらか確定しません。
	/// そのため1度目の押下はここで寝かせておき、猶予内に2度目が来ればブーストに化けさせ、
	/// 来なければジャンプとして出します。ブースト中も同じ扱いです（ここを素通しにすると、
	/// ブーストからブーストへ繋ごうとした2度押しの1度目が慣性ジャンプになってしまう）。
	/// </remarks>
	int pendingJumpFrames_ = -1;

	/// <summary>方向入力のダブルタップとみなす猶予フレーム</summary>
	static constexpr int kDoubleTapFrames = 16;

	/// <summary>
	/// ジャンプの2度押しとみなす猶予フレーム。
	/// </summary>
	/// <remarks>
	/// この値がそのまま単押しジャンプの入力遅延になります（12F = 約0.2秒）。
	/// 反応を優先したいなら下げてください。ブースト側の受付猶予も同時に狭まります。
	/// </remarks>
	static constexpr int kJumpDoubleTapFrames = 12;
	/// <summary>スティックの遊び（正規化後）</summary>
	static constexpr float kMoveDeadZone = 0.25f;
	/// <summary>トリガーを押下とみなすしきい値</summary>
	static constexpr BYTE kTriggerThreshold = 96;
};
