#pragma once
#include "EwanEngine.h"
#include "LockOnSystem.h"
#include <array>
#include <memory>

/// <summary>
/// ロックオンマーカーと画面外マーカーの表示。
/// </summary>
/// <remarks>
/// 1v多数では画面外からの攻撃が理不尽になりやすいため、
/// 画面外マーカーは装飾ではなく必須の情報表示です。
/// EXVSのレーダーに相当する役割を、画面端の矢印で担わせています。
/// </remarks>
class BattleHud {
public:
	void Initialize();

	/// <summary>ロック状況を見てマーカーの位置と色を決めます。</summary>
	void Update(const EwanEngine::Camera& camera, const LockOnSystem& lockOn);

	/// <summary>Sprite::PreDraw と PostDraw の間で呼びます。</summary>
	void Draw();

	void DrawImGui();

	/// <summary>ワールド座標をスクリーン座標へ変換した結果</summary>
	struct ScreenPoint {
		MyMath::Vector2 position;  ///< スクリーン座標（画面内のときだけ意味を持つ）
		MyMath::Vector2 direction; ///< 画面中心から見た方向（正規化済み・常に有効）
		bool isVisible;            ///< 画面内に映っているか
	};

	/// <summary>
	/// ワールド座標をスクリーン座標と「画面中心から見た方向」へ変換します。
	/// </summary>
	/// <remarks>
	/// 画面内の位置は透視投影で求めますが、画面外マーカーの向きだけはビュー空間から作ります。
	/// カメラの真横にいる相手は w がほぼ 0 になり、透視除算の結果が毎フレーム暴れるためです
	/// （マーカーが high-speed で回転してしまう）。ビュー空間なら除算が無いので安定します。
	/// </remarks>
	static ScreenPoint WorldToScreen(const MyMath::Vector3& world, const EwanEngine::Camera& camera);

private:
	/// <summary>
	/// 4辺の細い矩形で作るロックオン枠。
	/// </summary>
	/// <remarks>
	/// 中央が抜けている必要があるため、1枚のテクスチャではなく辺を並べて作ります
	/// （不透明なテクスチャを重ねると狙っている相手が隠れてしまう）。
	/// </remarks>
	struct Bracket {
		std::array<std::unique_ptr<EwanEngine::Sprite>, 4> edges;

		void Initialize(uint32_t textureHandle);
		void Update(const MyMath::Vector2& center, float size, float thickness, const MyMath::Vector4& color);
		void Draw(uint32_t textureHandle);
	};

	/// <summary>方向ベクトルから画面端の位置と、矢印を向けるための角度を求めます。</summary>
	static MyMath::Vector2 ClampToScreenEdge(const MyMath::Vector2& direction, float& outAngle);

	uint32_t whiteHandle_ = 0;
	uint32_t edgeMarkerHandle_ = 0;

	/// <summary>画面内の敵に重ねるロックオン枠</summary>
	std::array<Bracket, 8> brackets_;
	int bracketCount_ = 0;

	/// <summary>
	/// 画面外の敵を指すマーカー。四角スプライトを Sprite のスクリーン座標モードで回します。
	/// 矢印の形はテクスチャ側で用意する前提です。
	/// </summary>
	std::array<std::unique_ptr<EwanEngine::Sprite>, 8> edgeMarkers_;
	std::array<float, 8> edgeAngles_{};
	int edgeMarkerCount_ = 0;

	static constexpr int kMaxMarkers = 8;
	/// <summary>画面端マーカーを置く内側の余白</summary>
	static constexpr float kEdgeInset = 70.0f;
	static constexpr float kTargetBracketSize = 130.0f;
	static constexpr float kSubBracketSize = 64.0f;
	static constexpr float kTargetBracketThickness = 4.0f;
	static constexpr float kSubBracketThickness = 2.0f;
	static constexpr float kEdgeMarkerSize = 46.0f;

	/// <summary>
	/// 画面外マーカーのテクスチャ。矢印の絵を用意したらここを差し替えるだけで済みます。
	/// </summary>
	static constexpr const char* kEdgeMarkerTexturePath = "resources/white1x1.png";
};
