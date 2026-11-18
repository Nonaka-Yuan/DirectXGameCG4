#include "Components.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

#include "EditorDragDrop.h"
#include "EditorLabels.h"
#include "UI/UIStates.h"
#include "Math/JsonConverter.h"
#include "Base/Logger.h"

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

using nlohmann::json;
using MyMath::Vector3;
using MyMath::Vector4;

namespace EwanEngine {

	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		constexpr float kDegToRad = std::numbers::pi_v<float> / 180.0f;
		constexpr float kRadToDeg = 180.0f / std::numbers::pi_v<float>;

		// ===== JSON の4つの数を読む =====
		Vector4 ReadVector4(const json& j, const char* key, const Vector4& defaultValue) {
			if (!j.contains(key) || !j[key].is_array() || j[key].size() < 4) { return defaultValue; }
			const json& a = j[key];
			return { a[0].get<float>(), a[1].get<float>(), a[2].get<float>(), a[3].get<float>() };
		}

		// ===== 4つの数を JSON の配列にする =====
		json WriteVector4(const Vector4& v) { return json::array({ v.x, v.y, v.z, v.w }); }

		// ===== Vector3 を何倍かする =====
		Vector3 Scaled(const Vector3& v, float s) { return { v.x * s, v.y * s, v.z * s }; }
	}

	//=============================================================================
	// Transform 部品
	//=============================================================================


	// ===== 度のオイラー角を読む =====
	Vector3 TransformComponent::GetEulerDegrees() const {
		// 覚えている度の値が今の回転と同じなら、それを返す（同じ回転を表す度は何通りもあるので、打った値を保つ）
		const MyMath::Quaternion fromHint = MyMath::MakeQuaternionFromEuler(Scaled(eulerHintDegrees_, kDegToRad));
		// クォータニオンの内積が ±1 に近い＝同じ回転（q と -q は同じ回転なので絶対値で見る）
		const float dot = fromHint.x * rotation.x + fromHint.y * rotation.y + fromHint.z * rotation.z + fromHint.w * rotation.w;
		if (std::abs(dot) > 0.99999f) { return eulerHintDegrees_; }
		return Scaled(MyMath::MakeEulerFromQuaternion(rotation), kRadToDeg);
	}

	// ===== 度のオイラー角で回転を決める =====
	void TransformComponent::SetEulerDegrees(const Vector3& degrees) {
		eulerHintDegrees_ = degrees;
		rotation = MyMath::MakeQuaternionFromEuler(Scaled(degrees, kDegToRad));
	}

	// ===== JSON から読む =====
	void TransformComponent::Load(const json& j) {
		position = ReadVector3(j, "position", position);
		// JSON は手で書けるよう度のオイラー角（X → Y → Z の順に回す）
		SetEulerDegrees(ReadVector3(j, "rotation", GetEulerDegrees()));
		scale = ReadVector3(j, "scale", scale);
		parent = j.value("parent", parent);
	}

	// ===== JSON に書く =====
	json TransformComponent::Save() const {
		json j;
		j["position"] = WriteVector3(position);
		j["rotation"] = WriteVector3(GetEulerDegrees());
		j["scale"] = WriteVector3(scale);
		if (!parent.empty()) { j["parent"] = parent; }
		return j;
	}

	// ===== Inspector の欄 =====
	void TransformComponent::Inspect() {
#ifdef USE_IMGUI
		ImGui::DragFloat3(EditorLabels::Label("position"), &position.x, 0.05f);
		EditorLabels::Help("position");
		Vector3 degrees = GetEulerDegrees();
		if (ImGui::DragFloat3(EditorLabels::Label("rotation"), &degrees.x, 0.5f)) {
			SetEulerDegrees(degrees);
		}
		EditorLabels::Help("rotation");
		ImGui::DragFloat3(EditorLabels::Label("scale"), &scale.x, 0.01f);
		EditorLabels::Help("scale");
		std::array<char, 128> buffer{};
		parent.copy(buffer.data(), buffer.size() - 1);
		if (ImGui::InputText(EditorLabels::Label("parent"), buffer.data(), buffer.size())) {
			parent = buffer.data();
		}
		EditorLabels::Help("parent");
#endif
	}

	// ===== ワールド座標での位置 =====
	Vector3 TransformComponent::GetWorldPosition() const {
		const auto& m = runtime.world.m;
		return { m[3][0], m[3][1], m[3][2] }; // 4 行目が位置（行ベクトルの流儀）
	}

	//=============================================================================
	// MeshRenderer 部品
	//=============================================================================


	// ===== JSON から読む =====
	void MeshRendererComponent::Load(const json& j) {
		model = j.value("model", model);
		color = ReadVector4(j, "color", color);
		blend = j.value("blend", blend);
		shading = j.value("shading", shading);
		if (std::find_if(kShadingNames.begin(), kShadingNames.end(), [&](const char* s) { return shading == s; }) == kShadingNames.end()) {
			ReportProblem("[ECS] MeshRenderer: unknown shading \"" + shading + "\" (pbr / toon / phong / unlit)\n");
			shading = "pbr";
		}
	}

	// ===== JSON に書く =====
	json MeshRendererComponent::Save() const {
		return { { "model", model }, { "color", WriteVector4(color) }, { "blend", blend }, { "shading", shading } };
	}

	// ===== Inspector の欄 =====
	void MeshRendererComponent::Inspect() {
#ifdef USE_IMGUI
		// --- モデルと色 ---
		std::array<char, 128> buffer{};
		model.copy(buffer.data(), buffer.size() - 1);
		// 1文字打つたびに読み直さないよう、確定（Enter）したときだけ書き換える
		if (ImGui::InputText(EditorLabels::Label("model"), buffer.data(), buffer.size(), ImGuiInputTextFlags_EnterReturnsTrue)) {
			model = buffer.data();
		}
		EditorLabels::Help("model");
		EditorDragDrop::AcceptAssetInto(model);
		ImGui::ColorEdit4(EditorLabels::Label("color"), &color.x);
		EditorLabels::Help("color");

		// --- 重ね方と描き方 ---
		static constexpr std::array<const char*, 6> kBlends = { "none", "normal", "add", "subtract", "multiply", "screen" };
		if (ImGui::BeginCombo(EditorLabels::Label("blend"), blend.c_str())) {
			for (const char* b : kBlends) {
				if (ImGui::Selectable(b, blend == b)) { blend = b; }
			}
			ImGui::EndCombo();
		}
		EditorLabels::Help("blend");
		if (ImGui::BeginCombo(EditorLabels::Label("shading"), shading.c_str())) {
			for (const char* s : kShadingNames) {
				if(ImGui::Selectable(s, shading == s)) {
					shading = s;
				}
			}
			ImGui::EndCombo();
		}
		EditorLabels::Help("shading");
#endif
	}

	//=============================================================================
	// Material 部品
	//=============================================================================


	// ===== JSON から読む =====
	void MaterialComponent::Load(const json& j) {
		// --- PBR・トゥーン・Phong ---
		metallic = j.value("metallic", metallic);
		roughness = j.value("roughness", roughness);
		emissive = ReadVector3(j, "emissive", emissive);
		emissiveIntensity = j.value("emissiveIntensity", emissiveIntensity);
		toonSteps = (std::clamp)(j.value("toonSteps", toonSteps), 1, 8);
		toonShadowColor = ReadVector3(j, "toonShadowColor", toonShadowColor);
		toonSmoothness = (std::clamp)(j.value("toonSmoothness", toonSmoothness), 0.0f, 0.5f);
		rimColor = ReadVector3(j, "rimColor", rimColor);
		rimIntensity = (std::max)(j.value("rimIntensity", rimIntensity), 0.0f);
		rimPower = (std::max)(j.value("rimPower", rimPower), 0.1f);
		shininess = (std::max)(j.value("shininess", shininess), 1.0f);
		specularStrength = (std::max)(j.value("specularStrength", specularStrength), 0.0f);

		// --- 網点・ハッチング ---
		if (j.contains("toonBandFills") && j["toonBandFills"].is_array()) {
			toonBandFills.clear();
			for (const json& fill : j["toonBandFills"]) {
				std::string name = fill.is_string() ? fill.get<std::string>() : std::string();
				if (std::find_if(kBandFillNames.begin(), kBandFillNames.end(), [&](const char* f) {return name == f; }) == kBandFillNames.end()) {
					ReportProblem("[ECS] Material: unknown toonBandFill \"" + name + "\" (solid / halftone / hatch)\n");
					name = "solid"; 
				}
				if (toonBandFills.size() < 9) { toonBandFills.push_back(name); }
			}
		}
		toonInkColor = ReadVector3(j, "toonInkColor", toonInkColor);
		halftoneSize = (std::clamp)(j.value("halftoneSize", halftoneSize), 2.0f, 64.0f);
		halftoneAngle = j.value("halftoneAngle", halftoneAngle);
		halftoneDot = (std::clamp)(j.value("halftoneDot", halftoneDot), 0.0f, 1.0f);
		hatchSpacing = (std::clamp)(j.value("hatchSpacing", hatchSpacing), 2.0f, 64.0f);
		hatchWidth = (std::clamp)(j.value("hatchWidth", hatchWidth), 0.0f, 1.0f);
		hatchAngle = j.value("hatchAngle", hatchAngle);

		// --- 輪郭線 ---
		outlineWidth = (std::max)(j.value("outlineWidth", outlineWidth), 0.0f);
		outlineColor = ReadVector3(j, "outlineColor", outlineColor);
		outlineFromCenter = j.value("outlineFromCenter", outlineFromCenter);
	}

	// ===== JSON に書く =====
	json MaterialComponent::Save() const {
		return {
			{ "metallic", metallic }, { "roughness", roughness },
			{ "emissive", WriteVector3(emissive) }, { "emissiveIntensity", emissiveIntensity },
			{ "toonSteps", toonSteps }, { "toonShadowColor", WriteVector3(toonShadowColor) }, { "toonSmoothness", toonSmoothness },
			{ "rimColor", WriteVector3(rimColor) }, { "rimIntensity", rimIntensity }, { "rimPower", rimPower },
			{ "shininess", shininess }, { "specularStrength", specularStrength },
				{ "toonBandFills", toonBandFills }, { "toonInkColor", WriteVector3(toonInkColor) },
			{ "halftoneSize", halftoneSize }, { "halftoneAngle", halftoneAngle }, { "halftoneDot", halftoneDot },
			{ "hatchSpacing", hatchSpacing }, { "hatchWidth", hatchWidth }, { "hatchAngle", hatchAngle },
			{ "outlineWidth", outlineWidth }, { "outlineColor", WriteVector3(outlineColor) }, { "outlineFromCenter", outlineFromCenter },
		};
	}

	// ===== Inspector の欄 =====
	void MaterialComponent::Inspect() {
#ifdef USE_IMGUI
		// --- PBR ---
		ImGui::SeparatorText("PBR");
		ImGui::DragFloat(EditorLabels::Label("metallic"), &metallic, 0.01f, 0.0f, 1.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
		EditorLabels::Help("metallic");
		ImGui::DragFloat(EditorLabels::Label("roughness"), &roughness, 0.01f, 0.0f, 1.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
		EditorLabels::Help("roughness");
		ImGui::ColorEdit3(EditorLabels::Label("emissive"), &emissive.x);
		EditorLabels::Help("emissive");
		ImGui::DragFloat(EditorLabels::Label("emissiveIntensity"), &emissiveIntensity, 0.05f, 0.0f, 100.0f);
		EditorLabels::Help("emissiveIntensity");

		// --- トゥーン ---
		ImGui::SeparatorText("トゥーン（shading: toon）");
		ImGui::DragInt(EditorLabels::Label("toonSteps"), &toonSteps, 0.1f, 1, 8, "%d", ImGuiSliderFlags_AlwaysClamp);
		EditorLabels::Help("toonSteps");
		ImGui::ColorEdit3(EditorLabels::Label("toonShadowColor"), &toonShadowColor.x);
		EditorLabels::Help("toonShadowColor");
		ImGui::DragFloat(EditorLabels::Label("toonSmoothness"), &toonSmoothness, 0.01f, 0.0f, 0.5f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
		EditorLabels::Help("toonSmoothness");
		ImGui::ColorEdit3(EditorLabels::Label("rimColor"), &rimColor.x);
		EditorLabels::Help("rimColor");
		ImGui::DragFloat(EditorLabels::Label("rimIntensity"), &rimIntensity, 0.01f, 0.0f, 10.0f);
		EditorLabels::Help("rimIntensity");
		ImGui::DragFloat(EditorLabels::Label("rimPower"), &rimPower, 0.05f, 0.1f, 16.0f);
		EditorLabels::Help("rimPower");

		// --- 段ごとの塗り方（網点・ハッチング） ---
		ImGui::TextUnformatted(EditorLabels::Label("toonBandFills"));
		EditorLabels::Help("toonBandFills"); 
		for (int level = 0; level <= toonSteps; ++level) {
			const std::string current = level < static_cast<int>(toonBandFills.size()) ? toonBandFills[level] : "solid";
			const std::string label = "段 " + std::to_string(level) + (level == 0 ? "(いちばん暗い)" : level == toonSteps ? "(いちばん明るい)" : "") + "##fill" + std::to_string(level);
			if (ImGui::BeginCombo(label.c_str(), current.c_str())) {
				for (const char* f : kBandFillNames) {
					if (ImGui::Selectable(f, current == f)) {
						if (static_cast<int>(toonBandFills.size()) <= level) { toonBandFills.resize(level + 1, "solid"); }
						toonBandFills[level] = f;
					}
				}
				ImGui::EndCombo();
			}
		}
		ImGui::ColorEdit3(EditorLabels::Label("toonInkColor"), &toonInkColor.x);
		EditorLabels::Help("toonInkColor");
		ImGui::DragFloat(EditorLabels::Label("halftoneSize"), &halftoneSize, 0.1f, 2.0f, 64.0f);
		EditorLabels::Help("halftoneSize");
		ImGui::DragFloat(EditorLabels::Label("halftoneAngle"), &halftoneAngle, 0.5f, -180.0f, 180.0f);
		EditorLabels::Help("halftoneAngle");
		ImGui::DragFloat(EditorLabels::Label("halftoneDot"), &halftoneDot, 0.01f, 0.0f, 1.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
		EditorLabels::Help("halftoneDot");
		ImGui::DragFloat(EditorLabels::Label("hatchSpacing"), &hatchSpacing, 0.1f, 2.0f, 64.0f);
		EditorLabels::Help("hatchSpacing");
		ImGui::DragFloat(EditorLabels::Label("hatchWidth"), &hatchWidth, 0.01f, 0.0f, 1.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
		EditorLabels::Help("hatchWidth");
		ImGui::DragFloat(EditorLabels::Label("hatchAngle"), &hatchAngle, 0.5f, -180.0f, 180.0f);
		EditorLabels::Help("hatchAngle");

		// --- Phong ---
		ImGui::SeparatorText("Phong（shading: phong）");
		ImGui::DragFloat(EditorLabels::Label("shininess"), &shininess, 0.5f, 1.0f, 512.0f);
		EditorLabels::Help("shininess");
		ImGui::DragFloat(EditorLabels::Label("specularStrength"), &specularStrength, 0.01f, 0.0f, 4.0f);
		EditorLabels::Help("specularStrength");

		// --- 輪郭線 ---
		ImGui::SeparatorText("輪郭線（どの描き方でも）");
		ImGui::DragFloat(EditorLabels::Label("outlineWidth"), &outlineWidth, 0.001f, 0.0f, 1.0f, "%.3f");
		EditorLabels::Help("outlineWidth");
		ImGui::ColorEdit3(EditorLabels::Label("outlineColor"), &outlineColor.x);
		EditorLabels::Help("outlineColor");
		ImGui::Checkbox(EditorLabels::Label("outlineFromCenter"), &outlineFromCenter);
		EditorLabels::Help("outlineFromCenter");
#endif
	}

	//=============================================================================
	// Animation 部品
	//=============================================================================


	// ===== JSON から読む =====
	void AnimationComponent::Load(const json& j) {
		clip = j.value("clip", clip);
		speed = j.value("speed", speed);
		loop = j.value("loop", loop);
		fadeSeconds = j.value("fadeSeconds", fadeSeconds);
		upperClip = j.value("upperClip", upperClip);
		upperRoot = j.value("upperRoot", upperRoot);
		upperLoop = j.value("upperLoop", upperLoop);
		upperFadeSeconds = j.value("upperFadeSeconds", upperFadeSeconds);
		// 頼みなので保存しない（C# の PlayAnimation(restart: true)）
		runtime.requestRestart |= j.value("restart", false);
		runtime.requestUpperRestart |= j.value("upperRestart", false);
	}

	// ===== JSON に書く =====
	json AnimationComponent::Save() const {
		return { { "clip", clip }, { "speed", speed }, { "loop", loop }, { "fadeSeconds", fadeSeconds },
			{ "upperClip", upperClip }, { "upperRoot", upperRoot }, { "upperLoop", upperLoop }, { "upperFadeSeconds", upperFadeSeconds } };
	}

	// ===== Inspector の欄 =====
	void AnimationComponent::Inspect() {
#ifdef USE_IMGUI
		// --- 全身のクリップ ---
		auto clipCombo = [&](const char* key, std::string& value, const char* emptyLabel) {
			if (ImGui::BeginCombo(EditorLabels::Label(key), value.empty() ? emptyLabel : value.c_str())) {
				if (ImGui::Selectable(emptyLabel, value.empty())) { value.clear(); }
				for (const std::string& name : runtime.clips) {
					if (ImGui::Selectable(name.c_str(), value == name)) { value = name; }
				}
				ImGui::EndCombo();
			}
			EditorLabels::Help(key);
		};
		clipCombo("clip", clip, "（最初のクリップ）");
		ImGui::DragFloat(EditorLabels::Label("speed"), &speed, 0.01f, 0.0f, 10.0f, "%.2f");
		EditorLabels::Help("speed");
		ImGui::Checkbox(EditorLabels::Label("loop"), &loop);
		EditorLabels::Help("loop");
		ImGui::DragFloat(EditorLabels::Label("fadeSeconds"), &fadeSeconds, 0.01f, 0.0f, 5.0f, "%.2f");
		EditorLabels::Help("fadeSeconds");

		// --- 上半身のクリップ ---
		clipCombo("upperClip", upperClip, "（流さない）");
		if (ImGui::BeginCombo(EditorLabels::Label("upperRoot"), upperRoot.c_str())) {
			for (const std::string& name : runtime.joints) {
				if (ImGui::Selectable(name.c_str(), upperRoot == name)) { upperRoot = name; }
			}
			ImGui::EndCombo();
		}
		EditorLabels::Help("upperRoot");
		ImGui::Checkbox(EditorLabels::Label("upperLoop"), &upperLoop);
		EditorLabels::Help("upperLoop");
		ImGui::DragFloat(EditorLabels::Label("upperFadeSeconds"), &upperFadeSeconds, 0.01f, 0.0f, 5.0f, "%.2f");
		EditorLabels::Help("upperFadeSeconds");

		// --- 姿勢を見る ---
		// 止めたまま姿勢を見る（保存しない。再生中は流れている時間が優先）
		ImGui::SeparatorText("姿勢を見る");
		if (runtime.played) {
			ImGui::TextDisabled("再生を止めると動かせます");
		} else if (runtime.durationSeconds > 0.0f) {
			ImGui::DragFloat("時間（秒）", &runtime.previewSeconds, 0.01f, 0.0f, runtime.durationSeconds, "%.3f", ImGuiSliderFlags_AlwaysClamp);
			ImGui::SetItemTooltip("このクリップのこの時間の姿勢を、シーンの中で見る");
			ImGui::Text("%.0f / %.0f フレーム（60 で 1 秒）", runtime.previewSeconds * 60.0f, runtime.durationSeconds * 60.0f);
		} else {
			ImGui::TextDisabled("クリップがありません");
		}
#endif
	}

	//=============================================================================
	// BoneAttachment 部品
	//=============================================================================


	// ===== JSON から読む =====
	void BoneAttachmentComponent::Load(const json& j) {
		joint = j.value("joint", joint);
	}

	// ===== JSON に書く =====
	json BoneAttachmentComponent::Save() const {
		return { { "joint", joint } };
	}

	//=============================================================================
	// Camera 部品
	//=============================================================================


	// ===== JSON から読む =====
	void CameraComponent::Load(const json& j) {
		fovDegrees = j.value("fov", fovDegrees);
		nearZ = j.value("near", nearZ);
		farZ = j.value("far", farZ);
		active = j.value("active", active);
		priority = j.value("priority", priority);
		blendSeconds = (std::max)(0.0f, j.value("blendSeconds", blendSeconds));
		blendEase = j.value("blendEase", blendEase);
		shakeMaxOffset = (std::max)(0.0f, j.value("shakeMaxOffset", shakeMaxOffset));
		shakeMaxDegrees = (std::max)(0.0f, j.value("shakeMaxDegrees", shakeMaxDegrees));
	}

	// ===== JSON に書く =====
	json CameraComponent::Save() const {
		json j = { { "fov", fovDegrees }, { "near", nearZ }, { "far", farZ }, { "active", active } };
		// 切り替えと揺れのキーは、既定のままなら書かない（今のシーンのファイルを変えないように）
		if (priority != 0) { j["priority"] = priority; }
		if (blendSeconds != 0.0f) { j["blendSeconds"] = blendSeconds; }
		if (blendEase != "inOut") { j["blendEase"] = blendEase; }
		if (shakeMaxOffset != 0.25f) { j["shakeMaxOffset"] = shakeMaxOffset; }
		if (shakeMaxDegrees != 2.5f) { j["shakeMaxDegrees"] = shakeMaxDegrees; }
		return j;
	}

	// ===== Inspector の欄 =====
	void CameraComponent::Inspect() {
#ifdef USE_IMGUI
		// --- 見え方 ---
		ImGui::DragFloat(EditorLabels::Label("fov"), &fovDegrees, 0.2f, 5.0f, 170.0f);
		EditorLabels::Help("fov");
		ImGui::DragFloat(EditorLabels::Label("near"), &nearZ, 0.01f, 0.01f, 10.0f);
		EditorLabels::Help("near");
		ImGui::DragFloat(EditorLabels::Label("far"), &farZ, 1.0f, 1.0f, 10000.0f);
		EditorLabels::Help("far");

		// --- 切り替えと揺れ ---
		ImGui::Checkbox(EditorLabels::Label("active"), &active);
		EditorLabels::Help("active");
		ImGui::DragInt(EditorLabels::Label("priority"), &priority);
		EditorLabels::Help("priority");
		ImGui::DragFloat(EditorLabels::Label("blendSeconds"), &blendSeconds, 0.01f, 0.0f, 10.0f, "%.2f");
		EditorLabels::Help("blendSeconds");
		if (ImGui::BeginCombo(EditorLabels::Label("blendEase"), blendEase.c_str())) {
			for (const char* name : UIEase::Names()) {
				if (ImGui::Selectable(name, blendEase == name)) { blendEase = name; }
			}
			ImGui::EndCombo();
		}
		EditorLabels::Help("blendEase");
		ImGui::DragFloat(EditorLabels::Label("shakeMaxOffset"), &shakeMaxOffset, 0.01f, 0.0f, 5.0f, "%.2f");
		EditorLabels::Help("shakeMaxOffset");
		ImGui::DragFloat(EditorLabels::Label("shakeMaxDegrees"), &shakeMaxDegrees, 0.1f, 0.0f, 45.0f, "%.1f");
		EditorLabels::Help("shakeMaxDegrees");
		if (runtime.used) { ImGui::TextDisabled("このカメラで描いている（優先度 %d）", runtime.effectivePriority); }
#endif
	}

	//=============================================================================
	// DirectionalLight 部品
	//=============================================================================


	// ===== JSON から読む =====
	void DirectionalLightComponent::Load(const json& j) {
		color = ReadVector4(j, "color", color);
		direction = ReadVector3(j, "direction", direction);
		intensity = j.value("intensity", intensity);
		shadows = j.value("shadows", shadows);
		shadowSoftness = j.value("shadowSoftness", shadowSoftness);
	}

	// ===== JSON に書く =====
	json DirectionalLightComponent::Save() const {
		return {
			{ "color", WriteVector4(color) }, { "direction", WriteVector3(direction) }, { "intensity", intensity },
			{ "shadows", shadows }, { "shadowSoftness", shadowSoftness },
		};
	}

	// ===== Inspector の欄 =====
	void DirectionalLightComponent::Inspect() {
#ifdef USE_IMGUI
		ImGui::ColorEdit4(EditorLabels::Label("color"), &color.x);
		EditorLabels::Help("color");
		ImGui::DragFloat3(EditorLabels::Label("direction"), &direction.x, 0.01f, -1.0f, 1.0f);
		EditorLabels::Help("direction");
		ImGui::DragFloat(EditorLabels::Label("intensity"), &intensity, 0.01f, 0.0f, 10.0f);
		EditorLabels::Help("intensity");
		ImGui::Checkbox(EditorLabels::Label("shadows"), &shadows);
		EditorLabels::Help("shadows");
		ImGui::DragFloat(EditorLabels::Label("shadowSoftness"), &shadowSoftness, 0.01f, 0.0f, 10.0f);
		EditorLabels::Help("shadowSoftness");
#endif
	}

	//=============================================================================
	// PointLight 部品（編集欄は書かない。Save の JSON から自動で出る）
	//=============================================================================


	// ===== JSON から読む =====
	void PointLightComponent::Load(const json& j) {
		color = ReadVector3(j, "color", color);
		intensity = j.value("intensity", intensity);
		range = j.value("range", range);
		shadows = j.value("shadows", shadows);
	}

	// ===== JSON に書く =====
	json PointLightComponent::Save() const {
		return { { "color", WriteVector3(color) }, { "intensity", intensity }, { "range", range }, { "shadows", shadows } };
	}

	//=============================================================================
	// SpotLight 部品（編集欄は書かない。Save の JSON から自動で出る）
	//=============================================================================


	// ===== JSON から読む =====
	void SpotLightComponent::Load(const json& j) {
		color = ReadVector3(j, "color", color);
		intensity = j.value("intensity", intensity);
		range = j.value("range", range);
		angle = j.value("angle", angle);
		innerAngle = j.value("innerAngle", innerAngle);
		shadows = j.value("shadows", shadows);
	}

	// ===== JSON に書く =====
	json SpotLightComponent::Save() const {
		return {
			{ "color", WriteVector3(color) }, { "intensity", intensity }, { "range", range },
			{ "angle", angle }, { "innerAngle", innerAngle }, { "shadows", shadows },
		};
	}

	//=============================================================================
	// AmbientOcclusion 部品
	//=============================================================================


	// ===== JSON から読む =====
	void AmbientOcclusionComponent::Load(const json& j) {
		radius = j.value("radius", radius);
		samples = j.value("samples", samples);
		strength = j.value("strength", strength);
	}

	// ===== JSON に書く =====
	json AmbientOcclusionComponent::Save() const {
		return { { "radius", radius }, { "samples", samples }, { "strength", strength } };
	}

	//=============================================================================
	// Fog 部品
	//=============================================================================


	// ===== JSON から読む =====
	void FogComponent::Load(const json& j) {
		// 範囲外の外は寄せる
		density = (std::max)(j.value("density", density), 0.0f);
		heightFalloff = (std::clamp)(j.value("heightFalloff", heightFalloff), 0.0f, 10.0f);
		baseHeight = j.value("baseHeight", baseHeight);
		startDistance = (std::max)(j.value("startDistance", startDistance), 0.0f);
		maxOpacity = (std::clamp)(j.value("maxOpacity", maxOpacity), 0.0f, 1.0f);
		color = ReadVector3(j, "color", color);
		intensity = (std::max)(j.value("intensity", intensity), 0.0f);
		fromSky = j.value("fromSky", fromSky);
	}

	// ===== JSON に書く =====
	json FogComponent::Save() const {
		return {
			{ "density", density }, { "heightFalloff", heightFalloff }, { "baseHeight", baseHeight },
			{ "startDistance", startDistance }, { "maxOpacity", maxOpacity },
			{ "color", WriteVector3(color) }, { "intensity", intensity }, { "fromSky", fromSky },
		};
	}

	//=============================================================================
	// PostProcess 部品（編集欄は書かない。Save の JSON から自動で出る）
	//=============================================================================


	namespace {
		// ===== 効果のまとまりを取る =====
		/// <summary>効果のまとまり（"vignette": {...}）を返す。無い・形が違えば空</summary>
		const json& Group(const json& j, const char* key) {
			static const json kEmpty = json::object();
			const auto it = j.find(key);
			return (it != j.end() && it->is_object()) ? *it : kEmpty;
		}

		// ===== JSON の2つの数を読む =====
		MyMath::Vector2 ReadVector2(const json& j, const char* key, const MyMath::Vector2& defaultValue) {
			const auto it = j.find(key);
			if (it == j.end() || !it->is_array() || it->size() < 2 || !(*it)[0].is_number() || !(*it)[1].is_number()) { return defaultValue; }
			return { (*it)[0].get<float>(), (*it)[1].get<float>() };
		}
	}

	// ===== JSON から読む =====
	void PostProcessComponent::Load(const json& j) {
		// --- 露出とトーンマップ ---
		const std::string previous = tonemap;
		exposure = j.value("exposure", exposure);
		tonemap = j.value("tonemap", tonemap);
		if (tonemap != previous) { runtime.reported = false; }

		// --- ブルーム ---
		// ブルーム: 新しい形は "bloom": { ... }。旧い形（"bloom": true/false と平らな bloomThreshold など）も読む
		if (const auto it = j.find("bloom"); it != j.end() && it->is_boolean() && !it->get<bool>()) { bloom.intensity = 0.0f; }
		bloom.intensity = j.value("bloomIntensity", bloom.intensity);
		bloom.threshold = j.value("bloomThreshold", bloom.threshold);
		bloom.radius = j.value("bloomRadius", bloom.radius);
		const json& b = Group(j, "bloom");
		bloom.intensity = b.value("intensity", bloom.intensity);
		bloom.threshold = b.value("threshold", bloom.threshold);
		bloom.radius = b.value("radius", bloom.radius);

		// --- 画面の効果 ---
		const json& g = Group(j, "colorGrading");
		colorGrading.saturation = g.value("saturation", colorGrading.saturation);
		colorGrading.contrast = g.value("contrast", colorGrading.contrast);
		colorGrading.temperature = g.value("temperature", colorGrading.temperature);
		colorGrading.tint = g.value("tint", colorGrading.tint);
		colorGrading.filterColor = ReadVector3(g, "filterColor", colorGrading.filterColor);

		const json& v = Group(j, "vignette");
		vignette.intensity = v.value("intensity", vignette.intensity);
		vignette.smoothness = v.value("smoothness", vignette.smoothness);
		vignette.color = ReadVector3(v, "color", vignette.color);

		chromaticAberration.intensity = Group(j, "chromaticAberration").value("intensity", chromaticAberration.intensity);

		const json& r = Group(j, "radialBlur");
		radialBlur.intensity = r.value("intensity", radialBlur.intensity);
		radialBlur.center = ReadVector2(r, "center", radialBlur.center);

		const json& gr = Group(j, "grain");
		grain.intensity = gr.value("intensity", grain.intensity);
		grain.size = gr.value("size", grain.size);

		const json& f = Group(j, "flash");
		flash.intensity = f.value("intensity", flash.intensity);
		flash.color = ReadVector3(f, "color", flash.color);
	}

	// ===== JSON に書く =====
	json PostProcessComponent::Save() const {
		// 色のキーは color / ...Color（インスペクタで色の欄になる）
		return {
			{ "exposure", exposure }, { "tonemap", tonemap },
			{ "bloom", { { "intensity", bloom.intensity }, { "threshold", bloom.threshold }, { "radius", bloom.radius } } },
			{ "colorGrading", { { "saturation", colorGrading.saturation }, { "contrast", colorGrading.contrast },
				{ "temperature", colorGrading.temperature }, { "tint", colorGrading.tint }, { "filterColor", WriteVector3(colorGrading.filterColor) } } },
			{ "vignette", { { "intensity", vignette.intensity }, { "smoothness", vignette.smoothness }, { "color", WriteVector3(vignette.color) } } },
			{ "chromaticAberration", { { "intensity", chromaticAberration.intensity } } },
			{ "radialBlur", { { "intensity", radialBlur.intensity }, { "center", json::array({ radialBlur.center.x, radialBlur.center.y }) } } },
			{ "grain", { { "intensity", grain.intensity }, { "size", grain.size } } },
			{ "flash", { { "intensity", flash.intensity }, { "color", WriteVector3(flash.color) } } },
		};
	}
}
