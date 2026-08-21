#include "BattleHud.h"
#include "Game/Character/Character.h"
#include <algorithm>
#include <cfloat>
#include <cstdint>
#include <cmath>

using namespace EwanEngine;
using namespace MyMath;

namespace {
	constexpr float kScreenWidth = static_cast<float>(WinApp::kWindowWidth);
	constexpr float kScreenHeight = static_cast<float>(WinApp::kWindowHeight);

	const Vector4 kRedLockColor = { 1.0f, 0.25f, 0.25f, 1.0f };
	const Vector4 kGreenLockColor = { 0.35f, 1.0f, 0.5f, 1.0f };
	const Vector4 kSubMarkerColor = { 1.0f, 1.0f, 1.0f, 0.5f };
	const Vector4 kEdgeTargetColor = { 1.0f, 0.25f, 0.25f, 0.9f };
	const Vector4 kEdgeSubColor = { 1.0f, 0.85f, 0.3f, 0.75f };

	// ------------------------------------------------------------------
	// 仮の数字描画
	// ------------------------------------------------------------------
	// engine に文字を描く手段が無いので、7セグメント風に矩形を並べて数字を作ります。
	// 数字のスプライトシートを用意したら、DrawNumber の中身だけ差し替えれば
	// 呼び出し側（レイアウト）は触らずに済みます。

	/// <summary>7セグメントの各辺</summary>
	enum Segment : uint8_t {
		kSegTop = 1 << 0,
		kSegTopRight = 1 << 1,
		kSegBottomRight = 1 << 2,
		kSegBottom = 1 << 3,
		kSegBottomLeft = 1 << 4,
		kSegTopLeft = 1 << 5,
		kSegMiddle = 1 << 6,
	};

	/// <summary>0〜9で光らせる辺の組み合わせ</summary>
	constexpr uint8_t kDigitSegments[10] = {
		kSegTop | kSegTopRight | kSegBottomRight | kSegBottom | kSegBottomLeft | kSegTopLeft,             // 0
		kSegTopRight | kSegBottomRight,                                                                   // 1
		kSegTop | kSegTopRight | kSegMiddle | kSegBottomLeft | kSegBottom,                                // 2
		kSegTop | kSegTopRight | kSegMiddle | kSegBottomRight | kSegBottom,                               // 3
		kSegTopLeft | kSegMiddle | kSegTopRight | kSegBottomRight,                                        // 4
		kSegTop | kSegTopLeft | kSegMiddle | kSegBottomRight | kSegBottom,                                 // 5
		kSegTop | kSegTopLeft | kSegMiddle | kSegBottomLeft | kSegBottomRight | kSegBottom,                // 6
		kSegTop | kSegTopRight | kSegBottomRight,                                                          // 7
		kSegTop | kSegTopRight | kSegBottomRight | kSegBottom | kSegBottomLeft | kSegTopLeft | kSegMiddle, // 8
		kSegTop | kSegTopLeft | kSegTopRight | kSegMiddle | kSegBottomRight | kSegBottom,                  // 9
	};

	/// <summary>字の高さに対する各寸法の比。ここを触ると数字の太さと詰まりが変わります</summary>
	constexpr float kDigitWidthRate = 0.58f;     ///< 字の横幅
	constexpr float kDigitSpacingRate = 0.20f;   ///< 字と字の間隔
	constexpr float kDigitThicknessRate = 0.15f; ///< 辺の太さ
	constexpr float kDigitSlantRate = 0.14f;     ///< 上辺を右へ倒す量（EXVS風の斜体）

	float DigitWidth(float height) { return height * kDigitWidthRate; }

	/// <summary>字数ぶんの横幅。右揃えの位置決めに使います</summary>
	float NumberWidth(int digitCount, float height) {
		return digitCount * DigitWidth(height)
			+ (digitCount - 1) * height * kDigitSpacingRate
			+ height * kDigitSlantRate;
	}

