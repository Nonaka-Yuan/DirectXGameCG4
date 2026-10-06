#include "SceneLayout.h"

#include "externals/nlohmann/json.hpp"
#include <Windows.h>
#include <fstream>

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

using json = nlohmann::json;
using namespace MyMath;

namespace {
	void Warn(const std::string& message) {
		OutputDebugStringA(("[SceneLayout] " + message + "\n").c_str());
	}

	json WriteVector2(const Vector2& value) { return json::array({ value.x, value.y }); }
	json WriteVector4(const Vector4& value) {
		return json::array({ value.x, value.y, value.z, value.w });
	}

	void ReadVector2(const json& node, const char* key, Vector2& target) {
		auto found = node.find(key);
		if (found == node.end() || !found->is_array() || found->size() < 2) { return; }
		target = { (*found)[0].get<float>(), (*found)[1].get<float>() };
	}

	void ReadVector4(const json& node, const char* key, Vector4& target) {
		auto found = node.find(key);
		if (found == node.end() || !found->is_array() || found->size() < 4) { return; }
		target = { (*found)[0].get<float>(), (*found)[1].get<float>(),
			(*found)[2].get<float>(), (*found)[3].get<float>() };
	}

	template <typename T>
	void ReadTo(const json& node, const char* key, T& target) {
		auto found = node.find(key);
		if (found != node.end() && !found->is_null()) { target = found->get<T>(); }
	}

	json WriteVector3(const Vector3& value) {
		return json::array({ value.x, value.y, value.z });
	}

	void ReadVector3(const json& node, const char* key, Vector3& target) {
		auto found = node.find(key);
		if (found == node.end() || !found->is_array() || found->size() < 3) { return; }
		target = { (*found)[0].get<float>(), (*found)[1].get<float>(), (*found)[2].get<float>() };
	}

	json WriteRect(const SceneRect& rect) {
		return json{
			{ "position", WriteVector2(rect.position) },
			{ "size", WriteVector2(rect.size) },
			{ "texture", rect.texture },
			{ "color", WriteVector4(rect.color) },
			{ "keepAspect", rect.keepAspect },
		};
	}

	json WriteTitleStage(const TitleStageParams& stage) {
		json node{
			{ "model", stage.model },
			{ "position", WriteVector3(stage.position) },
			{ "rotation", WriteVector3(stage.rotation) },
			{ "scale", stage.scale },
			{ "cameraPosition", WriteVector3(stage.cameraPosition) },
			{ "cameraRotation", WriteVector3(stage.cameraRotation) },
			{ "fovDegrees", stage.fovDegrees },
			{ "spinPerFrame", stage.spinPerFrame },
			{ "veil", WriteRect(stage.veil) },
		};

		json thrusters = json::array();
		for (const TitleThruster& thruster : stage.thrusters) {
			thrusters.push_back(json{
				{ "machine", thruster.machine },
				{ "position", WriteVector3(thruster.position) },
				{ "yaw", thruster.yaw },
				{ "intensity", thruster.intensity },
			});
		}
		node["thrusters"] = thrusters;

		return node;
	}

	void ReadRect(const json& node, const char* key, SceneRect& target) {
		auto found = node.find(key);
		if (found == node.end() || !found->is_object()) { return; }
		ReadVector2(*found, "position", target.position);
		ReadVector2(*found, "size", target.size);
		ReadVector4(*found, "color", target.color);
		ReadTo(*found, "texture", target.texture);
		ReadTo(*found, "keepAspect", target.keepAspect);
	}
}

