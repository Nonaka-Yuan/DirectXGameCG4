#pragma once
#include <array>
#include <vector>

#include <windows.h>
#include <wrl.h>
#include <XInput.h>
#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>

namespace EwanEngine {
	/// <summary>
	/// 入力管理クラス（キーボード、マウス、ゲームパッド対応）
	/// </summary>
	/// <remarks>
	/// シングルトンパターンを適用しています。
	/// </remarks>
	class Input {
	public:
		// --- パッドの種類と状態 ---
		/// <summary>
		/// 使用しているパッドの種類
		/// </summary>
		enum class PadType {
			DirectInput,
			XInput,
		};

		/// <summary>
		/// パッドの状態を保持する共用体
		/// </summary>
		union State {
			XINPUT_STATE xInput_;       /// <summary>XInput用ステート</summary>
			DIJOYSTATE2 directInput_;   /// <summary>DirectInput用ステート</summary>
		};

		/// <summary>
		/// 接続されているジョイスティックの情報をまとめた構造体
		/// </summary>
		struct Joystick {
			Microsoft::WRL::ComPtr<IDirectInputDevice8> device_; ///< <summary>DirectInput用デバイス</summary>
			int32_t deadZoneL_;      /// <summary>左スティックのデッドゾーン基準値</summary>
			int32_t deadZoneR_;      /// <summary>右スティックのデッドゾーン基準値</summary>
			PadType type_;           /// <summary>パッドの種類</summary>
			State state_;            /// <summary>現在のフレームの状態</summary>
			State statePre_;         /// <summary>前のフレームの状態</summary>
			int32_t port_;           /// <summary>XInput用のポート番号（0〜3、DirectInputの場合は-1）</summary>
		};

		// --- 初期化・更新 ---
		/// <summary>
		/// シングルトンインスタンスを取得します。
		/// </summary>
		/// <returns>Inputクラスのインスタンスポインタ</returns>
		static Input* GetInstance();

		/// <summary>
		/// 入力システムを初期化します。
		/// </summary>
		/// <param name="hInstance">アプリケーションインスタンスのハンドル</param>
		/// <param name="hwnd">対象となるウィンドウのハンドル</param>
		void Initialize(HINSTANCE hInstance, HWND hwnd);

		/// <summary>
		/// 入力情報の更新処理を行います。
		/// </summary>
		/// <remarks>
		/// 毎フレームの最初（Gameループの先頭など）に必ず呼び出してください。
		/// </remarks>
		void Update();

		// --- キーボード入力判定 ---

		/// <summary>
		/// 指定したキーが押されているか（押しっぱなし判定）を取得します。
		/// </summary>
		/// <param name="dikCode">DIK_ から始まるキーコード（例: DIK_SPACE）</param>
		/// <returns>押されている場合は true</returns>
		bool PushKey(BYTE dikCode);

		/// <summary>
		/// 指定したキーが押された瞬間か（トリガー判定）を取得します。
		/// </summary>
		/// <param name="dikCode">DIK_ から始まるキーコード（例: DIK_SPACE）</param>
		/// <returns>押された瞬間のみ true</returns>
		bool TriggerKey(BYTE dikCode);

		/// <summary>
		/// 指定したキーが離された瞬間かを取得します。
		/// </summary>
		/// <param name="dikCode">DIK_ から始まるキーコード（例: DIK_SPACE）</param>
		/// <returns>離された瞬間のみ true</returns>
		bool ReleaseKey(BYTE dikCode);

		/// <summary>
		/// どれか1つでもキーが押された瞬間かを取得します。
		/// </summary>
		/// <returns>いずれかのキーが押された瞬間のみ true</returns>
		/// <remarks>
		/// **「なにか押してください」のための判定です。** どのキーだったかは返しません。
		///
		/// 拾いたいキーを並べて書くと**必ず漏れます**。実際、タイトルで
		/// 「反応しないボタンがある」という形で出ました。全部を1度に見るのが正解です。
		///
		/// 押した瞬間だけ通すので、前の画面での押下を持ち越しません。
		/// </remarks>
		bool IsAnyKeyTriggered() const;

		/// <summary>
		/// パッドのボタンがどれか1つでも押された瞬間かを取得します。
		/// </summary>
		/// <param name="stickNo">パッドの番号</param>
		/// <returns>いずれかのボタンが押された瞬間のみ true</returns>
		/// <remarks>
		/// 十字キーとスティック押し込みも含みます。LT/RT はアナログなので、
		/// 踏み込みがしきい値を越えた瞬間だけ拾います。
		///
		/// **スティックの傾きは見ません。** 遊びの範囲の傾きや、
		/// 中央からわずかにずれたままのパッドで勝手に進んでしまうためです。
		/// </remarks>
		bool IsAnyGamepadButtonTriggered(int32_t stickNo = 0) const;

		/// <summary>
		/// キーボードとパッドのどちらでもよいので、何か押された瞬間かを取得します。
		/// </summary>
		/// <param name="stickNo">パッドの番号</param>
		/// <returns>どちらかで押された瞬間のみ true</returns>
		/// <remarks>
		/// どちらのデバイスで押したかを知りたい場合は、
		/// `IsAnyKeyTriggered` と `IsAnyGamepadButtonTriggered` を別々に呼んでください。
		/// </remarks>
		bool IsAnyInputTriggered(int32_t stickNo = 0) const;

		// --- マウス入力判定 ---

		/// <summary>
		/// 前フレームからのマウスの移動量を取得します。
		/// </summary>
		/// <returns>DIMOUSESTATE構造体（lX, lY に移動差分、lZ にホイール差分が入ります）</returns>
		DIMOUSESTATE GetMouseMove() const;