	/// <summary>
	/// 字の中のローカル矩形を、斜体にした画面座標の四角形へ直します。
	/// </summary>
	/// <remarks>
	/// 下辺を基準に、上へ行くほど右へずらします。辺ごとにずらすので、
	/// 縦の辺も含めて全体が同じ角度で傾きます。
	/// </remarks>
	Quad DigitQuad(const Vector2& leftTop, float height, float x, float y, float width, float rectHeight) {
		float slant = height * kDigitSlantRate;
		auto screenX = [&](float localX, float localY) {
			return leftTop.x + localX + slant * (1.0f - localY / height);
		};

		Quad quad;
		quad.leftTop = { screenX(x, y), leftTop.y + y };
		quad.rightTop = { screenX(x + width, y), leftTop.y + y };
		quad.rightBottom = { screenX(x + width, y + rectHeight), leftTop.y + y + rectHeight };
		quad.leftBottom = { screenX(x, y + rectHeight), leftTop.y + y + rectHeight };
		return quad;
	}

	void DrawDigit(int digit, const Vector2& leftTop, float height, const Vector4& color) {
		auto* shapes = ShapeDrawer::GetInstance();

		float width = DigitWidth(height);
		float thickness = height * kDigitThicknessRate;
		float half = height * 0.5f;
		float halfThickness = thickness * 0.5f;
		// 縦の辺は横の辺と食い違わないように、半分の太さぶん詰める
		float verticalLength = half - thickness;

		uint8_t mask = kDigitSegments[digit];

		if (mask & kSegTop) {
			shapes->DrawQuad(DigitQuad(leftTop, height, halfThickness, 0.0f, width - thickness, thickness), color);
		}
		if (mask & kSegMiddle) {
			shapes->DrawQuad(DigitQuad(leftTop, height, halfThickness, half - halfThickness, width - thickness, thickness), color);
		}
		if (mask & kSegBottom) {
			shapes->DrawQuad(DigitQuad(leftTop, height, halfThickness, height - thickness, width - thickness, thickness), color);
		}
		if (mask & kSegTopLeft) {
			shapes->DrawQuad(DigitQuad(leftTop, height, 0.0f, halfThickness, thickness, verticalLength), color);
		}
		if (mask & kSegTopRight) {
			shapes->DrawQuad(DigitQuad(leftTop, height, width - thickness, halfThickness, thickness, verticalLength), color);
		}
		if (mask & kSegBottomLeft) {
			shapes->DrawQuad(DigitQuad(leftTop, height, 0.0f, half + halfThickness, thickness, verticalLength), color);
		}
		if (mask & kSegBottomRight) {
			shapes->DrawQuad(DigitQuad(leftTop, height, width - thickness, half + halfThickness, thickness, verticalLength), color);
		}
	}

	/// <summary>数を桁に分けます。負の数は0として扱います（HPも弾数も負にならない）。</summary>
	int SplitDigits(int value, int minDigits, int(&out)[6]) {
		value = (std::max)(value, 0);

		int count = 0;
		do {
			out[count++] = value % 10;
			value /= 10;
		} while (value > 0 && count < 6);

		// 上の桁が足りなければ0で埋める（弾数を "08" のように出すため）
		while (count < minDigits && count < 6) {
			out[count++] = 0;
		}
		return count;
	}

	/// <summary>左上を指定して数を描きます。</summary>
	void DrawNumber(int value, const Vector2& leftTop, float height, const Vector4& color, int minDigits = 1) {
		int digits[6];
		int count = SplitDigits(value, minDigits, digits);

		float pitch = DigitWidth(height) + height * kDigitSpacingRate;
		for (int i = 0; i < count; ++i) {
			// digits は下の桁から入っているので、右端から左へ置いていく
			float x = leftTop.x + (count - 1 - i) * pitch;
			DrawDigit(digits[i], { x, leftTop.y }, height, color);
		}
	}

	/// <summary>右端を指定して数を描きます。桁が増えても右端が動きません。</summary>
	void DrawNumberRightAligned(int value, const Vector2& rightTop, float height, const Vector4& color, int minDigits = 1) {
		int digits[6];
		int count = SplitDigits(value, minDigits, digits);
		DrawNumber(value, { rightTop.x - NumberWidth(count, height), rightTop.y }, height, color, minDigits);
	}