bool SceneLayout::Load(SceneLayout& out, const std::string& filePath) {
	std::ifstream file(filePath);
	if (!file.is_open()) {
		// 置く前でも起動はできる。素材のパスは空のままなので白い矩形が出ます
		Warn("open failed, using defaults: " + filePath);
		return false;
	}

	json root;
	try {
		file >> root;
	} catch (const json::exception& e) {
		Warn("parse failed (" + std::string(e.what()) + "): " + filePath);
		return false;
	}

	auto stage = root.find("titleStage");
	if (stage != root.end() && stage->is_object()) {
		ReadTo(*stage, "model", out.titleStage.model);
		ReadVector3(*stage, "position", out.titleStage.position);
		ReadVector3(*stage, "rotation", out.titleStage.rotation);
		ReadTo(*stage, "scale", out.titleStage.scale);
		ReadVector3(*stage, "cameraPosition", out.titleStage.cameraPosition);
		ReadVector3(*stage, "cameraRotation", out.titleStage.cameraRotation);
		ReadTo(*stage, "fovDegrees", out.titleStage.fovDegrees);
		ReadTo(*stage, "spinPerFrame", out.titleStage.spinPerFrame);
		ReadRect(*stage, "veil", out.titleStage.veil);

		auto thrusters = stage->find("thrusters");
		if (thrusters != stage->end() && thrusters->is_array()) {
			out.titleStage.thrusters.clear();
			for (const json& entry : *thrusters) {
				if (!entry.is_object()) { continue; }
				TitleThruster thruster;
				ReadTo(entry, "machine", thruster.machine);
				ReadVector3(entry, "position", thruster.position);
				ReadTo(entry, "yaw", thruster.yaw);
				ReadTo(entry, "intensity", thruster.intensity);
				out.titleStage.thrusters.push_back(thruster);
			}
		}
	}

	ReadRect(root, "transitionVeil", out.transitionVeil);
	ReadTo(root, "transitionFadeFrames", out.transitionFadeFrames);
	ReadRect(root, "battleDoor", out.battleDoor);
	ReadTo(root, "battleDoorFrames", out.battleDoorFrames);
	ReadRect(root, "titleLogo", out.titleLogo);
	ReadRect(root, "titlePrompt", out.titlePrompt);
	ReadRect(root, "resultClear", out.resultClear);
	ReadRect(root, "resultFailed", out.resultFailed);
	ReadRect(root, "resultVeil", out.resultVeil);
	ReadTo(root, "resultVeilFrames", out.resultVeilFrames);
	ReadRect(root, "pauseVeil", out.pauseVeil);
	ReadRect(root, "pauseBanner", out.pauseBanner);
	ReadRect(root, "menuItem", out.menuItem);

	ReadVector2(root, "menuRowOffset", out.menuRowOffset);
	ReadVector4(root, "menuSelectedColor", out.menuSelectedColor);
	ReadVector4(root, "menuNormalColor", out.menuNormalColor);
	ReadTo(root, "resultSettleFrames", out.resultSettleFrames);

	ReadTo(root, "menuOpenFrames", out.menuOpenFrames);
	ReadTo(root, "menuOpenDelayFrames", out.menuOpenDelayFrames);
	ReadTo(root, "menuOpenOvershoot", out.menuOpenOvershoot);
	ReadTo(root, "menuOpenHeightRate", out.menuOpenHeightRate);

	auto titleTextures = root.find("titleMenuTextures");
	if (titleTextures != root.end() && titleTextures->is_array()) {
		for (size_t i = 0; i < 3 && i < titleTextures->size(); ++i) {
			out.titleMenuTextures[i] = (*titleTextures)[i].get<std::string>();
		}
	}
	auto resultTextures = root.find("resultMenuTextures");
	if (resultTextures != root.end() && resultTextures->is_array()) {
		for (size_t i = 0; i < 2 && i < resultTextures->size(); ++i) {
			out.resultMenuTextures[i] = (*resultTextures)[i].get<std::string>();
		}
	}

	ReadRect(root, "decideGuide", out.decideGuide);
	auto decideTextures = root.find("decideTextures");
	if (decideTextures != root.end() && decideTextures->is_array()) {
		for (size_t i = 0; i < 2 && i < decideTextures->size(); ++i) {
			out.decideTextures[i] = (*decideTextures)[i].get<std::string>();
		}
	}

	auto pauseTextures = root.find("pauseMenuTextures");
	if (pauseTextures != root.end() && pauseTextures->is_array()) {
		for (size_t i = 0; i < 2 && i < pauseTextures->size(); ++i) {
			out.pauseMenuTextures[i] = (*pauseTextures)[i].get<std::string>();
		}
	}

	return true;
}

