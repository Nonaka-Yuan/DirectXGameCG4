#pragma once
#include "IComponent.h"
#include "Math/MyMath.h"
#include <string>

namespace EwanEngine {

	/// <summary>
	/// プロシージャルな空（画像を使わず、向きごとに色を計算する）。シーンに1つ置くと、RenderSystem が物より先に描く。
	/// </summary>
	/// <remarks>
	/// - `mode`: "atmosphere"（大気の散乱を計算。太陽の高さで昼・夕焼け・夜が出る）か "gradient"（天頂・地平線・地面の3色）。
	/// - 太陽の向きは最初の DirectionalLight の `direction`（光が進む向き。太陽はその逆にある）。
	/// - `ambientIntensity`: 空の色を物の環境光に使う強さ（0 で使わない）。影の中が真っ黒にならないようにする。
	/// - `tintSunLight`（大気のとき）: 太陽が低いと光を赤く・弱くする（夕焼けの光）。
	/// - 雲: `clouds` で出す。`cloudWind` は**1秒に流れる量**（ゲームの時間で進む。スロー・ヒットストップが効く）。
	/// </remarks>
	class SkyComponent : public IComponent {
	public:
		std::string mode = "atmosphere";
		/// <summary>大気のときの明るさ（大きいほど明るく見える）</summary>
		float exposure = 1.6f;
		float sunIntensity = 20.0f;
		/// <summary>太陽の円盤の見かけの半径（度）</summary>
		float sunSizeDegrees = 0.6f;
		MyMath::Vector3 sunColor = { 1.0f, 0.95f, 0.85f };
		// ---- グラデーションのとき ----
		MyMath::Vector3 zenithColor = { 0.18f, 0.38f, 0.72f };
		MyMath::Vector3 horizonColor = { 0.62f, 0.76f, 0.9f };
		MyMath::Vector3 groundColor = { 0.25f, 0.24f, 0.22f };
		// ---- 物への影響 ----
		float ambientIntensity = 1.0f;
		bool tintSunLight = true;
		// ---- 雲 ----
		bool clouds = true;
		float cloudCoverage = 0.45f;
		float cloudHeight = 800.0f;
		float cloudScale = 1.0f;
		float cloudDensity = 0.9f;
		MyMath::Vector2 cloudWind = { 0.024f, 0.009f };
		MyMath::Vector3 cloudColor = { 1.0f, 1.0f, 1.0f };

		struct Runtime {
			/// <summary>雲を流すための、ゲームの時間（秒。RenderSystem の Update が足す）</summary>
			double seconds = 0.0;
			/// <summary>`mode` が知らない名前だったことを報告したか</summary>
			bool reported = false;
		} runtime;

		bool IsGradient() const { return mode == "gradient"; }

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
	};
}