	/// <summary>表示用にHPを整数へ丸めます。1でも残っていれば1と出るように切り上げます。</summary>
	int ToDisplayHp(float hp) {
		return static_cast<int>(std::ceil((std::max)(hp, 0.0f)));
	}

	// ------------------------------------------------------------------
	// 仮レイアウト（1920x1080基準）
	// ------------------------------------------------------------------
	// Sprite で作り込む段階で全部差し替わる数字です。位置合わせはここだけを触ります。

	/// 自機まわり：左下
	constexpr float kPanelLeft = 60.0f;
	constexpr float kBarWidth = 460.0f;
	constexpr float kBarSkew = 14.0f;

	constexpr float kHpNumberTop = 866.0f;
	constexpr float kHpNumberHeight = 66.0f;
	constexpr float kHpBarTop = 948.0f;
	constexpr float kHpBarHeight = 26.0f;
	constexpr float kBoostBarTop = 984.0f;
	constexpr float kBoostBarHeight = 22.0f;
	constexpr float kDownBarTop = 1016.0f;
	constexpr float kDownBarHeight = 10.0f;

	/// 弾数：右下。行は下から上へ積む（メイン射撃が一番手前）
	constexpr float kAmmoRight = 1860.0f;
	constexpr float kAmmoBottom = 1020.0f;
	constexpr float kAmmoRowPitch = 78.0f;
	constexpr float kAmmoDigitHeight = 46.0f;
	constexpr float kAmmoGaugeWidth = 150.0f;
	constexpr float kAmmoGaugeHeight = 8.0f;
	constexpr float kAmmoGaugeGap = 10.0f;
	constexpr float kAmmoGaugeSkew = 5.0f;
	/// <summary>弾数は常に2桁で出す。1桁と2桁で幅が変わると並びが落ち着かない</summary>
	constexpr int kAmmoMinDigits = 2;

	/// 相手のHP：ロックオン枠の右上
	constexpr float kEnemyHpDigitHeight = 30.0f;
	constexpr float kEnemyHpSubDigitHeight = 20.0f;
	constexpr float kEnemyHpMargin = 8.0f;

	/// <summary>この割合を切ったらHPの表示を赤に寄せる</summary>
	constexpr float kHpDangerRate = 0.3f;

	const Vector4 kHpColor = { 0.35f, 0.95f, 0.55f, 0.95f };
	const Vector4 kHpDangerColor = { 1.0f, 0.35f, 0.3f, 0.95f };
	const Vector4 kDownColor = { 1.0f, 0.7f, 0.2f, 0.9f };
	const Vector4 kAmmoColor = { 1.0f, 1.0f, 1.0f, 0.95f };
	const Vector4 kAmmoEmptyColor = { 1.0f, 0.4f, 0.35f, 0.95f };
	const Vector4 kReloadColor = { 0.6f, 0.85f, 1.0f, 0.9f };
	const Vector4 kGaugeBackColor = { 0.0f, 0.0f, 0.0f, 0.5f };
	const Vector4 kEnemyHpSubColor = { 1.0f, 1.0f, 1.0f, 0.6f };

	/// <summary>ブーストは残量が減るほど色を寄せる（EXVSのオーバーヒート予告）</summary>
	Vector4 BoostColor(float rate) {
		if (rate <= 0.0f) { return { 1.0f, 0.2f, 0.2f, 0.9f }; }
		if (rate < 0.3f) { return { 1.0f, 0.6f, 0.1f, 0.9f }; }
		return { 0.3f, 0.8f, 1.0f, 0.9f };
	}
}

void BattleHud::Bracket::Initialize(uint32_t textureHandle) {
	for (auto& edge : edges) {
		edge = Sprite::Create(textureHandle, { 0.0f, 0.0f });
		edge->SetAnchorPoint({ 0.5f, 0.5f });
	}
}

