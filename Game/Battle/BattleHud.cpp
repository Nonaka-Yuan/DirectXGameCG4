#include "BattleHud.h"
#include "Game/Character/Character.h"
#include <algorithm>
#include <cfloat>
#include <cstdint>
#include <cmath>
#include <filesystem>

using namespace EwanEngine;
using namespace MyMath;

namespace {
	constexpr float kScreenWidth = static_cast<float>(WinApp::kWindowWidth);
	constexpr float kScreenHeight = static_cast<float>(WinApp::kWindowHeight);

	const Vector4 kMarkerTint = { 1.0f, 1.0f, 1.0f, 1.0f };
	const Vector4 kSubMarkerTint = { 1.0f, 1.0f, 1.0f, 0.75f };

	// --- ミニマップ ---
	const Vector4 kMinimapBackColor = { 0.02f, 0.05f, 0.10f, 0.55f };
	const Vector4 kMinimapFrameColor = { 0.55f, 0.75f, 1.0f, 0.7f };
	const Vector4 kMinimapCrossColor = { 1.0f, 1.0f, 1.0f, 0.12f };
	const Vector4 kMinimapSelfColor = { 0.5f, 1.0f, 0.9f, 0.95f };
	const Vector4 kMinimapTargetColor = { 1.0f, 0.3f, 0.3f, 0.95f };
	const Vector4 kMinimapEnemyColor = { 1.0f, 0.85f, 0.3f, 0.9f };
	/// <summary>枠線の太さ</summary>
	constexpr float kMinimapFrameThickness = 2.0f;
	/// <summary>範囲外で縁に貼り付けた相手は少し小さくして、距離が違うことを示す</summary>
	constexpr float kMinimapClampedScale = 0.75f;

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

	/// <summary>この差まで詰めたら目標値に合わせる。いつまでも端数が残らないように</summary>
	constexpr float kCountSnapEpsilon = 0.01f;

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

	/// <summary>中心とサイズから軸並行の四角形を作ります。</summary>
	Quad CenteredQuad(const Vector2& center, float width, float height) {
		return Quad::FromRect({ center.x - width * 0.5f, center.y - height * 0.5f }, { width, height });
	}
}

