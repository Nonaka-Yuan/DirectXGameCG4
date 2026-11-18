#include "SkyComponent.h"

#include "Math/JsonConverter.h"

using nlohmann::json;

namespace EwanEngine {

	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		// ===== 2つの数の配列を読む（無ければ fallback） =====
		MyMath::Vector2 ReadVector2(const json& j, const char* key, const MyMath::Vector2& fallback) {
			if (!j.contains(key) || !j[key].is_array() || j[key].size() < 2) { return fallback; }
			return { j[key][0].get<float>(), j[key][1].get<float>() };
		}
	}

	//=============================================================================
	// Sky 部品
	//=============================================================================


	// ===== JSON から読む =====
	void SkyComponent::Load(const json& j) {
		const std::string previous = mode;
		mode = j.value("mode", mode);
		if (mode != previous) { runtime.reported = false; }
		exposure = j.value("exposure", exposure);
		sunIntensity = j.value("sunIntensity", sunIntensity);
		sunSizeDegrees = j.value("sunSizeDegrees", sunSizeDegrees);
		sunColor = ReadVector3(j, "sunColor", sunColor);
		zenithColor = ReadVector3(j, "zenithColor", zenithColor);
		horizonColor = ReadVector3(j, "horizonColor", horizonColor);
		groundColor = ReadVector3(j, "groundColor", groundColor);
		ambientIntensity = j.value("ambientIntensity", ambientIntensity);
		tintSunLight = j.value("tintSunLight", tintSunLight);
		clouds = j.value("clouds", clouds);
		cloudCoverage = j.value("cloudCoverage", cloudCoverage);
		cloudHeight = j.value("cloudHeight", cloudHeight);
		cloudScale = j.value("cloudScale", cloudScale);
		cloudDensity = j.value("cloudDensity", cloudDensity);
		cloudWind = ReadVector2(j, "cloudWind", cloudWind);
		cloudColor = ReadVector3(j, "cloudColor", cloudColor);
	}

	// ===== JSON に書く =====
	json SkyComponent::Save() const {
		return {
			{ "mode", mode },
			{ "exposure", exposure },
			{ "sunIntensity", sunIntensity },
			{ "sunSizeDegrees", sunSizeDegrees },
			{ "sunColor", WriteVector3(sunColor) },
			{ "zenithColor", WriteVector3(zenithColor) },
			{ "horizonColor", WriteVector3(horizonColor) },
			{ "groundColor", WriteVector3(groundColor) },
			{ "ambientIntensity", ambientIntensity },
			{ "tintSunLight", tintSunLight },
			{ "clouds", clouds },
			{ "cloudCoverage", cloudCoverage },
			{ "cloudHeight", cloudHeight },
			{ "cloudScale", cloudScale },
			{ "cloudDensity", cloudDensity },
			{ "cloudWind", json::array({ cloudWind.x, cloudWind.y }) },
			{ "cloudColor", WriteVector3(cloudColor) },
		};
	}
}