void BattleHud::Bracket::Update(const Vector2& center, float size, float thickness, const Vector4& color) {
	float half = size * 0.5f;

	// 上・下・左・右の順に辺を並べる
	const Vector2 positions[4] = {
		{ center.x,        center.y - half },
		{ center.x,        center.y + half },
		{ center.x - half, center.y        },
		{ center.x + half, center.y        },
	};
	const Vector2 sizes[4] = {
		{ size,      thickness },
		{ size,      thickness },
		{ thickness, size      },
		{ thickness, size      },
	};

	for (int i = 0; i < 4; ++i) {
		edges[i]->SetPosition(positions[i]);
		edges[i]->SetSize(sizes[i]);
		edges[i]->SetColor(color);
		edges[i]->Update();
	}
}

void BattleHud::Bracket::Draw(uint32_t textureHandle) {
	for (auto& edge : edges) {
		edge->Draw(textureHandle);
	}
}

void BattleHud::Initialize() {
	whiteHandle_ = TextureManager::GetInstance()->Load("resources/white1x1.png");
	edgeMarkerHandle_ = TextureManager::GetInstance()->Load(kEdgeMarkerTexturePath);

	for (int i = 0; i < kMaxMarkers; ++i) {
		brackets_[i].Initialize(whiteHandle_);

		// 四角スプライト。矢印の見た目はテクスチャ側で用意して、ここは回すだけにする
		edgeMarkers_[i] = Sprite::Create(edgeMarkerHandle_, { 0.0f, 0.0f });
		edgeMarkers_[i]->SetAnchorPoint({ 0.5f, 0.5f });
		edgeMarkers_[i]->SetSize({ kEdgeMarkerSize, kEdgeMarkerSize });
	}
}

void BattleHud::Update(const Camera& camera, const LockOnSystem& lockOn, const Character* player) {
	bracketCount_ = 0;
	edgeMarkerCount_ = 0;
	ammoRowCount_ = 0;

	if (player) {
		UpdatePlayerGauges(*player);
		UpdatePlayerAmmo(*player);
	}

	const Character* target = lockOn.GetTarget();
	bool isRedLock = lockOn.IsRedLock();

	for (Character* candidate : lockOn.GetCandidates()) {
		if (!candidate) {
			continue;
		}

		bool isTarget = (candidate == target);
		ScreenPoint point = WorldToScreen(candidate->GetCenterPosition(), camera);

		if (point.isVisible) {
			if (bracketCount_ >= kMaxMarkers) {
				continue;
			}
			// ロック中の相手だけ大きく、赤ロックなら赤に変える
			float bracketSize = isTarget ? kTargetBracketSize : kSubBracketSize;
			brackets_[bracketCount_].Update(
				point.position,
				bracketSize,
				isTarget ? kTargetBracketThickness : kSubBracketThickness,
				isTarget ? (isRedLock ? kRedLockColor : kGreenLockColor) : kSubMarkerColor);
			++bracketCount_;

			// 枠の右上に相手のHP。1v多数では「どれが落とせるか」が読めないと詰めどころが分からない
			UpdateEnemyHp(point.position, bracketSize, candidate->GetStatus().GetHp(), isTarget);
			continue;
		}

		// --- 画面外 ---
		if (edgeMarkerCount_ >= kMaxMarkers) {
			continue;
		}
		float angle = 0.0f;
		Vector2 edgePosition = ClampToScreenEdge(point.direction, angle);

		Sprite* marker = edgeMarkers_[edgeMarkerCount_].get();
		marker->SetPosition(edgePosition);
		marker->SetRotation(angle);
		marker->SetScale(isTarget ? Vector2{ 1.0f, 1.0f } : Vector2{ 0.7f, 0.7f });
		marker->SetColor(isTarget ? kEdgeTargetColor : kEdgeSubColor);
		marker->Update();
		edgeAngles_[edgeMarkerCount_] = angle;
		++edgeMarkerCount_;
	}
}