void BattleHud::Initialize() {
	auto* textures = TextureManager::GetInstance();

	whiteHandle_ = textures->Load("resources/white1x1.png");

	std::string directory = kTextureDirectory;
	lockRedHandle_ = textures->Load(directory + "lockOn_red.png");
	lockGreenHandle_ = textures->Load(directory + "lockOn_green.png");
	lockYellowHandle_ = textures->Load(directory + "lockOn_yellow.png");
	hpConsoleHandle_ = textures->Load(directory + "HP_Console.png");
	boostConsoleHandle_ = textures->Load(directory + "Boost_Console.png");
	weaponConsoleHandle_ = textures->Load(directory + "Weapon_Console.png");
	numbersHandle_ = textures->Load(directory + "numbers.png");

	// 操作説明。右上のまとまりは1枚絵、武装の行は64x64のボタン1つずつ。
	// **並びは kAllActionInputs（Shot → Sub → …）と対応させること。**
	// 武装を増やしたらここに足さないと、その行だけアイコンが出ません
	guideXboxHandle_ = textures->Load(directory + "controlGuide_xbox.png");
	guideKeyboardHandle_ = textures->Load(directory + "controlGuide_keyboard.png");

	promptXboxHandles_[0] = textures->Load(directory + "xbox_button_color_x.png"); // メイン射撃
	promptXboxHandles_[1] = textures->Load(directory + "xbox_rb.png");             // サブ射撃
	promptKeyboardHandles_[0] = textures->Load(directory + "keyboard_j.png");      // メイン射撃
	// **絵とキーの割り当ては `PlayerController::ReadKeyboard` と揃えてあります。**
	// 片方だけ変えると画面が嘘をつくので、必ず両方直してください
	promptKeyboardHandles_[1] = textures->Load(directory + "keyboard_i.png");      // サブ射撃

	// 位置を詰めた結果が残っていれば読む。無ければコードの既定値のまま
	HudLayout::Load(layout_, kLayoutPath);

	// --- 枠の絵 ---
	// 左上を position で指定したいのでアンカーは左上に置く
	hpConsole_ = Sprite::Create(hpConsoleHandle_, { 0.0f, 0.0f });
	hpConsole_->SetAnchorPoint({ 0.0f, 0.0f });
	boostConsole_ = Sprite::Create(boostConsoleHandle_, { 0.0f, 0.0f });
	boostConsole_->SetAnchorPoint({ 0.0f, 0.0f });
	// 武装1つにつき1枚。1枚を使い回すと、同じフレームの2回目の描画で
	// 1枚目まで最後の位置へ動きます（Sprite が位置を自分の定数バッファに持つため）
	for (auto& console : weaponConsoles_) {
		console = Sprite::Create(weaponConsoleHandle_, { 0.0f, 0.0f });
		console->SetAnchorPoint({ 0.0f, 0.0f });
	}

	// 操作説明。右上は絵を差し替えるだけなので1枚で足りる
	controlGuide_ = Sprite::Create(guideKeyboardHandle_, { 0.0f, 0.0f });
	controlGuide_->SetAnchorPoint({ 0.0f, 0.0f });

	// 武装のボタンは行ごとに1枚。枠と同じで、1枚を使い回して位置を変えながら
	// 2回描くと、両方が最後に設定した位置へ出ます
	for (auto& prompt : weaponPrompts_) {
		prompt = Sprite::Create(promptKeyboardHandles_[0], { 0.0f, 0.0f });
		prompt->SetAnchorPoint({ 0.0f, 0.0f });
	}

	// 武装のアイコンも行ごとに1枚。**絵は技表が持っている**ので、
	// ここでは白のまま作っておいて、パスが分かってから差し替えます
	for (auto& icon : weaponIcons_) {
		icon = Sprite::Create(whiteHandle_, { 0.0f, 0.0f });
		icon->SetAnchorPoint({ 0.0f, 0.0f });
	}

	for (int i = 0; i < kMaxMarkers; ++i) {
		// ロックオン枠は相手の中心に重ねるので、アンカーは中央
		lockMarkers_[i] = Sprite::Create(lockRedHandle_, { 0.0f, 0.0f });
		lockMarkers_[i]->SetAnchorPoint({ 0.5f, 0.5f });
		lockMarkerTextures_[i] = lockRedHandle_;
	}

	// ミニマップの自機。三角形スプライトは上が頂点なので、置くだけで上向きになる
	minimapSelf_ = Sprite::CreateTriangle(whiteHandle_, { 0.0f, 0.0f });
	minimapSelf_->SetAnchorPoint({ 0.5f, 0.5f });
	minimapSelf_->SetColor(kMinimapSelfColor);

	// --- 数字 ---
	// 1文字1枚。どの数字を出すかは毎フレーム切り出し位置を変えるだけで済む
	for (int i = 0; i < kMaxDigitSprites; ++i) {
		digitSprites_[i] = Sprite::Create(numbersHandle_, { 0.0f, 0.0f });
		digitSprites_[i]->SetAnchorPoint({ 0.0f, 0.0f });
	}
}