bool SceneLayout::Save(const SceneLayout& layout, const std::string& filePath) {
	// 既存のファイルを読んでから知っているキーだけ上書きする。
	// 白紙から組み立て直すと、JSONに書いた説明が保存のたびに消えます
	json root;
	{
		std::ifstream existing(filePath);
		if (existing.is_open()) {
			try { existing >> root; } catch (const json::exception&) { root = json::object(); }
		}
		if (!root.is_object()) { root = json::object(); }
	}

	root["titleStage"] = WriteTitleStage(layout.titleStage);
	root["transitionVeil"] = WriteRect(layout.transitionVeil);
	root["transitionFadeFrames"] = layout.transitionFadeFrames;
	root["battleDoor"] = WriteRect(layout.battleDoor);
	root["battleDoorFrames"] = layout.battleDoorFrames;
	root["titleLogo"] = WriteRect(layout.titleLogo);
	root["titlePrompt"] = WriteRect(layout.titlePrompt);
	root["resultClear"] = WriteRect(layout.resultClear);
	root["resultFailed"] = WriteRect(layout.resultFailed);
	root["resultVeil"] = WriteRect(layout.resultVeil);
	root["resultVeilFrames"] = layout.resultVeilFrames;
	root["pauseVeil"] = WriteRect(layout.pauseVeil);
	root["pauseBanner"] = WriteRect(layout.pauseBanner);
	root["menuItem"] = WriteRect(layout.menuItem);

	root["menuRowOffset"] = WriteVector2(layout.menuRowOffset);
	root["menuSelectedColor"] = WriteVector4(layout.menuSelectedColor);
	root["menuNormalColor"] = WriteVector4(layout.menuNormalColor);
	root["resultSettleFrames"] = layout.resultSettleFrames;

	root["menuOpenFrames"] = layout.menuOpenFrames;
	root["menuOpenDelayFrames"] = layout.menuOpenDelayFrames;
	root["menuOpenOvershoot"] = layout.menuOpenOvershoot;
	root["menuOpenHeightRate"] = layout.menuOpenHeightRate;

	root["titleMenuTextures"] = json::array({
		layout.titleMenuTextures[0], layout.titleMenuTextures[1], layout.titleMenuTextures[2] });
	root["resultMenuTextures"] = json::array({
		layout.resultMenuTextures[0], layout.resultMenuTextures[1] });
	root["pauseMenuTextures"] = json::array({
		layout.pauseMenuTextures[0], layout.pauseMenuTextures[1] });

	root["decideGuide"] = WriteRect(layout.decideGuide);
	root["decideTextures"] = json::array({
		layout.decideTextures[0], layout.decideTextures[1] });

	std::ofstream file(filePath);
	if (!file.is_open()) {
		// フォルダが無いと開けない。resources/Scene を作ってから保存すること
		Warn("failed to open " + filePath + " for writing");
		return false;
	}
	file << root.dump(2) << std::endl;
	return true;
}

