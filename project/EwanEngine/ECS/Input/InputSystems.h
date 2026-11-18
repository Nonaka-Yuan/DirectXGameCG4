#pragma once
#include "ECS/ISystem.h"

/// 入力の3段。**この順に回してください:** PlayerInput（と将来の AI）→ InputCommand → 使う側（CommandMove など）。
///
/// 入力元は生の値（押しているか・軸）を書くだけ、判定（押した瞬間・ダブルタップ）は InputCommand がまとめて作る、
/// と分けてあります。こうすると AI が書いた入力にも、人間とまったく同じ判定が掛かります。

namespace EwanEngine {

	//=============================================================================
	// PlayerInput システム
	//=============================================================================


	/// <summary>キーボードとパッドを読んで、同じエンティティの InputCommand の source に書きます</summary>
	class PlayerInputSystem : public ISystem {
	public:
		void Update(World& world) override;
	};

	//=============================================================================
	// InputCommand システム
	//=============================================================================


	/// <summary>source から down / pressed / doubleTap などを作り、source を空に戻します</summary>
	class InputCommandSystem : public ISystem {
	public:
		void Update(World& world) override;
	};

	//=============================================================================
	// CommandMove システム
	//=============================================================================


	/// <summary>InputCommand の2軸で Transform を動かします。Transform より前に回してください</summary>
	class CommandMoveSystem : public ISystem {
	public:
		void Update(World& world) override;
	};
}