void BattleHud::Update(const Camera& camera, const LockOnSystem& lockOn, const Character* player) {
	lockMarkerCount_ = 0;
	minimapMarkerCount_ = 0;
	digitSpriteCount_ = 0;
	ammoRowCount_ = 0;

	// 枠の絵は毎フレーム位置を反映する。ImGuiで動かした結果がその場で見えるように
	ApplyRect(hpConsole_.get(), layout_.hpConsole);
	ApplyRect(boostConsole_.get(), layout_.boostConsole);
	if (player) {
		UpdatePlayerGauges(*player);
		UpdatePlayerAmmo(*player);
		UpdateMinimap(camera, lockOn, *player);
	}

	// 武装の枠と、その行に添えるボタン。どちらも弾数の行が何本あるか分かってからでないと
	// 置けません。**UpdatePlayerAmmo の後に呼んでください**
	UpdateWeaponConsoles();
	UpdateControlGuide();

	const Character* target = lockOn.GetTarget();
	bool isRedLock = lockOn.IsRedLock();

	for (Character* candidate : lockOn.GetCandidates()) {
		if (!candidate) {
			continue;
		}

		// 画面内の相手にだけ枠を重ねる。画面外にいる相手はミニマップが受け持つ
		bool isTarget = (candidate == target);
		ScreenPoint point = WorldToScreen(candidate->GetCenterPosition(), camera);

		if (point.isVisible) {
			if (lockMarkerCount_ >= kMaxMarkers) {
				continue;
			}

			// 色は「その相手に今なにができるか」を表します。
			//   黄 … 攻撃が通らない（ダウンして寝ている・起き上がりの無敵）
			//   赤 … 赤ロック。誘導が乗る
			//   緑 … 緑ロック、またはロックしていない相手
			// 無敵の判定を先に見るのは、撃っても無駄なことが赤ロックより大事だからです。
			// ロックしているかどうかは枠の大きさで分けます
			uint32_t texture = lockGreenHandle_;
			if (candidate->IsInvincible()) {
				texture = lockYellowHandle_;
			} else if (isTarget && isRedLock) {
				texture = lockRedHandle_;
			}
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
			UpdateEnemyHp(*candidate, markerCenter, markerSize, isTarget);
		}
	}

	// 出番が無かった相手の表示値を捨てる。相手の描画を全部済ませた後で呼ぶこと
	ReleaseUnusedHpCounts();
}

void BattleHud::UpdateMinimap(const Camera& camera, const LockOnSystem& lockOn, const Character& player) {
	auto* shapes = ShapeDrawer::GetInstance();

	const HudRect& frame = layout_.minimap;
	Vector2 center = {
		frame.position.x + frame.size.x * 0.5f,
		frame.position.y + frame.size.y * 0.5f,
	};

	// --- 下地と枠 ---
	shapes->DrawQuad(Quad::FromRect(frame.position, frame.size), kMinimapBackColor);

	// 4辺を細い四角で。中を塗りつぶさないので、下地の色を1枚で決められる
	shapes->DrawQuad(Quad::FromRect(frame.position, { frame.size.x, kMinimapFrameThickness }), kMinimapFrameColor);
	shapes->DrawQuad(Quad::FromRect({ frame.position.x, frame.position.y + frame.size.y - kMinimapFrameThickness },
		{ frame.size.x, kMinimapFrameThickness }), kMinimapFrameColor);
	shapes->DrawQuad(Quad::FromRect(frame.position, { kMinimapFrameThickness, frame.size.y }), kMinimapFrameColor);
	shapes->DrawQuad(Quad::FromRect({ frame.position.x + frame.size.x - kMinimapFrameThickness, frame.position.y },
		{ kMinimapFrameThickness, frame.size.y }), kMinimapFrameColor);

	// 中心の十字。前後左右の見当がつかないと、点の位置だけでは距離感が読めない
	shapes->DrawQuad(CenteredQuad(center, frame.size.x, 1.0f), kMinimapCrossColor);
	shapes->DrawQuad(CenteredQuad(center, 1.0f, frame.size.y), kMinimapCrossColor);

	// --- 相手 ---
	float yaw = GetMinimapYaw(camera, player);
	Vector3 playerPosition = player.GetWorldPosition();
	const Character* target = lockOn.GetTarget();

	for (Character* candidate : lockOn.GetCandidates()) {
		if (!candidate) {
			continue;
		}

		Vector2 point{};
		bool isClamped = false;
		if (!WorldToMinimap(candidate->GetWorldPosition(), playerPosition, yaw, point, isClamped)) {
			continue;
		}

		bool isTarget = (candidate == target);
		float size = layout_.minimapEnemySize * (isClamped ? kMinimapClampedScale : 1.0f);
		shapes->DrawQuad(CenteredQuad(point, size, size), isTarget ? kMinimapTargetColor : kMinimapEnemyColor);
		++minimapMarkerCount_;
	}

	// --- 自機 ---
	// 中心・上向きで固定。動かすのはまわりのほう
	minimapSelf_->SetPosition(center);
	minimapSelf_->SetSize({ layout_.minimapSelfSize, layout_.minimapSelfSize });
	minimapSelf_->SetColor(kMinimapSelfColor);
	minimapSelf_->Update();
}

