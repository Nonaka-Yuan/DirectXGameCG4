#include "HudLayout.h"
#include "externals/nlohmann/json.hpp"
#include <Windows.h>
#include <fstream>

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

using namespace MyMath;
using json = nlohmann::json;

namespace {
	void Warn(const std::string& message) {
		OutputDebugStringA(("[HudLayout] " + message + "\n").c_str());
	}

	// --- 読み書き（キーが無ければ既定値を残す） ---

	void ReadFloat(const json& node, const char* key, float& target) {
		auto found = node.find(key);
		if (found != node.end() && found->is_number()) {
			target = found->get<float>();
		}
	}

	void ReadInt(const json& node, const char* key, int& target) {
		auto found = node.find(key);
		if (found != node.end() && found->is_number_integer()) {
			target = found->get<int>();
		}
	}

	void ReadBool(const json& node, const char* key, bool& target) {
		auto found = node.find(key);
		if (found != node.end() && found->is_boolean()) {
			target = found->get<bool>();
		}
	}

	void ReadVector2(const json& node, const char* key, Vector2& target) {
		auto found = node.find(key);
		if (found == node.end() || !found->is_array() || found->size() < 2) {
			return;
		}
		target.x = (*found)[0].get<float>();
		target.y = (*found)[1].get<float>();
	}

	json WriteVector2(const Vector2& value) {
		return json::array({ value.x, value.y });
	}

	void ReadRect(const json& node, const char* key, HudRect& target) {
		auto found = node.find(key);
		if (found == node.end() || !found->is_object()) {
			return;
		}
		ReadVector2(*found, "position", target.position);
		ReadVector2(*found, "size", target.size);
	}

	json WriteRect(const HudRect& rect) {
		return json{
			{ "position", WriteVector2(rect.position) },
			{ "size", WriteVector2(rect.size) },
		};
	}

	void ReadBar(const json& node, const char* key, HudBar& target) {
		auto found = node.find(key);
		if (found == node.end() || !found->is_object()) {
			return;
		}
		ReadVector2(*found, "position", target.position);
		ReadVector2(*found, "size", target.size);
		ReadFloat(*found, "skew", target.skew);
	}

	json WriteBar(const HudBar& bar) {
		return json{
			{ "position", WriteVector2(bar.position) },
			{ "size", WriteVector2(bar.size) },
			{ "skew", bar.skew },
		};
	}

	void ReadText(const json& node, const char* key, HudText& target) {
		auto found = node.find(key);
		if (found == node.end() || !found->is_object()) {
			return;
		}
		ReadVector2(*found, "position", target.position);
		ReadFloat(*found, "height", target.height);
		ReadFloat(*found, "aspect", target.aspect);
		ReadFloat(*found, "spacing", target.spacing);
	}

	json WriteText(const HudText& text) {
		return json{
			{ "position", WriteVector2(text.position) },
			{ "height", text.height },
			{ "aspect", text.aspect },
			{ "spacing", text.spacing },
		};
	}
}