void SceneLayout::DrawImGui() {
#ifdef _DEBUG
	// ImGuiのフォントが日本語を持っていないので、表示文字列はASCIIにすること
	auto editRect = [](const char* label, SceneRect& rect) {
		ImGui::PushID(label);
		ImGui::SeparatorText(label);
		ImGui::DragFloat2("Position", &rect.position.x, 1.0f);
		ImGui::DragFloat2("Size", &rect.size.x, 1.0f, 1.0f, 4000.0f);
		ImGui::ColorEdit4("Color", &rect.color.x);

		// 素材のパス。空のままなら白い矩形。ここに書けばその場で差し替わる
		char buffer[256] = {};
		std::snprintf(buffer, sizeof(buffer), "%s", rect.texture.c_str());
		if (ImGui::InputText("Texture", buffer, sizeof(buffer))) {
			rect.texture = buffer;
		}
		ImGui::Checkbox("Keep Aspect", &rect.keepAspect);
		ImGui::SameLine();
		ImGui::TextDisabled("(height comes from the image)");
		ImGui::PopID();
	};

	auto editTexture = [](const char* label, std::string& path) {
		char buffer[256] = {};
		std::snprintf(buffer, sizeof(buffer), "%s", path.c_str());
		if (ImGui::InputText(label, buffer, sizeof(buffer))) {
			path = buffer;
		}
	};

	ImGui::TextDisabled("Empty texture path = plain white box (placeholder)");
	ImGui::TextDisabled("A path that does not exist also falls back to white");

	if (ImGui::TreeNode("Title")) {
		ImGui::SeparatorText("Stage (3D, resources/<name>/<name>.glb)");
		editTexture("Model Name", titleStage.model);
		ImGui::TextDisabled("Empty or missing file = nothing drawn. Reload is in the Scene window");
		ImGui::DragFloat3("Model Position", &titleStage.position.x, 0.05f);
		ImGui::DragFloat3("Model Rotation", &titleStage.rotation.x, 0.01f);
		ImGui::DragFloat("Model Scale", &titleStage.scale, 0.01f, 0.001f, 100.0f);
		ImGui::DragFloat3("Camera Position", &titleStage.cameraPosition.x, 0.05f);
		ImGui::DragFloat3("Camera Rotation", &titleStage.cameraRotation.x, 0.01f);
		ImGui::SliderFloat("FOV (deg)", &titleStage.fovDegrees, 5.0f, 90.0f);
		ImGui::DragFloat("Spin / frame", &titleStage.spinPerFrame, 0.0001f, -0.05f, 0.05f, "%.4f");
		ImGui::TextDisabled("Spin turns the posed scene away from the angle you built it at");

		ImGui::SeparatorText("Thrusters");
		ImGui::TextDisabled("The picture has no bones, so each one is placed by hand");
		ImGui::TextDisabled("Position is in the model's own space and follows Model Rotation");
		for (size_t i = 0; i < titleStage.thrusters.size(); ++i) {
			TitleThruster& thruster = titleStage.thrusters[i];
			ImGui::PushID(static_cast<int>(i));
			editTexture("Machine", thruster.machine);
			ImGui::DragFloat3("Position##thruster", &thruster.position.x, 0.05f);
			ImGui::SliderFloat("Yaw##thruster", &thruster.yaw, -3.15f, 3.15f);
			ImGui::SliderFloat("Intensity", &thruster.intensity, 0.0f, 2.0f);
			ImGui::TextDisabled("0 = off. Jet shape comes from resources/effects/<machine>.json");
			ImGui::PopID();
			ImGui::Separator();
		}
		if (ImGui::Button("Add Thruster")) {
			titleStage.thrusters.push_back(
				titleStage.thrusters.empty() ? TitleThruster{} : titleStage.thrusters.back());
		}
		if (!titleStage.thrusters.empty()) {
			ImGui::SameLine();
			if (ImGui::Button("Remove Last")) { titleStage.thrusters.pop_back(); }
		}

		editRect("Sky Veil", titleStage.veil);
		ImGui::TextDisabled("Sits between the sky and the models: only the sky goes dark");
		ImGui::TextDisabled("Alpha 0 = off. A texture here can be a gradient or a vignette");

		editRect("Logo", titleLogo);
		editRect("Press Any Button", titlePrompt);
		ImGui::SeparatorText("Menu Textures");
		editTexture("1 Start", titleMenuTextures[0]);
		editTexture("2 Practice", titleMenuTextures[1]);
		editTexture("3 Quit", titleMenuTextures[2]);
		ImGui::TreePop();
	}

	if (ImGui::TreeNode("Result")) {
		editRect("Clear", resultClear);
		editRect("Failed", resultFailed);
		ImGui::DragInt("Settle Frames", &resultSettleFrames, 1, 0, 600);
		ImGui::TextDisabled("World keeps moving for this long, then the menu opens");
		ImGui::TextDisabled("60F = 1 second");

		ImGui::SeparatorText("Fade");
		editRect("Veil", resultVeil);
		ImGui::TextDisabled("Alpha here is where the fade ends. 0 = no veil at all");
		ImGui::DragInt("Veil Frames", &resultVeilFrames, 1, 0, 600);
		ImGui::TextDisabled("Starts the moment the fight ends, carries into the menu");
		ImGui::SeparatorText("Menu Textures");
		editTexture("1 Retry", resultMenuTextures[0]);
		editTexture("2 Title", resultMenuTextures[1]);
		ImGui::TreePop();
	}

	if (ImGui::TreeNode("Pause")) {
		editRect("Veil", pauseVeil);
		ImGui::TextDisabled("Covers the frozen battlefield so the menu reads");
		editRect("Banner", pauseBanner);
		ImGui::SeparatorText("Menu Textures");
		editTexture("1 Resume", pauseMenuTextures[0]);
		editTexture("2 Title", pauseMenuTextures[1]);
		ImGui::TreePop();
	}

	if (ImGui::TreeNode("Transition")) {
		ImGui::TextDisabled("Title -> battle. Fade to black, then the cockpit doors open");
		ImGui::SeparatorText("Fade out (after deciding)");
		editRect("Veil", transitionVeil);
		ImGui::DragInt("Fade Frames", &transitionFadeFrames, 0.5f, 0, 240);
		ImGui::TextDisabled("Alpha above is where it ends. 1.0 = fully black");
		ImGui::TextDisabled("Input is ignored while this runs");

		ImGui::SeparatorText("Cockpit doors (battle start)");
		editRect("Door (one half)", battleDoor);
		ImGui::DragInt("Door Frames", &battleDoorFrames, 0.5f, 0, 240);
		ImGui::TextDisabled("Two doors, full width. They slide up and down");
		ImGui::TextDisabled("Height is also how far each one slides out");
		ImGui::TextDisabled("A texture here is used on both halves");
		ImGui::TreePop();
	}

	if (ImGui::TreeNode("Decide Guide")) {
		ImGui::TextDisabled("Bottom-right. Shown on title menu / pause / result");
		editRect("Decide", decideGuide);
		ImGui::SeparatorText("Textures");
		editTexture("1 Keyboard", decideTextures[0]);
		editTexture("2 Gamepad", decideTextures[1]);
		ImGui::TextDisabled("Swaps with the last device the player touched");
		ImGui::TreePop();
	}

	if (ImGui::TreeNode("Menu")) {
		editRect("First Item", menuItem);
		ImGui::DragFloat2("Row Offset", &menuRowOffset.x, 1.0f);
		ImGui::ColorEdit4("Selected", &menuSelectedColor.x);
		ImGui::ColorEdit4("Normal", &menuNormalColor.x);

		ImGui::SeparatorText("Open (from the center outward)");
		ImGui::DragInt("Frames", &menuOpenFrames, 0.2f, 0, 60);
		ImGui::TextDisabled("0 = no animation (full size the moment it appears)");
		ImGui::DragInt("Stagger", &menuOpenDelayFrames, 0.2f, 0, 30);
		ImGui::TextDisabled("Frames between one item and the next");
		ImGui::SliderFloat("Overshoot", &menuOpenOvershoot, 0.0f, 3.0f);
		ImGui::SliderFloat("Height Rate", &menuOpenHeightRate, 0.0f, 1.0f);
		ImGui::TextDisabled("0 = width only. 1 = grows from a point");
		ImGui::TextDisabled("Replay: press Title / Battle in Jump, or reopen the pause menu");
		ImGui::TreePop();
	}
#endif
}
