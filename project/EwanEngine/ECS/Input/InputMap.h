#pragma once
#include <array>
#include <memory>
#include <string>
#include <vector>

#include "externals/nlohmann/json.hpp"

#include "Math/MyMath.h"

namespace EwanEngine {

	//=============================================================================
	// InputControl（読める物1つ）
	//=============================================================================


	/// <summary>キー1つ・パッドのボタン1つ・スティック1本など、読める物1つ</summary>
	struct InputControl {
		/// <summary>
		/// MouseAim: プレイヤーからカーソルの下の地面への向き（2軸）。エンティティの位置が要るので、値は PlayerInput が作る（ReadAxis2 は 0 を返す）
		/// </summary>
		enum class Kind { None, Key, PadButton, PadTrigger, PadStick, MouseAim, MouseButton } kind = Kind::None;
		/// <summary>Key: DIK_*、PadButton: XINPUT_GAMEPAD_*、PadTrigger / PadStick: 0 が左、1 が右、MouseAim: 0、MouseButton: 0 が左、1 が右、2 が中央</summary>
		int code = 0;

		bool IsValid() const { return kind != Kind::None; }
	};

	//=============================================================================
	// InputBinding（割り当て1つ）
	//=============================================================================


	/// <summary>
	/// 割り当て1つ。ボタンなら `control`、2軸なら `control`（スティック）か上下左右の4つ。
	/// </summary>
	struct InputBinding {
		InputControl control;
		InputControl up, down, left, right;
		bool isComposite = false;
	};

	//=============================================================================
	// InputActionDef（操作1つぶんの定義）
	//=============================================================================


	enum class InputActionType { Button, Axis2 };

	/// <summary>
	/// 操作1つぶんの定義（"Move" や "Jump"）。**名前も判定の猶予（秒）も JSON に書きます。**
	/// </summary>
	struct InputActionDef {
		std::string name;
		InputActionType type = InputActionType::Button;
		std::vector<InputBinding> bindings;
		/// <summary>
		/// 0 より大きいと、この秒数以内の2回目をダブルタップにします（JSON の `doubleTapSeconds`）。
		/// 2回目が来ないまま過ぎたら「単押し確定」が立ちます（2軸は同じ方向に入れ直したときだけ）。
		/// 人の手の速さの猶予なので、スロー・ヒットストップに左右されない時間で数えます
		/// </summary>
		float doubleTapSeconds = 0.0f;
	};

	//=============================================================================
	// InputMap（入力の割り当ての表）
	//=============================================================================


	/// <summary>
	/// 入力の割り当ての表（`resources/input/*.json`）。形はこう:
	/// </summary>
	/// <remarks>
	/// <code>
	/// { "actions": {
	///     "Move": { "type": "axis2", "bindings": [ { "up": "Key.W", "down": "Key.S", "left": "Key.A", "right": "Key.D" }, "Pad.LeftStick" ] },
	///     "Jump": { "type": "button", "bindings": [ "Key.Space", "Pad.A" ], "doubleTapSeconds": 0.2 }
	/// } }
	/// </code>
	/// 書ける名前は InputMap.cpp の表を見てください（Key.A〜Z、Key.Space、Pad.A、Pad.LT、Pad.DPadUp など）。
	/// 知らない名前・知らないキーは問題として出して飛ばします。操作はファイルに書いた順に並びます。
	///
	/// **人間の入力（割り当て）と、AI も使う判定（doubleTap）の両方がこの1枚に入っています。**
	/// AI は bindings を使わず、actions の名前と判定だけを使います。
	///
	/// ゲームの中では `InputMapLibrary` が同じファイルの表を1つにして配ります（書き換えたら差し替わる）。
	/// </remarks>
	class InputMap {
	public:
		// --- 読む ---
		/// <summary>ファイルから読む。読めなければ nullptr（理由は問題として出す）</summary>
		static std::shared_ptr<InputMap> Load(const std::string& path);
		/// <summary>
		/// JSON（ファイルの中身と同じ形）から作る。`where` は問題の頭に付ける場所（ファイルのパス）。
		/// `errors` を渡すと、知らない名前などを問題にせず、そこへ入れる（窓口の命令で断るため）
		/// </summary>
		static std::shared_ptr<InputMap> Parse(const nlohmann::ordered_json& root, const std::string& where, std::vector<std::string>* errors = nullptr);
		/// <summary>操作1つぶん（"actions" の中の1つ）を読む。`errors` は Parse と同じ</summary>
		static InputActionDef ParseAction(const std::string& name, const nlohmann::ordered_json& value, const std::string& where, std::vector<std::string>* errors = nullptr);

		// --- 書く ---
		/// <summary>ファイルに書く形（Load の逆）。操作は並びのまま</summary>
		nlohmann::ordered_json ToJson() const;
		/// <summary>操作1つぶんの形（"actions" の中の1つ）</summary>
		static nlohmann::ordered_json ActionToJson(const InputActionDef& def);

		// --- 引く ---
		const std::vector<InputActionDef>& GetActions() const { return actions_; }
		/// <summary>
		/// 書き換える用。**エディタや窓口の命令が持つ写しにだけ使う。**
		/// InputMapLibrary が配っている表を直接書き換えると、動いている InputCommand の状態と並びがずれる
		/// </summary>
		std::vector<InputActionDef>& EditActions() { return actions_; }

		/// <summary>無ければ -1</summary>
		int FindIndex(const std::string& name) const;

	private:
		std::vector<InputActionDef> actions_;
	};

	//=============================================================================
	// 名前と読む物
	//=============================================================================


	/// <summary>JSON に書く名前（"Key.Space"）→ 読む物。知らない名前なら Kind::None</summary>
	InputControl FindControl(const std::string& name);
	/// <summary>読む物 → JSON に書く名前。表に無ければ空</summary>
	std::string ControlName(const InputControl& control);
	/// <summary>2軸の1つぶんとして読める物か（スティックとマウスの狙い）。上下左右の4つに入れる物（キー・ボタン）は false</summary>
	bool IsAxisControl(const InputControl& control);
	/// <summary>
	/// この更新で押し始めた物を1つ探して、その名前を返す（無ければ空）。割り当てを「押して決める」ため。
	/// `sticks` が true ならスティック（大きく倒した瞬間）だけ、false ならスティック以外（キー・ボタン・トリガー）だけを見る。
	/// 表に載っている物だけを見る（拾った物は必ず JSON に書ける）
	/// </summary>
	std::string FindTriggeredControl(int padIndex, bool sticks);
	/// <summary>JSON に書ける名前の全部（名前順）。エディタの一覧と窓口の inputmap.list が使う</summary>
	const std::vector<std::string>& ControlNames();

	//=============================================================================
	// デバイスから読む
	//=============================================================================


	/// <summary>マウスのボタンを押しているか（0 が左、1 が右、2 が中央）</summary>
	struct MouseButtons {
		std::array<bool, 3> down{};
	};

	/// <summary>
	/// デバイスから読みます。ボタンは押していれば true、2軸は長さ1までに丸めた値。
	/// `mouse` を渡すと、マウスのボタンはその値を使います（ゲーム。絵の上で押し始めた物だけ）。省くと生の値（エディタの札）
	/// </summary>
	bool ReadButton(const InputBinding& binding, int padIndex, const MouseButtons* mouse = nullptr);
	MyMath::Vector2 ReadAxis2(const InputBinding& binding, int padIndex, const MouseButtons* mouse = nullptr);
}