bool HudLayout::Load(HudLayout& out, const std::string& filePath) {
	std::ifstream file(filePath);
	if (!file.is_open()) {
		// 無くても困らない。既定値のまま動く
		return false;
	}

	json root;
	try {
		file >> root;
	} catch (const json::exception& error) {
		Warn(std::string("failed to parse ") + filePath + " : " + error.what());
		return false;
	}

	ReadFloat(root, "lockTargetSize", out.lockTargetSize);
	ReadFloat(root, "lockSubSize", out.lockSubSize);
	ReadVector2(root, "lockMarkerOffset", out.lockMarkerOffset);
	ReadRect(root, "minimap", out.minimap);
	ReadFloat(root, "minimapRange", out.minimapRange);
	ReadFloat(root, "minimapInset", out.minimapInset);
	ReadFloat(root, "minimapSelfSize", out.minimapSelfSize);
	ReadFloat(root, "minimapEnemySize", out.minimapEnemySize);
	ReadBool(root, "minimapClampOutside", out.minimapClampOutside);
	ReadBool(root, "minimapUseCameraYaw", out.minimapUseCameraYaw);

	ReadRect(root, "hpConsole", out.hpConsole);
	ReadRect(root, "boostConsole", out.boostConsole);
	ReadRect(root, "weaponConsole", out.weaponConsole);

	ReadBar(root, "hpBar", out.hpBar);
	ReadBar(root, "boostBar", out.boostBar);
	ReadBar(root, "downBar", out.downBar);

	ReadText(root, "hpNumber", out.hpNumber);
	ReadText(root, "ammoNumber", out.ammoNumber);
	ReadBar(root, "ammoBar", out.ammoBar);
	ReadVector2(root, "ammoRowOffset", out.ammoRowOffset);
	ReadInt(root, "ammoDigits", out.ammoDigits);

	ReadRect(root, "controlGuide", out.controlGuide);
	ReadRect(root, "weaponPrompt", out.weaponPrompt);
	ReadRect(root, "weaponIcon", out.weaponIcon);
	ReadBool(root, "showControlGuide", out.showControlGuide);
	ReadBool(root, "controlGuideKeepAspect", out.controlGuideKeepAspect);

	ReadFloat(root, "hpCountRate", out.hpCountRate);
	ReadFloat(root, "hpCountMinSpeed", out.hpCountMinSpeed);

	ReadFloat(root, "enemyHpHeight", out.enemyHpHeight);
	ReadFloat(root, "enemyHpSubScale", out.enemyHpSubScale);
	ReadVector2(root, "enemyHpOffset", out.enemyHpOffset);

	ReadBool(root, "useSpriteDigits", out.useSpriteDigits);
	ReadBool(root, "useDigitCells", out.useDigitCells);
	ReadVector2(root, "digitSheetSize", out.digitSheetSize);
	ReadInt(root, "digitColumns", out.digitColumns);
	ReadInt(root, "digitRows", out.digitRows);

	// 数字1文字ずつの切り出し位置。10個そろっていなければ既定値のまま
	auto cells = root.find("digitCells");
	if (cells != root.end() && cells->is_array() && cells->size() >= 10) {
		for (int i = 0; i < 10; ++i) {
			const json& cell = (*cells)[i];
			if (!cell.is_array() || cell.size() < 4) {
				continue;
			}
			out.digitCells[i].x = cell[0].get<float>();
			out.digitCells[i].y = cell[1].get<float>();
			out.digitCells[i].width = cell[2].get<float>();
			out.digitCells[i].height = cell[3].get<float>();
		}
	}

	// 0や負の値が入ると割り算で壊れるので、ここで最低限だけ守る
	out.digitColumns = (out.digitColumns > 0) ? out.digitColumns : 1;
	out.digitRows = (out.digitRows > 0) ? out.digitRows : 1;
	out.ammoDigits = (out.ammoDigits > 0) ? out.ammoDigits : 1;

	return true;
}

bool HudLayout::Save(const HudLayout& layout, const std::string& filePath) {
	json root;

	root["lockTargetSize"] = layout.lockTargetSize;
	root["lockSubSize"] = layout.lockSubSize;
	root["lockMarkerOffset"] = WriteVector2(layout.lockMarkerOffset);
	root["minimap"] = WriteRect(layout.minimap);
	root["minimapRange"] = layout.minimapRange;
	root["minimapInset"] = layout.minimapInset;
	root["minimapSelfSize"] = layout.minimapSelfSize;
	root["minimapEnemySize"] = layout.minimapEnemySize;
	root["minimapClampOutside"] = layout.minimapClampOutside;
	root["minimapUseCameraYaw"] = layout.minimapUseCameraYaw;

	root["hpConsole"] = WriteRect(layout.hpConsole);
	root["boostConsole"] = WriteRect(layout.boostConsole);
	root["weaponConsole"] = WriteRect(layout.weaponConsole);

	root["hpBar"] = WriteBar(layout.hpBar);
	root["boostBar"] = WriteBar(layout.boostBar);
	root["downBar"] = WriteBar(layout.downBar);

	root["hpNumber"] = WriteText(layout.hpNumber);
	root["ammoNumber"] = WriteText(layout.ammoNumber);
	root["ammoBar"] = WriteBar(layout.ammoBar);
	root["ammoRowOffset"] = WriteVector2(layout.ammoRowOffset);
	root["ammoDigits"] = layout.ammoDigits;

	root["controlGuide"] = WriteRect(layout.controlGuide);
	root["weaponPrompt"] = WriteRect(layout.weaponPrompt);
	root["weaponIcon"] = WriteRect(layout.weaponIcon);
	root["showControlGuide"] = layout.showControlGuide;
	root["controlGuideKeepAspect"] = layout.controlGuideKeepAspect;

	root["hpCountRate"] = layout.hpCountRate;
	root["hpCountMinSpeed"] = layout.hpCountMinSpeed;

	root["enemyHpHeight"] = layout.enemyHpHeight;
	root["enemyHpSubScale"] = layout.enemyHpSubScale;
	root["enemyHpOffset"] = WriteVector2(layout.enemyHpOffset);

	root["useSpriteDigits"] = layout.useSpriteDigits;
	root["useDigitCells"] = layout.useDigitCells;
	root["digitSheetSize"] = WriteVector2(layout.digitSheetSize);
	root["digitColumns"] = layout.digitColumns;
	root["digitRows"] = layout.digitRows;

	json cells = json::array();
	for (const HudDigitCell& cell : layout.digitCells) {
		cells.push_back(json::array({ cell.x, cell.y, cell.width, cell.height }));
	}
	root["digitCells"] = cells;

	std::ofstream file(filePath);
	if (!file.is_open()) {
		Warn(std::string("failed to open ") + filePath + " for writing");
		return false;
	}
	file << root.dump(2) << std::endl;
	return true;
}