		/// <summary>
		/// 指定したマウスボタンが押されているか（押しっぱなし判定）を取得します。
		/// </summary>
		/// <param name="buttonNumber">ボタン番号（0:左ボタン, 1:右ボタン, 2:ホイールボタン）</param>
		/// <returns>押されている場合は true</returns>
		bool PushMouseButton(int buttonNumber) const;

		/// <summary>
		/// 指定したマウスボタンが押された瞬間か（クリック判定）を取得します。
		/// </summary>
		/// <param name="buttonNumber">ボタン番号（0:左ボタン, 1:右ボタン, 2:ホイールボタン）</param>
		/// <returns>押された瞬間のみ true</returns>
		bool TriggerMouseButton(int buttonNumber) const;

		/// <summary>
		/// 指定したマウスボタンが離された瞬間かを取得します。
		/// </summary>
		/// <param name="buttonNumber">ボタン番号（0:左ボタン, 1:右ボタン, 2:ホイールボタン）</param>
		/// <returns>離された瞬間のみ true</returns>
		bool ReleaseMouseButton(int buttonNumber) const;

		// --- ジョイスティック（パッド）入力判定 ---

		/// <summary>
		/// 現在のジョイスティック状態を取得します（DirectInput用）。
		/// </summary>
		/// <param name="stickNo">接続インデックス（0番〜）</param>
		/// <param name="out">状態を格納する構造体の参照</param>
		/// <returns>取得に成功した場合は true</returns>
		bool GetJoystickState(int32_t stickNo, DIJOYSTATE2& out) const;

		/// <summary>
		/// 前回のジョイスティック状態を取得します（DirectInput用）。
		/// </summary>
		/// <param name="stickNo">接続インデックス（0番〜）</param>
		/// <param name="out">状態を格納する構造体の参照</param>
		/// <returns>取得に成功した場合は true</returns>
		bool GetJoystickStatePrevious(int32_t stickNo, DIJOYSTATE2& out) const;

		/// <summary>
		/// 現在のジョイスティック状態を取得します（XInput用）。
		/// </summary>
		/// <param name="stickNo">接続インデックス（0番〜）</param>
		/// <param name="out">状態を格納する構造体の参照</param>
		/// <returns>取得に成功した場合は true</returns>
		bool GetJoystickState(int32_t stickNo, XINPUT_STATE& out) const;

		/// <summary>
		/// 前回のジョイスティック状態を取得します（XInput用）。
		/// </summary>
		/// <param name="stickNo">接続インデックス（0番〜）</param>
		/// <param name="out">状態を格納する構造体の参照</param>
		/// <returns>取得に成功した場合は true</returns>
		bool GetJoystickStatePrevious(int32_t stickNo, XINPUT_STATE& out) const;

		/// <summary>
		/// スティックのデッドゾーン（遊び）を設定します。
		/// </summary>
		/// <param name="stickNo">接続インデックス（0番〜）</param>
		/// <param name="deadZoneL">左スティックのデッドゾーン値</param>
		/// <param name="deadZoneR">右スティックのデッドゾーン値</param>
		void SetJoystickDeadZone(int32_t stickNo, int32_t deadZoneL, int32_t deadZoneR);

		/// <summary>
		/// 現在接続されているジョイスティック（パッド）の総数を取得します。
		/// </summary>
		/// <returns>接続数</returns>
		size_t GetNumberOfJoysticks() const;

	private:
		// --- シングルトン ---
		Input() = default;
		~Input() = default;
		Input(const Input&) = delete;
		Input& operator=(const Input&) = delete;

		// --- パッドを探す ---
		/// <summary>
		/// 接続されているパッドを検出してセットアップします。
		/// </summary>
		void SetupJoysticks();

		/// <summary>
		/// DirectInputのゲームパッド検出用コールバック関数
		/// </summary>
		static BOOL CALLBACK EnumJoysticksCallback(const DIDEVICEINSTANCE* pdidInstance, VOID* pContext) noexcept;

		// --- 持っている物 ---
		Microsoft::WRL::ComPtr<IDirectInput8> directInput;       /// <summary>DirectInputのルートオブジェクト</summary>
		Microsoft::WRL::ComPtr<IDirectInputDevice8> keyboard;    /// <summary>キーボードデバイス</summary>
		Microsoft::WRL::ComPtr<IDirectInputDevice8> mouse;       /// <summary>マウスデバイス</summary>

		std::vector<Joystick> joysticks;                         /// <summary>接続された全パッドの一覧</summary>

		std::array<BYTE, 256> key{};                             /// <summary>今フレームのキー状態配列</summary>
		std::array<BYTE, 256> keyPre{};                          /// <summary>前フレームのキー状態配列</summary>

		/// <summary>
		/// 前フレームにキーボードを読めなかったか（ウィンドウが前面に無い）。
		/// </summary>
		/// <remarks>
		/// **取り戻した最初のフレームでトリガーを出さないため**の印です。
		/// Alt+Tabで戻ってくると Alt が押されたままなので、これが無いと
		/// 「なにか押してください」がその瞬間に反応します。
		/// </remarks>
		bool isKeyboardLost_ = false;

		DIMOUSESTATE mouseState = {};                            /// <summary>今フレームのマウス状態</summary>
		DIMOUSESTATE mouseStatePre = {};                         /// <summary>前フレームのマウス状態</summary>

		HWND hwnd_ = nullptr;                                    /// <summary>アプリケーションのウィンドウハンドル</summary>
	};
}