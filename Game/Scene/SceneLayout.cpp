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

	json WriteRect(const SceneRect& rect) {
		return json{
			{ "position", WriteVector2(rect.position) },
			{ "size", WriteVector2(rect.size) },
			{ "texture", rect.texture },
			{ "color", WriteVector4(rect.color) },
		};
	}

	void ReadRect(const json& node, const char* key, SceneRect& target) {
		auto found = node.find(key);
		if (found == node.end() || !found->is_object()) { return; }
		ReadVector2(*found, "position", target.position);
		ReadVector2(*found, "size", target.size);
		ReadVector4(*found, "color", target.color);
		ReadTo(*found, "texture", target.texture);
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

	ReadRect(root, "titleLogo", out.titleLogo);
	ReadRect(root, "titlePrompt", out.titlePrompt);
	ReadRect(root, "resultClear", out.resultClear);
	ReadRect(root, "resultFailed", out.resultFailed);
	ReadRect(root, "pauseVeil", out.pauseVeil);
	ReadRect(root, "pauseBanner", out.pauseBanner);
	ReadRect(root, "menuItem", out.menuItem);

	ReadVector2(root, "menuRowOffset", out.menuRowOffset);
	ReadVector4(root, "menuSelectedColor", out.menuSelectedColor);
	ReadVector4(root, "menuNormalColor", out.menuNormalColor);
	ReadTo(root, "resultSettleFrames", out.resultSettleFrames);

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

	root["titleLogo"] = WriteRect(layout.titleLogo);
	root["titlePrompt"] = WriteRect(layout.titlePrompt);
	root["resultClear"] = WriteRect(layout.resultClear);
	root["resultFailed"] = WriteRect(layout.resultFailed);
	root["pauseVeil"] = WriteRect(layout.pauseVeil);
	root["pauseBanner"] = WriteRect(layout.pauseBanner);
	root["menuItem"] = WriteRect(layout.menuItem);

	root["menuRowOffset"] = WriteVector2(layout.menuRowOffset);
	root["menuSelectedColor"] = WriteVector4(layout.menuSelectedColor);
	root["menuNormalColor"] = WriteVector4(layout.menuNormalColor);
	root["resultSettleFrames"] = layout.resultSettleFrames;

	root["titleMenuTextures"] = json::array({
		layout.titleMenuTextures[0], layout.titleMenuTextures[1], layout.titleMenuTextures[2] });
	root["resultMenuTextures"] = json::array({
		layout.resultMenuTextures[0], layout.resultMenuTextures[1] });
	root["pauseMenuTextures"] = json::array({
		layout.pauseMenuTextures[0], layout.pauseMenuTextures[1] });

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
		ImGui::TextDisabled("World keeps moving for this long, then freezes");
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

	if (ImGui::TreeNode("Menu")) {
		editRect("First Item", menuItem);
		ImGui::DragFloat2("Row Offset", &menuRowOffset.x, 1.0f);
		ImGui::ColorEdit4("Selected", &menuSelectedColor.x);
		ImGui::ColorEdit4("Normal", &menuNormalColor.x);
		ImGui::TreePop();
	}
#endif
}
