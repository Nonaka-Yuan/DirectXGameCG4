#pragma once
#include "EwanEngine/EwanEngine.h"
#include "FieldBounds.h"

/// <summary>
/// フィールド制限を地面に敷いた赤いリングとして見せます。
/// </summary>
/// <remarks>
/// 判定は一切持ちません。`FieldBounds` が出した `proximity` を受け取って濃さに変えるだけです。
/// 「リングは光っているのに実際は止まらない」を防ぐため、**位置も半径も
/// `FieldBoundsParameters` から毎フレーム作り直します**。
///
/// モデルは半径1の単位リング（`resources/fieldLimit/fieldLimit.obj`）で、
/// 実行時にフィールド半径でスケールします。ImGuiで半径を変えても勝手に追従します。
/// </remarks>
class FieldLimitRing {
public:
	void Initialize();

	/// <summary>
	/// 見た目を進めます。
	/// </summary>
	/// <param name="bounds">制限の中心と半径。リングの位置と大きさはここから作ります</param>
	/// <param name="proximity">制限への近さ（0〜1）。全機のうち一番大きい値を渡してください</param>
	void Update(const FieldBoundsParameters& bounds, float proximity);

	void Draw(const EwanEngine::Camera& camera);

	void DrawImGui();

private:
	/// <summary>
	/// 地面から浮かせる高さ。
	/// </summary>
	/// <remarks>
	/// 地面と同じ y=0 に置くとZファイティングします。深度バッファの分解能は距離の2乗で
	/// 粗くなるので、半径220の縁ではミリ単位のオフセットでは足りません。
	/// 機体の全高が約10ユニットなので、0.35 は「地面に貼ってある」ように見える範囲です。
	/// </remarks>
	static constexpr float kHeightOffset = 0.35f;

	/// <summary>1フレームあたりのUVスクロール量（時間は60fps基準の整数フレームで扱う約束）</summary>
	static constexpr float kScrollPerFrame = 0.0018f;

	/// <summary>
	/// 濃さが目標へ寄る速さ（1フレームあたりの割合）。
	/// </summary>
	/// <remarks>
	/// `proximity` を直に使うと、壁際でステップしただけでリングがチカチカします。
	/// </remarks>
	static constexpr float kFadeRate = 0.15f;

	/// <summary>接触中に足す上乗せぶんの濃さ</summary>
	static constexpr float kTouchBoost = 0.35f;

	EwanEngine::WorldTransform worldTransform_;
	std::unique_ptr<EwanEngine::Model> model_;
	std::unique_ptr<EwanEngine::ObjectColor> objectColor_;

	float uvScroll_ = 0.0f;
	/// <summary>実際に描いている濃さ。proximity へ追いかける</summary>
	float displayedIntensity_ = 0.0f;

	bool isVisible_ = true;
};