void BattleHud::UpdatePlayerGauges(const Character& player) {
	auto* shapes = ShapeDrawer::GetInstance();

	const Status& status = player.GetStatus();
	float hpRate = status.GetHpRate();
	const Vector4& hpColor = (hpRate < kHpDangerRate) ? kHpDangerColor : kHpColor;

	// HPは数字が主役。ゲージは残りの見当をつけるための添え物
	DrawNumberRightAligned(
		ToDisplayHp(status.GetHp()),
		{ kPanelLeft + kBarWidth, kHpNumberTop },
		kHpNumberHeight,
		hpColor);

	shapes->DrawGauge(
		Quad::FromSkewedRect({ kPanelLeft, kHpBarTop }, { kBarWidth, kHpBarHeight }, kBarSkew),
		hpRate, hpColor, kGaugeBackColor);

	shapes->DrawGauge(
		Quad::FromSkewedRect({ kPanelLeft, kBoostBarTop }, { kBarWidth, kBoostBarHeight }, kBarSkew),
		player.GetLocomotion().GetBoostRate(),
		BoostColor(player.GetLocomotion().GetBoostRate()), kGaugeBackColor);

	// ダウン値。溜まるほど強制ダウンが近い
	shapes->DrawGauge(
		Quad::FromSkewedRect({ kPanelLeft, kDownBarTop }, { kBarWidth, kDownBarHeight }, kBarSkew * 0.5f),
		status.GetDownValueRate(), kDownColor, kGaugeBackColor);
}

void BattleHud::UpdatePlayerAmmo(const Character& player) {
	auto* shapes = ShapeDrawer::GetInstance();
	const ActionSystem& action = player.GetActionSystem();

	for (ActionInput input : kAllActionInputs) {
		// 弾数を持たない技（格闘）は並べない。ammoMax が0以下＝弾数無限
		if (action.GetAmmoMax(input) <= 0) {
			continue;
		}
		if (ammoRowCount_ >= kMaxAmmoRows) {
			break;
		}

		int ammo = action.GetAmmo(input);
		float rowTop = kAmmoBottom - (ammoRowCount_ + 1) * kAmmoRowPitch;

		DrawNumberRightAligned(
			ammo,
			{ kAmmoRight, rowTop },
			kAmmoDigitHeight,
			(ammo <= 0) ? kAmmoEmptyColor : kAmmoColor,
			kAmmoMinDigits);

		// 次の1発が戻るまで。満タンなら 0 のままなので、空のゲージが残るだけ
		shapes->DrawGauge(
			Quad::FromSkewedRect(
				{ kAmmoRight - kAmmoGaugeWidth, rowTop + kAmmoDigitHeight + kAmmoGaugeGap },
				{ kAmmoGaugeWidth, kAmmoGaugeHeight },
				kAmmoGaugeSkew),
			action.GetReloadRate(input), kReloadColor, kGaugeBackColor);

		++ammoRowCount_;
	}
}

void BattleHud::UpdateEnemyHp(const Vector2& bracketCenter, float bracketSize, float hp, bool isTarget) {
	float height = isTarget ? kEnemyHpDigitHeight : kEnemyHpSubDigitHeight;
	float half = bracketSize * 0.5f;

	// 枠の右上。枠の外に出すので、狙っている相手が数字で隠れない
	Vector2 leftTop = {
		bracketCenter.x + half + kEnemyHpMargin,
		bracketCenter.y - half - height,
	};

	DrawNumber(ToDisplayHp(hp), leftTop, height, isTarget ? kAmmoColor : kEnemyHpSubColor);
}

void BattleHud::Draw() {
	for (int i = 0; i < bracketCount_; ++i) {
		brackets_[i].Draw(whiteHandle_);
	}
	for (int i = 0; i < edgeMarkerCount_; ++i) {
		edgeMarkers_[i]->Draw(edgeMarkerHandle_);
	}
}

void BattleHud::DrawImGui() {
#ifdef _DEBUG
	ImGui::Text("HUD markers: on-screen %d / off-screen %d", bracketCount_, edgeMarkerCount_);
	ImGui::Text("HUD ammo rows: %d", ammoRowCount_);
	for (int i = 0; i < edgeMarkerCount_; ++i) {
		ImGui::Text("  edge[%d] angle %.0f deg", i, edgeAngles_[i] * 180.0f / 3.14159265f);
	}
#endif
}

