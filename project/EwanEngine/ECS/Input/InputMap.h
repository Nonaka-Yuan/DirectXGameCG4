#pragma once
#include <memory>
#include <string>
#include <vector>

#include "Math/MyMath.h"

namespace EwanEngine {

	//=============================================================================
	// InputControl（読める物1つ）
	//=============================================================================


	/// <summary>キー1つ・パッドのボタン1つ・スティック1本など、読める物1つ</summary>
	struct InputControl {
		enum class Kind { None, Key, PadButton, PadTrigger, PadStick } kind = Kind::None;
		/// <summary>Key: DIK_*、PadButton: XINPUT_GAMEPAD_*、PadTrigger / PadStick: 0 が左、1 が右</summary>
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
	/// 知らない名前はログに出して飛ばします。
	///
	/// **人間の入力（割り当て）と、AI も使う判定（doubleTap）の両方がこの1枚に入っています。**
	/// AI は bindings を使わず、actions の名前と判定だけを使います。
	/// </remarks>
	class InputMap {
	public:
		/// <summary>読めなければ nullptr（ログに理由）</summary>
		static std::shared_ptr<InputMap> Load(const std::string& path);

		const std::vector<InputActionDef>& GetActions() const { return actions_; }

		/// <summary>無ければ -1</summary>
		int FindIndex(const std::string& name) const;

	private:
		std::vector<InputActionDef> actions_;
	};

	//=============================================================================
	// デバイスから読む
	//=============================================================================


	/// <summary>デバイスから読みます。ボタンは押していれば true、2軸は長さ1までに丸めた値</summary>
	bool ReadButton(const InputBinding& binding, int padIndex);
	MyMath::Vector2 ReadAxis2(const InputBinding& binding, int padIndex);
}