float BattleHud::GetMinimapYaw(const Camera& camera, const Character& player) const {
	if (!layout_.minimapUseCameraYaw) {
		return player.GetLocomotion().GetFacingYaw();
	}

	// ビュー行列は「カメラのワールド行列の逆」なので、回転部分は転置になっている。
	// カメラの前方（ワールド行列の3行目）は、ビュー行列では3列目に入っている
	float forwardX = camera.matView.m[0][2];
	float forwardZ = camera.matView.m[2][2];
	return std::atan2(forwardX, forwardZ);
}

bool BattleHud::WorldToMinimap(const Vector3& world, const Vector3& playerPosition,
	float yaw, Vector2& out, bool& outIsClamped) const {
	outIsClamped = false;

	// 高さは捨てて真上から見る。EXVSのレーダーと同じで、上下は枠の外の情報
	float relativeX = world.x - playerPosition.x;
	float relativeZ = world.z - playerPosition.z;

	// レーダーの「上」を yaw の方向に合わせる（ワールド → 自機まわりのローカル）
	float sinYaw = std::sin(yaw);
	float cosYaw = std::cos(yaw);
	float localX = relativeX * cosYaw - relativeZ * sinYaw;
	float localZ = relativeX * sinYaw + relativeZ * cosYaw;

	const HudRect& frame = layout_.minimap;
	float radius = (std::min)(frame.size.x, frame.size.y) * 0.5f - layout_.minimapInset;
	radius = (std::max)(radius, 1.0f);

	float range = (layout_.minimapRange > 0.001f) ? layout_.minimapRange : 1.0f;
	float scale = radius / range;

	// 前が上になるように、奥行きの符号を反転する（スクリーンのYは下向き）
	Vector2 offset = { localX * scale, -localZ * scale };

	float length = std::sqrt(offset.x * offset.x + offset.y * offset.y);
	if (length > radius) {
		if (!layout_.minimapClampOutside) {
			return false;
		}
		// 縁に貼り付ける。消してしまうと「どっちから来ているか」が分からなくなる
		float inverse = radius / length;
		offset.x *= inverse;
		offset.y *= inverse;
		outIsClamped = true;
	}

	out = {
		frame.position.x + frame.size.x * 0.5f + offset.x,
		frame.position.y + frame.size.y * 0.5f + offset.y,
	};
	return true;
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

	// HPは数字が主役。ゲージは残りの見当をつけるための添え物。
	// 数字だけは実際のHPに遅れて追いつく（色と帯は本当の値のまま。
	// 減り切るのを待たずに「危ない」ことが分かるように）
	if (!hasPlayerHpCount_) {
		playerHpCount_ = status.GetHp();
		hasPlayerHpCount_ = true;
	} else {
		playerHpCount_ = AdvanceCount(playerHpCount_, status.GetHp());
	}
	PushNumberRight(ToDisplayHp(playerHpCount_), layout_.hpNumber.position, layout_.hpNumber, hpColor);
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
		// この行の武装のアイコン。**絵のパスは技表が持っています**（機体ごとに違うため）。
		// パスが変わったときだけ読み直します
		{
			const size_t row = static_cast<size_t>(ammoRowCount_);
			std::string iconPath = action.GetIcon(input);

			// **無いパスで落とさない。** TextureManager::Load は読めないと assert します。
			// 絵より先に技表へパスを書いておけるようにするため、ここで弾きます
			std::error_code error;
			if (!iconPath.empty() && !std::filesystem::exists(iconPath, error)) {
				iconPath.clear();
			}

			if (iconPath != weaponIconPaths_[row]) {
				weaponIconPaths_[row] = iconPath;
				if (!iconPath.empty()) {
					weaponIconHandles_[row] = TextureManager::GetInstance()->Load(iconPath);
				}
			}
		}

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

void BattleHud::UpdateWeaponConsoles() {
	// 弾数の行と同じずれで敷く。**数字と枠がずれないよう、ずれの元は1つだけ**
	for (int i = 0; i < ammoRowCount_ && i < kMaxAmmoRows; ++i) {
		HudRect rect = layout_.weaponConsole;
		rect.position.x += i * layout_.ammoRowOffset.x;
		rect.position.y += i * layout_.ammoRowOffset.y;
		ApplyRect(weaponConsoles_[static_cast<size_t>(i)].get(), rect);
	}
}

void BattleHud::ResetCounters() {
	// 「未設定」に戻すだけ。次のフレームで実際のHPから起こし直されます
	hasPlayerHpCount_ = false;
	playerHpCount_ = 0.0f;
	enemyHpCounts_.fill(EnemyHpCount{});
}

void BattleHud::UpdateControlGuide() {
	if (!layout_.showControlGuide) {
		return;
	}

	// 右上のまとまり。位置と高さは両デバイス共通で、絵だけ差し替える。
	//
	// **効くのは高さで、幅は絵の縦横比から出します。** そして**右端を動かしません。**
	//
	// 幅を固定して高さを出す形にしていたら、絵を横に広げたときに高さが縮んで、
	// 字が小さくなって潰れて見えました。**読めるかどうかを決めるのは高さ**なので、
	// そちらを残して、広がったぶんは左へ伸ばします（右上に貼り付いたまま画面から出ません）。
	HudRect rect = layout_.controlGuide;
	if (layout_.controlGuideKeepAspect) {
		const uint32_t handle = useGamepadGuide_ ? guideXboxHandle_ : guideKeyboardHandle_;
		const float aspect = TextureManager::GetInstance()->GetTextureAspect(handle);
		if (aspect > 0.0001f) {
			const float right = rect.position.x + rect.size.x; // 書いてある右端を守る
			rect.size.x = rect.size.y * aspect;
			rect.position.x = right - rect.size.x;
		}
	}
	ApplyRect(controlGuide_.get(), rect);

	// 武装の行のボタン。**ずれの元は弾数と同じ ammoRowOffset。**
	// ここで独自の行間を持つと、段の間隔を変えたときにアイコンだけ取り残されます
	for (int i = 0; i < ammoRowCount_ && i < kMaxAmmoRows; ++i) {
		HudRect rect = layout_.weaponPrompt;
		rect.position.x += i * layout_.ammoRowOffset.x;
		rect.position.y += i * layout_.ammoRowOffset.y;
		ApplyRect(weaponPrompts_[static_cast<size_t>(i)].get(), rect);
	}

	// 武装のアイコン。ずれの元は同じ。**高さは絵の縦横比から出します**
	// （枠に合わせて潰すと、描き直すたびに歪みます）
	for (int i = 0; i < ammoRowCount_ && i < kMaxAmmoRows; ++i) {
		const size_t row = static_cast<size_t>(i);
		if (weaponIconPaths_[row].empty()) {
			continue;
		}

		HudRect rect = layout_.weaponIcon;
		rect.position.x += i * layout_.ammoRowOffset.x;
		rect.position.y += i * layout_.ammoRowOffset.y;

		const float aspect = TextureManager::GetInstance()->GetTextureAspect(weaponIconHandles_[row]);
		if (aspect > 0.0001f) {
			rect.size.y = rect.size.x / aspect;
		}
		ApplyRect(weaponIcons_[row].get(), rect);
	}
}

void BattleHud::UpdateEnemyHp(const Character& enemy, const Vector2& markerCenter, float markerSize, bool isTarget) {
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

	float displayed = AdvanceEnemyHpCount(enemy, enemy.GetStatus().GetHp());
	PushNumber(ToDisplayHp(displayed), leftTop, style, isTarget ? kAmmoColor : kEnemyHpSubColor);
}

float BattleHud::AdvanceCount(float current, float target) const {
	float diff = target - current;
	if (std::abs(diff) < kCountSnapEpsilon) {
		return target;
	}

	float step = (std::max)(layout_.hpCountMinSpeed, std::abs(diff) * layout_.hpCountRate);
	if (step >= std::abs(diff)) {
		return target;
	}
	return current + ((diff > 0.0f) ? step : -step);
}

float BattleHud::AdvanceEnemyHpCount(const Character& enemy, float target) {
	for (EnemyHpCount& count : enemyHpCounts_) {
		if (count.owner == &enemy) {
			count.value = AdvanceCount(count.value, target);
			count.isUsed = true;
			return count.value;
		}
	}

	// 空いている枠へ。初めて見た相手は本当の値から始める
	for (EnemyHpCount& count : enemyHpCounts_) {
		if (!count.owner) {
			count.owner = &enemy;
			count.value = target;
			count.isUsed = true;
			return target;
		}
	}

	// 枠が足りなければ演出を諦める。表示が止まるよりは即時のほうがまし
	return target;
}

void BattleHud::ReleaseUnusedHpCounts() {
	// 画面から外れた相手・倒された相手の枠を返す。
	// 持ち続けると、同じ場所に別の機体が作られたときに前の値から減り始める
	for (EnemyHpCount& count : enemyHpCounts_) {
		if (!count.isUsed) {
			count.owner = nullptr;
			count.value = 0.0f;
		}
		count.isUsed = false;
	}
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
	// 武装の枠は持っている数だけ。位置は Update で敷いてある
	for (int i = 0; i < ammoRowCount_ && i < kMaxAmmoRows; ++i) {
		weaponConsoles_[static_cast<size_t>(i)]->Draw(weaponConsoleHandle_);
	}
}

void BattleHud::Draw() {
	for (int i = 0; i < lockMarkerCount_; ++i) {
		lockMarkers_[i]->Draw(lockMarkerTextures_[i]);
	}
	// 自機は相手の点より上。中心で重なったときに埋もれないように
	minimapSelf_->Draw(whiteHandle_);
	for (int i = 0; i < digitSpriteCount_; ++i) {
		digitSprites_[i]->Draw(numbersHandle_);
	}

	// 武装のアイコン。枠の絵の上に載せるので、コンソールより後（`DrawConsoles` は先に呼ばれます）
	for (int i = 0; i < ammoRowCount_ && i < kMaxAmmoRows; ++i) {
		const size_t row = static_cast<size_t>(i);
		if (!weaponIconPaths_[row].empty()) {
			weaponIcons_[row]->Draw(weaponIconHandles_[row]);
		}
	}

	// 操作説明。**位置は共通で、絵だけ差し替えます**
	if (layout_.showControlGuide) {
		controlGuide_->Draw(useGamepadGuide_ ? guideXboxHandle_ : guideKeyboardHandle_);

		const auto& promptHandles = useGamepadGuide_ ? promptXboxHandles_ : promptKeyboardHandles_;
		for (int i = 0; i < ammoRowCount_ && i < kMaxAmmoRows; ++i) {
			// 絵を用意していない行は飛ばす。武装を増やしたときに落とさないため
			if (static_cast<size_t>(i) >= promptHandles.size()) {
				break;
			}
			weaponPrompts_[static_cast<size_t>(i)]->Draw(promptHandles[static_cast<size_t>(i)]);
		}
	}
}

void BattleHud::DrawImGui() {
#ifdef _DEBUG
	ImGui::Text("HUD markers: on-screen %d / minimap %d", lockMarkerCount_, minimapMarkerCount_);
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

	// カメラの後ろにいるかはビュー空間で判定する。
	// クリップ空間の w がほぼ0になる位置（カメラの真横）で透視除算の結果が暴れるので、
	// 投影する前に弾いておく
	Vector3 viewPosition = TransformVectorByMatrix(world, camera.matView);
	bool isInFront = viewPosition.z > 0.0f;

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