BattleHud::ScreenPoint BattleHud::WorldToScreen(const Vector3& world, const Camera& camera) {
	ScreenPoint result{};

	// --- 方向はビュー空間から作る ---
	// ビュー空間は w 除算が無いので、カメラの真横（クリップ空間の w がほぼ0）にいる相手でも
	// 値が跳ねない。透視投影の座標で向きを出すと、この位置でマーカーが暴れる
	Vector3 viewPosition = TransformVectorByMatrix(world, camera.matView);
	bool isInFront = viewPosition.z > 0.0f;

	// ビューのYは上向き、スクリーンのYは下向きなので反転する
	Vector2 direction = { viewPosition.x, -viewPosition.y };

	if (!isInFront) {
		// 背面の相手は必ず左右の端へ出す。
		// 上下の端に出ると「後ろにいる」ことが読み取れず、振り向く方向も分からない
		float horizontal = std::abs(direction.x);
		float vertical = std::abs(direction.y);
		if (vertical > horizontal) {
			direction.x = (direction.x >= 0.0f ? 1.0f : -1.0f) * vertical;
		}
	}

	float length = std::sqrt(direction.x * direction.x + direction.y * direction.y);
	if (length < 0.0001f) {
		// 真後ろ・真上など向きが決まらない場合は下に逃がす
		direction = { 0.0f, 1.0f };
	} else {
		direction.x /= length;
		direction.y /= length;
	}
	result.direction = direction;

	// --- 画面内の位置は通常の透視投影で求める ---
	if (!isInFront) {
		result.position = { kScreenWidth * 0.5f, kScreenHeight * 0.5f };
		result.isVisible = false;
		return result;
	}

	Matrix4x4 viewProjection = Multiply(camera.matView, camera.matProjection);

	float clipX = world.x * viewProjection.m[0][0] + world.y * viewProjection.m[1][0]
		+ world.z * viewProjection.m[2][0] + viewProjection.m[3][0];
	float clipY = world.x * viewProjection.m[0][1] + world.y * viewProjection.m[1][1]
		+ world.z * viewProjection.m[2][1] + viewProjection.m[3][1];
	float clipW = world.x * viewProjection.m[0][3] + world.y * viewProjection.m[1][3]
		+ world.z * viewProjection.m[2][3] + viewProjection.m[3][3];

	if (clipW < 0.0001f) {
		result.position = { kScreenWidth * 0.5f, kScreenHeight * 0.5f };
		result.isVisible = false;
		return result;
	}

	float ndcX = clipX / clipW;
	float ndcY = clipY / clipW;

	result.position = {
		(ndcX * 0.5f + 0.5f) * kScreenWidth,
		(0.5f - ndcY * 0.5f) * kScreenHeight
	};
	result.isVisible = std::abs(ndcX) <= 1.0f && std::abs(ndcY) <= 1.0f;
	return result;
}

Vector2 BattleHud::ClampToScreenEdge(const Vector2& direction, float& outAngle) {
	const Vector2 center = { kScreenWidth * 0.5f, kScreenHeight * 0.5f };

	// 中心から伸ばした半直線が、内側に詰めた矩形のどの辺に当たるかを求める
	float halfWidth = center.x - kEdgeInset;
	float halfHeight = center.y - kEdgeInset;

	float scaleX = (std::abs(direction.x) > 0.0001f) ? halfWidth / std::abs(direction.x) : FLT_MAX;
	float scaleY = (std::abs(direction.y) > 0.0001f) ? halfHeight / std::abs(direction.y) : FLT_MAX;
	float scale = (std::min)(scaleX, scaleY);

	// 三角形は上向き(0,-1)に作られているので、そこからの時計回りの回転量を返す
	outAngle = std::atan2(direction.x, -direction.y);

	return { center.x + direction.x * scale, center.y + direction.y * scale };
}
