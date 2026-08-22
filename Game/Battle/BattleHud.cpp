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

	const Vector4 kMarkerTint = { 1.0f, 1.0f, 1.0f, 1.0f };
	const Vector4 kSubMarkerTint = { 1.0f, 1.0f, 1.0f, 0.75f };
	const Vector4 kEdgeTargetColor = { 1.0f, 0.25f, 0.25f, 0.9f };
	const Vector4 kEdgeSubColor = { 1.0f, 0.85f, 0.3f, 0.75f };

	// ------------------------------------------------------------------
	// 数字シートが無いときの逃げ道（7セグメント）
	// ------------------------------------------------------------------
	// 数字はシートから切り出すのが本筋ですが、シートがまだ無い・切り出しがずれていて
	// 読めない、という状況で画面から数字が消えると調整ができません。
	// HudLayout::useSpriteDigits を false にすると、こちらで矩形を並べて描きます。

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

	constexpr float kSegmentThicknessRate = 0.15f; ///< 辺の太さ（字の高さに対する比）
	constexpr float kSegmentSlantRate = 0.14f;     ///< 上辺を右へ倒す量

	/// <summary>字の中のローカル矩形を、斜体にした画面座標の四角形へ直します。</summary>
	Quad SegmentQuad(const Vector2& leftTop, float height, float x, float y, float width, float rectHeight) {
		float slant = height * kSegmentSlantRate;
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

	void DrawSegmentDigit(int digit, const Vector2& leftTop, float height, float width, const Vector4& color) {
		auto* shapes = ShapeDrawer::GetInstance();

		float thickness = height * kSegmentThicknessRate;
		float half = height * 0.5f;
		float halfThickness = thickness * 0.5f;
		// 縦の辺は横の辺と食い違わないように、半分の太さぶん詰める
		float verticalLength = half - thickness;

		uint8_t mask = kDigitSegments[digit];

		if (mask & kSegTop) {
			shapes->DrawQuad(SegmentQuad(leftTop, height, halfThickness, 0.0f, width - thickness, thickness), color);
		}
		if (mask & kSegMiddle) {
			shapes->DrawQuad(SegmentQuad(leftTop, height, halfThickness, half - halfThickness, width - thickness, thickness), color);
		}
		if (mask & kSegBottom) {
			shapes->DrawQuad(SegmentQuad(leftTop, height, halfThickness, height - thickness, width - thickness, thickness), color);
		}
		if (mask & kSegTopLeft) {
			shapes->DrawQuad(SegmentQuad(leftTop, height, 0.0f, halfThickness, thickness, verticalLength), color);
		}
		if (mask & kSegTopRight) {
			shapes->DrawQuad(SegmentQuad(leftTop, height, width - thickness, halfThickness, thickness, verticalLength), color);
		}
		if (mask & kSegBottomLeft) {
			shapes->DrawQuad(SegmentQuad(leftTop, height, 0.0f, half + halfThickness, thickness, verticalLength), color);
		}
		if (mask & kSegBottomRight) {
			shapes->DrawQuad(SegmentQuad(leftTop, height, width - thickness, half + halfThickness, thickness, verticalLength), color);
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

	/// <summary>表示用にHPを整数へ丸めます。1でも残っていれば1と出るように切り上げます。</summary>
	int ToDisplayHp(float hp) {
		return static_cast<int>(std::ceil((std::max)(hp, 0.0f)));
	}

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

	/// <summary>HudBar を ShapeDrawer の四角形へ直します。</summary>
	Quad ToQuad(const HudBar& bar) {
		return Quad::FromSkewedRect(bar.position, bar.size, bar.skew);
	}
}

void BattleHud::Initialize() {
	auto* textures = TextureManager::GetInstance();

	whiteHandle_ = textures->Load("resources/white1x1.png");
	edgeMarkerHandle_ = textures->Load(kEdgeMarkerTexturePath);

	std::string directory = kTextureDirectory;
	lockRedHandle_ = textures->Load(directory + "lockOn_red.png");
	lockGreenHandle_ = textures->Load(directory + "lockOn_green.png");
	lockYellowHandle_ = textures->Load(directory + "lockOn_yellow.png");
	hpConsoleHandle_ = textures->Load(directory + "HP_Console.png");
	boostConsoleHandle_ = textures->Load(directory + "Boost_Console.png");
	weaponConsoleHandle_ = textures->Load(directory + "Weapon_Console.png");
	numbersHandle_ = textures->Load(directory + "numbers.png");

	// 位置を詰めた結果が残っていれば読む。無ければコードの既定値のまま
	HudLayout::Load(layout_, kLayoutPath);

	// --- 枠の絵 ---
	// 左上を position で指定したいのでアンカーは左上に置く
	hpConsole_ = Sprite::Create(hpConsoleHandle_, { 0.0f, 0.0f });
	hpConsole_->SetAnchorPoint({ 0.0f, 0.0f });
	boostConsole_ = Sprite::Create(boostConsoleHandle_, { 0.0f, 0.0f });
	boostConsole_->SetAnchorPoint({ 0.0f, 0.0f });
	weaponConsole_ = Sprite::Create(weaponConsoleHandle_, { 0.0f, 0.0f });
	weaponConsole_->SetAnchorPoint({ 0.0f, 0.0f });

	for (int i = 0; i < kMaxMarkers; ++i) {
		// ロックオン枠は相手の中心に重ねるので、アンカーは中央
		lockMarkers_[i] = Sprite::Create(lockRedHandle_, { 0.0f, 0.0f });
		lockMarkers_[i]->SetAnchorPoint({ 0.5f, 0.5f });
		lockMarkerTextures_[i] = lockRedHandle_;

		// 四角スプライト。矢印の見た目はテクスチャ側で用意して、ここは回すだけにする
		edgeMarkers_[i] = Sprite::Create(edgeMarkerHandle_, { 0.0f, 0.0f });
		edgeMarkers_[i]->SetAnchorPoint({ 0.5f, 0.5f });
	}

	// --- 数字 ---
	// 1文字1枚。どの数字を出すかは毎フレーム切り出し位置を変えるだけで済む
	for (int i = 0; i < kMaxDigitSprites; ++i) {
		digitSprites_[i] = Sprite::Create(numbersHandle_, { 0.0f, 0.0f });
		digitSprites_[i]->SetAnchorPoint({ 0.0f, 0.0f });
	}
}

void BattleHud::Update(const Camera& camera, const LockOnSystem& lockOn, const Character* player) {
	lockMarkerCount_ = 0;
	edgeMarkerCount_ = 0;
	digitSpriteCount_ = 0;
	ammoRowCount_ = 0;

	// 枠の絵は毎フレーム位置を反映する。ImGuiで動かした結果がその場で見えるように
	ApplyRect(hpConsole_.get(), layout_.hpConsole);
	ApplyRect(boostConsole_.get(), layout_.boostConsole);
	ApplyRect(weaponConsole_.get(), layout_.weaponConsole);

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
			if (lockMarkerCount_ >= kMaxMarkers) {
				continue;
			}

			// ロック中は赤／緑、それ以外は黄。赤ロックかどうかが一番大事な情報なので、
			// 大きさではなく色で分ける
			uint32_t texture = isTarget ? (isRedLock ? lockRedHandle_ : lockGreenHandle_) : lockYellowHandle_;
			float markerSize = isTarget ? layout_.lockTargetSize : layout_.lockSubSize;

			// 相手の中心そのものではなく、絵の収まりが良い位置へずらせるようにしておく。
			// 相手のHPの数字も枠に付いていくので、ここでずらした結果を渡す
			Vector2 markerCenter = {
				point.position.x + layout_.lockMarkerOffset.x,
				point.position.y + layout_.lockMarkerOffset.y,
			};

			Sprite* marker = lockMarkers_[lockMarkerCount_].get();
			marker->SetPosition(markerCenter);
			marker->SetSize({ markerSize, markerSize });
			marker->SetColor(isTarget ? kMarkerTint : kSubMarkerTint);
			marker->Update();
			lockMarkerTextures_[lockMarkerCount_] = texture;
			++lockMarkerCount_;

			// 枠の右上に相手のHP。1v多数では「どれが落とせるか」が読めないと詰めどころが分からない
			UpdateEnemyHp(markerCenter, markerSize, candidate->GetStatus().GetHp(), isTarget);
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
		marker->SetSize({ layout_.edgeMarkerSize, layout_.edgeMarkerSize });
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

	shapes->DrawGauge(ToQuad(layout_.hpBar), hpRate, hpColor, kGaugeBackColor);

	float boostRate = player.GetLocomotion().GetBoostRate();
	shapes->DrawGauge(ToQuad(layout_.boostBar), boostRate, BoostColor(boostRate), kGaugeBackColor);

	// ダウン値。溜まるほど強制ダウンが近い
	shapes->DrawGauge(ToQuad(layout_.downBar), status.GetDownValueRate(), kDownColor, kGaugeBackColor);

	// HPは数字が主役。ゲージは残りの見当をつけるための添え物
	PushNumberRight(ToDisplayHp(status.GetHp()), layout_.hpNumber.position, layout_.hpNumber, hpColor);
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

		// 2つ目以降の武装は、枠の絵に合わせて縦にも横にもずらせる
		Vector2 rowOffset = {
			ammoRowCount_ * layout_.ammoRowOffset.x,
			ammoRowCount_ * layout_.ammoRowOffset.y,
		};
		int ammo = action.GetAmmo(input);

		PushNumberRight(
			ammo,
			{ layout_.ammoNumber.position.x + rowOffset.x, layout_.ammoNumber.position.y + rowOffset.y },
			layout_.ammoNumber,
			(ammo <= 0) ? kAmmoEmptyColor : kAmmoColor,
			layout_.ammoDigits);

		// 次の1発が戻るまで。満タンなら 0 のままなので、空のゲージが残るだけ
		HudBar bar = layout_.ammoBar;
		bar.position.x += rowOffset.x;
		bar.position.y += rowOffset.y;
		shapes->DrawGauge(ToQuad(bar), action.GetReloadRate(input), kReloadColor, kGaugeBackColor);

		++ammoRowCount_;
	}
}

void BattleHud::UpdateEnemyHp(const Vector2& markerCenter, float markerSize, float hp, bool isTarget) {
	HudText style;
	style.height = layout_.enemyHpHeight * (isTarget ? 1.0f : layout_.enemyHpSubScale);
	style.aspect = layout_.hpNumber.aspect;
	style.spacing = layout_.hpNumber.spacing;

	float half = markerSize * 0.5f;

	// 枠の右上。枠の外に出すので、狙っている相手が数字で隠れない
	Vector2 leftTop = {
		markerCenter.x + half + layout_.enemyHpOffset.x,
		markerCenter.y - half - style.height + layout_.enemyHpOffset.y,
	};

	PushNumber(ToDisplayHp(hp), leftTop, style, isTarget ? kAmmoColor : kEnemyHpSubColor);
}

void BattleHud::ApplyRect(Sprite* sprite, const HudRect& rect) {
	sprite->SetPosition(rect.position);
	sprite->SetSize(rect.size);
	sprite->Update();
}

float BattleHud::DigitWidth(int digit, const HudText& style) const {
	if (layout_.useSpriteDigits && layout_.useDigitCells) {
		const HudDigitCell& cell = layout_.digitCells[digit];
		if (cell.height > 0.001f) {
			return style.height * (cell.width / cell.height);
		}
	}
	return style.height * style.aspect;
}

float BattleHud::NumberWidth(const int* digits, int count, const HudText& style) const {
	float total = (count - 1) * style.height * style.spacing;
	for (int i = 0; i < count; ++i) {
		total += DigitWidth(digits[i], style);
	}
	return total;
}

void BattleHud::PushNumber(int value, const Vector2& leftTop, const HudText& style,
	const Vector4& color, int minDigits) {
	int digits[6];
	int count = SplitDigits(value, minDigits, digits);

	float spacing = style.height * style.spacing;
	float x = leftTop.x;

	// digits は下の桁から入っているので、上の桁（配列の末尾）から左詰めで置いていく
	for (int i = count - 1; i >= 0; --i) {
		float width = DigitWidth(digits[i], style);

		if (layout_.useSpriteDigits) {
			PushDigitSprite(digits[i], { x, leftTop.y }, style, color);
		} else {
			DrawSegmentDigit(digits[i], { x, leftTop.y }, style.height, width, color);
		}
		x += width + spacing;
	}
}

void BattleHud::PushNumberRight(int value, const Vector2& rightTop, const HudText& style,
	const Vector4& color, int minDigits) {
	int digits[6];
	int count = SplitDigits(value, minDigits, digits);
	PushNumber(value, { rightTop.x - NumberWidth(digits, count, style), rightTop.y }, style, color, minDigits);
}

void BattleHud::PushDigitSprite(int digit, const Vector2& leftTop, const HudText& style, const Vector4& color) {
	if (digitSpriteCount_ >= kMaxDigitSprites) {
		return;
	}

	Vector2 texBase{ 0.0f, 0.0f };
	Vector2 texSize{ 1.0f, 1.0f };

	if (layout_.useDigitCells) {
		// シート上のピクセルで持っているコマをUVへ直す。
		// ピクセルで持たせているのは、切り出しを詰めるときに読みやすいから
		const HudDigitCell& cell = layout_.digitCells[digit];
		float sheetWidth = (layout_.digitSheetSize.x > 0.001f) ? layout_.digitSheetSize.x : 1.0f;
		float sheetHeight = (layout_.digitSheetSize.y > 0.001f) ? layout_.digitSheetSize.y : 1.0f;

		texBase = { cell.x / sheetWidth, cell.y / sheetHeight };
		texSize = { cell.width / sheetWidth, cell.height / sheetHeight };
	} else {
		// 等分割。何番目のコマかを行と列に直す。0が左上で、そこから右へ 1,2,3...
		int columns = (layout_.digitColumns > 0) ? layout_.digitColumns : 1;
		int rows = (layout_.digitRows > 0) ? layout_.digitRows : 1;
		int column = digit % columns;
		int row = (digit / columns) % rows;

		texSize = { 1.0f / static_cast<float>(columns), 1.0f / static_cast<float>(rows) };
		texBase = { texSize.x * static_cast<float>(column), texSize.y * static_cast<float>(row) };
	}

	Sprite* sprite = digitSprites_[digitSpriteCount_].get();
	sprite->SetPosition(leftTop);
	sprite->SetSize({ DigitWidth(digit, style), style.height });
	sprite->SetColor(color);
	sprite->SetTexBase(texBase);
	sprite->SetTexSize(texSize);
	sprite->Update();

	++digitSpriteCount_;
}

void BattleHud::DrawConsoles() {
	// ゲージの中身より先に敷く。順番を入れ替えると枠が中身を覆います
	hpConsole_->Draw(hpConsoleHandle_);
	boostConsole_->Draw(boostConsoleHandle_);
	weaponConsole_->Draw(weaponConsoleHandle_);
}

void BattleHud::Draw() {
	for (int i = 0; i < lockMarkerCount_; ++i) {
		lockMarkers_[i]->Draw(lockMarkerTextures_[i]);
	}
	for (int i = 0; i < edgeMarkerCount_; ++i) {
		edgeMarkers_[i]->Draw(edgeMarkerHandle_);
	}
	for (int i = 0; i < digitSpriteCount_; ++i) {
		digitSprites_[i]->Draw(numbersHandle_);
	}
}

void BattleHud::DrawImGui() {
#ifdef _DEBUG
	ImGui::Text("HUD markers: on-screen %d / off-screen %d", lockMarkerCount_, edgeMarkerCount_);
	ImGui::Text("HUD ammo rows: %d  digits: %d/%d", ammoRowCount_, digitSpriteCount_, kMaxDigitSprites);

	if (ImGui::CollapsingHeader("HUD Layout")) {
		// 詰めた値をその場で残せるようにしておく。手でJSONへ書き戻す作業を無くすため
		if (ImGui::Button("Save Layout")) {
			HudLayout::Save(layout_, kLayoutPath);
		}
		ImGui::SameLine();
		if (ImGui::Button("Reload Layout")) {
			HudLayout::Load(layout_, kLayoutPath);
		}
		ImGui::SameLine();
		if (ImGui::Button("Reset Layout")) {
			layout_ = HudLayout{};
		}
		ImGui::TextDisabled("%s", kLayoutPath);

		layout_.DrawImGui();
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

Vector2 BattleHud::ClampToScreenEdge(const Vector2& direction, float& outAngle) const {
	const Vector2 center = { kScreenWidth * 0.5f, kScreenHeight * 0.5f };

	// 中心から伸ばした半直線が、内側に詰めた矩形のどの辺に当たるかを求める
	float halfWidth = center.x - layout_.edgeInset;
	float halfHeight = center.y - layout_.edgeInset;

	float scaleX = (std::abs(direction.x) > 0.0001f) ? halfWidth / std::abs(direction.x) : FLT_MAX;
	float scaleY = (std::abs(direction.y) > 0.0001f) ? halfHeight / std::abs(direction.y) : FLT_MAX;
	float scale = (std::min)(scaleX, scaleY);

	// 三角形は上向き(0,-1)に作られているので、そこからの時計回りの回転量を返す
	outAngle = std::atan2(direction.x, -direction.y);

	return { center.x + direction.x * scale, center.y + direction.y * scale };
}