void HudLayout::DrawImGui() {
#ifdef _DEBUG
	auto editRect = [](const char* label, HudRect& rect) {
		ImGui::PushID(label);
		ImGui::SeparatorText(label);
		ImGui::DragFloat2("Position", &rect.position.x, 1.0f);
		ImGui::DragFloat2("Size", &rect.size.x, 1.0f, 1.0f, 4000.0f);
		ImGui::PopID();
	};

	auto editBar = [](const char* label, HudBar& bar) {
		ImGui::PushID(label);
		ImGui::SeparatorText(label);
		ImGui::DragFloat2("Position", &bar.position.x, 1.0f);
		ImGui::DragFloat2("Size", &bar.size.x, 1.0f, 1.0f, 4000.0f);
		ImGui::DragFloat("Skew", &bar.skew, 0.5f, -200.0f, 200.0f);
		ImGui::PopID();
	};

	auto editText = [](const char* label, HudText& text) {
		ImGui::PushID(label);
		ImGui::SeparatorText(label);
		ImGui::DragFloat2("Position", &text.position.x, 1.0f);
		ImGui::DragFloat("Height", &text.height, 0.5f, 4.0f, 400.0f);
		ImGui::DragFloat("Aspect", &text.aspect, 0.01f, 0.1f, 3.0f);
		ImGui::DragFloat("Spacing", &text.spacing, 0.01f, -0.5f, 2.0f);
		ImGui::PopID();
	};

	if (ImGui::TreeNode("Lock On Markers")) {
		ImGui::DragFloat("Target Size", &lockTargetSize, 1.0f, 8.0f, 800.0f);
		ImGui::DragFloat("Sub Size", &lockSubSize, 1.0f, 8.0f, 800.0f);
		ImGui::DragFloat2("Marker Offset", &lockMarkerOffset.x, 0.5f);
		ImGui::TreePop();
	}

	if (ImGui::TreeNode("Minimap")) {
		editRect("Frame", minimap);
		ImGui::SeparatorText("Radar");
		ImGui::DragFloat("Range (world)", &minimapRange, 1.0f, 10.0f, 5000.0f);
		ImGui::DragFloat("Inset", &minimapInset, 0.5f, 0.0f, 200.0f);
		ImGui::DragFloat("Self Size", &minimapSelfSize, 0.5f, 2.0f, 200.0f);
		ImGui::DragFloat("Enemy Size", &minimapEnemySize, 0.5f, 2.0f, 200.0f);
		ImGui::Checkbox("Clamp Outside To Rim", &minimapClampOutside);
		ImGui::Checkbox("Rotate By Camera", &minimapUseCameraYaw);
		ImGui::SameLine();
		ImGui::TextDisabled("(off = machine facing)");
		ImGui::TreePop();
	}

	if (ImGui::TreeNode("Consoles")) {
		editRect("HP Console", hpConsole);
		editRect("Boost Console", boostConsole);
		editRect("Weapon Console", weaponConsole);
		ImGui::TreePop();
	}

	if (ImGui::TreeNode("Gauges")) {
		editBar("HP Bar", hpBar);
		editBar("Boost Bar", boostBar);
		editBar("Down Bar", downBar);
		ImGui::TreePop();
	}

	if (ImGui::TreeNode("Numbers")) {
		ImGui::Checkbox("Use Sprite Digits", &useSpriteDigits);
		ImGui::SameLine();
		ImGui::TextDisabled("(off = built-in segment digits)");

		ImGui::Checkbox("Use Per-Digit Cells", &useDigitCells);
		ImGui::SameLine();
		ImGui::TextDisabled("(off = even grid)");

		if (useDigitCells) {
			ImGui::DragFloat2("Sheet Size (px)", &digitSheetSize.x, 1.0f, 1.0f, 8192.0f);
			if (ImGui::TreeNode("Digit Cells (px on sheet)")) {
				// 高さを全字そろえたいことが多いので、まとめて合わせる手段を置いておく
				if (ImGui::Button("Match Height To 0")) {
					for (HudDigitCell& cell : digitCells) {
						cell.y = digitCells[0].y;
						cell.height = digitCells[0].height;
					}
				}
				for (int i = 0; i < 10; ++i) {
					ImGui::PushID(i);
					char label[8] = {};
					label[0] = static_cast<char>('0' + i);
					ImGui::DragFloat4(label, &digitCells[i].x, 0.5f);
					ImGui::PopID();
				}
				ImGui::TextDisabled("x, y, width, height");
				ImGui::TreePop();
			}
		} else {
			ImGui::DragInt("Sheet Columns", &digitColumns, 0.1f, 1, 32);
			ImGui::DragInt("Sheet Rows", &digitRows, 0.1f, 1, 32);
		}

		editText("Player HP (right aligned)", hpNumber);

		// HPの数字だけ、目標値へ少しずつ寄せる。弾数は即時のまま
		ImGui::SeparatorText("HP Count Down");
		ImGui::SliderFloat("Count Rate", &hpCountRate, 0.01f, 1.0f);
		ImGui::SameLine();
		ImGui::TextDisabled("(1.0 = instant)");
		ImGui::DragFloat("Count Min Speed", &hpCountMinSpeed, 0.1f, 0.0f, 200.0f);

		ImGui::TreePop();
	}

	if (ImGui::TreeNode("Weapon Rows")) {
		editText("Ammo (right aligned)", ammoNumber);
		editBar("Reload Bar (first row)", ammoBar);
		ImGui::DragFloat2("Row Offset", &ammoRowOffset.x, 0.5f);
		ImGui::DragInt("Digits", &ammoDigits, 0.1f, 1, 4);
		ImGui::TreePop();
	}

	if (ImGui::TreeNode("Control Guide")) {
		ImGui::Checkbox("Show", &showControlGuide);
		// ImGuiのフォントが日本語を持っていないので、表示文字列はASCIIにすること
		ImGui::TextDisabled("Xbox / keyboard share these rects (only the image swaps)");

		editRect("Top-right Guide", controlGuide);
		ImGui::Checkbox("Keep Aspect", &controlGuideKeepAspect);
		ImGui::TextDisabled("On: only Height is used. Width comes from the image");
		ImGui::TextDisabled("The right edge stays put, so a wider image grows to the left");

		ImGui::SeparatorText("Weapon Icon (first row)");
		ImGui::TextDisabled("Image path lives in resources/actions/<machine>.json (\"icon\")");
		ImGui::TextDisabled("Only Width is used - height comes from the image");
		ImGui::DragFloat2("Position##icon", &weaponIcon.position.x, 1.0f);
		ImGui::DragFloat2("Size##icon", &weaponIcon.size.x, 1.0f, 1.0f, 4000.0f);

		ImGui::SeparatorText("Weapon Prompt (first row)");
		ImGui::TextDisabled("Later rows follow \"Row Offset\" above");
		ImGui::DragFloat2("Position", &weaponPrompt.position.x, 1.0f);
		ImGui::DragFloat2("Size", &weaponPrompt.size.x, 1.0f, 1.0f, 4000.0f);
		if (ImGui::Button("Make Square")) {
			// 素材は64x64。縦横を揃えないと歪みます
			weaponPrompt.size.y = weaponPrompt.size.x;
		}

		ImGui::TreePop();
	}

	if (ImGui::TreeNode("Enemy HP")) {
		ImGui::DragFloat("Height", &enemyHpHeight, 0.5f, 4.0f, 200.0f);
		ImGui::DragFloat("Sub Scale", &enemyHpSubScale, 0.01f, 0.1f, 2.0f);
		ImGui::DragFloat2("Offset from bracket", &enemyHpOffset.x, 0.5f);
		ImGui::TreePop();
	}
#endif
}
