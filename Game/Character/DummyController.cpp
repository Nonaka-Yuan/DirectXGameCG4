#include "DummyController.h"

void DummyController::Initialize(bool strafe, int phaseOffsetFrames) {
	strafe_ = strafe;
	frame_ = phaseOffsetFrames;
	command_ = InputCommand{};
}

void DummyController::Update() {
	command_ = InputCommand{};
	++frame_;

	if (!strafe_) {
		return;
	}

	// kHalfCycleFrames ごとに左右を入れ替えるだけ
	int phase = (frame_ / kHalfCycleFrames) % 2;
	command_.move.x = (phase == 0) ? 1.0f : -1.0f;
}
