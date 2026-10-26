#include "InputDevice.h"
#include "EwanEngine.h"
#include <cmath>

using namespace EwanEngine;

namespace {
	/// <summary>スティックをどれだけ倒したらパッドで操作しているとみなすか</summary>
	constexpr float kStickThreshold = 0.5f;

	bool isUsingPad = false;
	bool isInitialized = false;
}

void InputDevice::Update() {
	Input* input = Input::GetInstance();
	XINPUT_STATE pad = {};
	const bool hasPad = input->GetJoystickState(0, pad);
	if (!isInitialized) {
		isUsingPad = hasPad;
		isInitialized = true;
	}

	if (input->IsAnyKeyTriggered()) {
		isUsingPad = false;
		return;
	}
	if (input->IsAnyGamepadButtonTriggered()) {
		isUsingPad = true;
		return;
	}
	// 移動はスティックだけで遊べるので、スティックを倒したときもパッドにする
	if (hasPad) {
		const float x = static_cast<float>(pad.Gamepad.sThumbLX) / 32768.0f;
		const float y = static_cast<float>(pad.Gamepad.sThumbLY) / 32768.0f;
		if (std::fabs(x) > kStickThreshold || std::fabs(y) > kStickThreshold) {
			isUsingPad = true;
		}
	}
}

bool InputDevice::IsUsingPad() {
	return isUsingPad;
}
