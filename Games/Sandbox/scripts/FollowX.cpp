#include "FollowX.h"

EW_REGISTER_SCRIPT(FollowX);

// ===== 更新 =====
void FollowX::Update() {
	const Entity followed = GetWorld().Find(target);
	if (!followed) { return; }
	const float x = followed.GetTransform().position.x;
	Transform t = GetTransform();
	if (t.position.x == x) { return; }
	t.position.x = x;
	SetTransform(t);
}
