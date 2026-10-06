#include "ActionTable.h"
#include "externals/nlohmann/json.hpp"
#include <Windows.h>
#include <fstream>
#include <unordered_map>

using namespace MyMath;
using json = nlohmann::json;

bool ActionData::CanCancelInto(CancelTarget target) const {
	for (CancelTarget allowed : cancelInto) {
		if (allowed == target) {
			return true;
		}
	}
	return false;
}

namespace {
	/// <summary>機体名 → 技表。unique_ptr なのは Acquire が返す参照を安定させるため</summary>
	std::unordered_map<std::string, std::unique_ptr<ActionTable>>& TableCache() {
		static std::unordered_map<std::string, std::unique_ptr<ActionTable>> cache;
		return cache;
	}

	void Warn(const std::string& message) {
		OutputDebugStringA(("[ActionTable] " + message + "\n").c_str());
	}

	ActionInput ParseInput(const std::string& text) {
		if (text == "sub") { return ActionInput::Sub; }
		if (text == "melee") { return ActionInput::Melee; }
		if (text == "special") { return ActionInput::Special; }
		return ActionInput::Shot;
	}

	ReloadType ParseReloadType(const std::string& text) {
		return (text == "magazine") ? ReloadType::Magazine : ReloadType::Constant;
	}

	bool ParseCancelTarget(const std::string& text, CancelTarget& out) {
		if (text == "Step") { out = CancelTarget::Step; return true; }
		if (text == "BoostDash") { out = CancelTarget::BoostDash; return true; }
		return false;
	}

	/// <summary>キーが無ければ既定値を残す、を全型で同じ書き方にするための小物</summary>
	template <typename T>
	void ReadTo(const json& node, const char* key, T& target) {
		auto found = node.find(key);
		if (found != node.end() && !found->is_null()) {
			target = found->get<T>();
		}
	}

	void ReadVector3To(const json& node, const char* key, Vector3& target) {
		auto found = node.find(key);
		if (found == node.end() || !found->is_array() || found->size() < 3) {
			return;
		}
		target = { (*found)[0].get<float>(), (*found)[1].get<float>(), (*found)[2].get<float>() };
	}
}

const ActionTable* ActionTable::Acquire(const std::string& modelName) {
	auto& cache = TableCache();
	auto found = cache.find(modelName);
	if (found != cache.end()) {
		return found->second.get();
	}

	auto table = std::make_unique<ActionTable>();
	table->Load("resources/actions/" + modelName + ".json");

	const ActionTable* result = table.get();
	cache.emplace(modelName, std::move(table));
	return result;
}

void ActionTable::Finalize() {
	TableCache().clear();
}

void ActionTable::Load(const std::string& filePath) {
	std::ifstream file(filePath);
	if (!file.is_open()) {
		// 機体を追加した直後などJSONがまだ無い状態でも起動できるようにしておく。
		// 黙って何も出ないと原因が分からないので、必ず警告を残す
		Warn("open failed, using defaults: " + filePath);
		FillDefault();
		return;
	}

	json root;
	try {
		file >> root;
	} catch (const json::exception& e) {
		Warn("parse failed (" + std::string(e.what()) + "): " + filePath);
		FillDefault();
		return;
	}

	ReadTo(root, "defaultWeapon", defaultWeapon_);
	ReadTo(root, "muzzleJoint", muzzleJoint_);

	auto actionsNode = root.find("actions");
	if (actionsNode == root.end() || !actionsNode->is_array()) {
		Warn("no \"actions\" array: " + filePath);
		FillDefault();
		return;
	}

	for (const json& node : *actionsNode) {
		ActionData action;

		ReadTo(node, "name", action.name);

		std::string inputText = "shot";
		ReadTo(node, "input", inputText);
		action.input = ParseInput(inputText);

		ReadTo(node, "derivedOnly", action.derivedOnly);
		ReadTo(node, "weapon", action.weapon);
		ReadTo(node, "icon", action.icon);
		ReadTo(node, "sound", action.sound);

		ReadTo(node, "startup", action.startup);
		ReadTo(node, "active", action.active);
		ReadTo(node, "recovery", action.recovery);
		ReadTo(node, "canMove", action.canMove);
		ReadTo(node, "upperBody", action.upperBody);
		ReadTo(node, "aimWithArm", action.aimWithArm);
		ReadTo(node, "faceTarget", action.faceTarget);
		ReadTo(node, "cancelFrom", action.cancelFrom);
		ReadTo(node, "damage", action.damage);
		ReadTo(node, "downValue", action.downValue);
		ReadTo(node, "causesDown", action.causesDown);
		ReadTo(node, "causesStagger", action.causesStagger);

		ReadTo(node, "next", action.next);
		ReadTo(node, "deriveFrom", action.deriveFrom);
		ReadTo(node, "deriveUntil", action.deriveUntil);

		auto ammoNode = node.find("ammo");
		if (ammoNode != node.end() && ammoNode->is_object()) {
			ReadTo(*ammoNode, "max", action.ammoMax);
			ReadTo(*ammoNode, "reloadFrames", action.reloadFrames);
			// マシンガンのように1発ずつ弾倉を食う武装だけ true
			ReadTo(*ammoNode, "perBullet", action.ammoPerBullet);

			std::string typeText = "constant";
			ReadTo(*ammoNode, "type", typeText);
			action.reloadType = ParseReloadType(typeText);
		}

		auto cancelNode = node.find("cancelInto");
		if (cancelNode != node.end() && cancelNode->is_array()) {
			for (const json& entry : *cancelNode) {
				CancelTarget target{};
				if (entry.is_string() && ParseCancelTarget(entry.get<std::string>(), target)) {
					action.cancelInto.push_back(target);
				} else {
					Warn("unknown cancelInto entry in " + action.name);
				}
			}
		}

		// 技名でのキャンセル先。存在しない名前かどうかは、技表を読み終わってから確かめる
		auto cancelActionsNode = node.find("cancelActions");
		if (cancelActionsNode != node.end() && cancelActionsNode->is_array()) {
			for (const json& entry : *cancelActionsNode) {
				if (entry.is_string()) {
					action.cancelActions.push_back(entry.get<std::string>());
				} else {
					Warn("non-string cancelActions entry in " + action.name);
				}
			}
		}

		auto bulletNode = node.find("bullet");
		if (bulletNode != node.end() && bulletNode->is_object()) {
			ReadTo(*bulletNode, "sound", action.bullet.sound);
			ReadTo(*bulletNode, "speed", action.bullet.speed);
			ReadTo(*bulletNode, "lifeFrames", action.bullet.lifeFrames);
			ReadTo(*bulletNode, "radius", action.bullet.radius);
			ReadTo(*bulletNode, "homing", action.bullet.homing);
			ReadVector3To(*bulletNode, "muzzleOffset", action.bullet.muzzleOffset);
			ReadTo(*bulletNode, "burstCount", action.bullet.burstCount);
			ReadTo(*bulletNode, "burstInterval", action.bullet.burstInterval);
			ReadTo(*bulletNode, "holdFrames", action.bullet.holdFrames);
			// 手に持った銃以外から出る武装（頭部バルカンなど）はここでボーンを指す
			ReadTo(*bulletNode, "muzzleJoint", action.bullet.muzzleJoint);
			ReadTo(*bulletNode, "mirrorMuzzle", action.bullet.mirrorMuzzle);
			ReadTo(*bulletNode, "aimAlongUpperBody", action.bullet.aimAlongUpperBody);

			// 撒く武装が相手を追いかけると、狙わないという性格が消えます。
			// 「向いているほうにしか当たらない」ことが弱点なので、そこを潰さないよう気づけるようにする
			//
			// **軽い引き寄せまでは黙っています。** 撒いた弾に少し磁力を持たせるのは普通の調整で、
			// そこで毎回警告が出ると、本当に困る設定のときに気づけなくなります。
			// 閾値は「追尾と呼べる強さ」の目安（Mark.09 の 0.018 あたり）です
			constexpr float kSprayHomingLimit = 0.02f;
			if (action.bullet.aimAlongUpperBody && action.bullet.homing > kSprayHomingLimit) {
				Warn("\"" + action.name + "\": aimAlongUpperBody with strong homing "
					+ std::to_string(action.bullet.homing)
					+ "; bullets will curve back onto the target: " + filePath);
			}

			if (action.bullet.holdFrames > 0) {
				// 押しっぱなし撃ちは発数を撃った長さで決めるので burstCount を見ません。
				// 両方書いてあるのは、たいてい書き換えの途中で片方が残っている形です
				if (action.bullet.burstCount > 1) {
					Warn("\"" + action.name + "\": burstCount is ignored because holdFrames is set: "
						+ filePath);
				}
				// 上限が最低保証より短いと、押し続けても active で打ち切られます。
				// 「押しっぱなしにしたのに伸びない」で悩まないようここで気づけるようにする
				if (action.bullet.holdFrames < action.active) {
					Warn("\"" + action.name + "\": holdFrames " + std::to_string(action.bullet.holdFrames)
						+ " is shorter than active " + std::to_string(action.active)
						+ ", holding will not extend the burst: " + filePath);
				}
				// 1発ごとに減らさないと、弾数が「撃ち続けられる回数」の意味になります
				if (!action.ammoPerBullet && action.ammoMax > 0) {
					Warn("\"" + action.name + "\": holdFrames is set but ammoPerBullet is false;"
						" one whole burst costs a single round: " + filePath);
				}
			}
			// 連射は持続（active）の間だけ配られます。持続が足りないと黙って撃ち残すので、
			// 「3発と書いたのに2発しか出ない」で悩まないようここで気づけるようにする
			else if (action.bullet.burstCount > 1) {
				int needed = (action.bullet.burstCount - 1) * action.bullet.burstInterval;
				if (action.active < needed) {
					Warn("\"" + action.name + "\": active " + std::to_string(action.active)
						+ " is too short for burstCount " + std::to_string(action.bullet.burstCount)
						+ " (needs " + std::to_string(needed) + "), later shots will not fire: " + filePath);
				}
			}

			// 見た目。書かなければ length が0のままなので従来の球で描かれる
			auto beamNode = bulletNode->find("beam");
			if (beamNode != bulletNode->end() && beamNode->is_object()) {
				ReadTo(*beamNode, "length", action.bullet.beam.length);
				ReadTo(*beamNode, "radius", action.bullet.beam.radius);
				ReadTo(*beamNode, "scrollSpeed", action.bullet.beam.scrollSpeed);
				ReadTo(*beamNode, "texture", action.bullet.beam.texture);
				ReadVector3To(*beamNode, "color", action.bullet.beam.color);

				// 縁のぼかし。書かなければ radiusScale が0のままで出ない
				auto haloNode = beamNode->find("halo");
				if (haloNode != beamNode->end() && haloNode->is_object()) {
					ReadTo(*haloNode, "radiusScale", action.bullet.beam.halo.radiusScale);
					ReadTo(*haloNode, "brightness", action.bullet.beam.halo.brightness);
					ReadTo(*haloNode, "texture", action.bullet.beam.halo.texture);
					ReadVector3To(*haloNode, "color", action.bullet.beam.halo.color);
				}
			}
		}

		// "melee" を書いた時点で近接技として扱う。弾は撃たなくなる
		auto meleeNode = node.find("melee");
		if (meleeNode != node.end() && meleeNode->is_object()) {
			action.melee.enabled = true;
			ReadTo(*meleeNode, "enabled", action.melee.enabled);
			ReadTo(*meleeNode, "radius", action.melee.radius);
			ReadVector3To(*meleeNode, "offset", action.melee.offset);
		}

		auto advanceNode = node.find("advance");
		if (advanceNode != node.end() && advanceNode->is_object()) {
			ReadTo(*advanceNode, "speed", action.advance.speed);
			ReadTo(*advanceNode, "frames", action.advance.frames);
			ReadTo(*advanceNode, "maxRange", action.advance.maxRange);
			ReadTo(*advanceNode, "stopDistance", action.advance.stopDistance);
			ReadTo(*advanceNode, "clip", action.advance.clip);
		}

		actions_.push_back(std::move(action));
	}

	if (actions_.empty()) {
		Warn("\"actions\" was empty: " + filePath);
		FillDefault();
		return;
	}

	// 技名の綴り間違いは、実行してみても「派生しない」としか見えず原因を追いにくい。
	// 全部読み終わった今なら前方参照も解けるので、ここでまとめて指摘しておく
	for (const ActionData& action : actions_) {
		if (!action.next.empty() && IndexOfName(action.next) < 0) {
			Warn("\"next\" points to an unknown action: " + action.name + " -> " + action.next);
		}
		for (const std::string& name : action.cancelActions) {
			if (IndexOfName(name) < 0) {
				Warn("\"cancelActions\" points to an unknown action: " + action.name + " -> " + name);
			}
		}
	}
}

void ActionTable::FillDefault() {
	ActionData action;
	action.name = "MainShot";
	action.input = ActionInput::Shot;
	action.cancelInto = { CancelTarget::Step, CancelTarget::BoostDash };
	actions_.push_back(std::move(action));
}

const ActionData* ActionTable::Find(ActionInput input) const {
	int index = IndexOf(input);
	return (index >= 0) ? &actions_[static_cast<size_t>(index)] : nullptr;
}

int ActionTable::IndexOf(ActionInput input) const {
	for (size_t i = 0; i < actions_.size(); ++i) {
		// 格闘の2段目以降は同じ input を持つが、ボタンからは出せない
		if (actions_[i].input == input && !actions_[i].derivedOnly) {
			return static_cast<int>(i);
		}
	}
	return -1;
}

int ActionTable::IndexOfName(const std::string& name) const {
	for (size_t i = 0; i < actions_.size(); ++i) {
		if (actions_[i].name == name) {
			return static_cast<int>(i);
		}
	}
	return -1;
}

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#include <cstdio>
#include <iterator>

namespace {
	/// <summary>
	/// JSONの `muzzleOffset` の数字だけを差し替えます。
	/// </summary>
	/// <remarks>
	/// **JSONを組み立て直しません。** そうするとコメント（`_comment` など）が消え、
	/// nlohmann はキーを名前順に並べ替えるので、書いた説明の並びまで崩れます。
	/// この表は説明が本体のようなものなので、数字のところだけ文字として置き換えます。
	///
	/// 想定した書式でなければ**何もせずに false を返します**。壊すくらいなら
	/// 手で貼ってもらうほうが安全なので、探索は素直な形だけに絞ってあります。
	/// </remarks>
	bool PatchMuzzleOffset(const std::string& filePath, const std::string& actionName,
		const MyMath::Vector3& value) {

		std::ifstream in(filePath, std::ios::binary);
		if (!in) {
			return false;
		}
		std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
		in.close();

		// 目的の技の塊を探す。技名は表の中で一意なので、ここが出発点になる
		const std::string needle = "\"name\": \"" + actionName + "\"";
		const size_t actionAt = text.find(needle);
		if (actionAt == std::string::npos) {
			return false;
		}

		// 次の技が始まる位置。これを越えて探すと隣の技の銃口を書き換えてしまう
		const size_t nextAt = text.find("\"name\": \"", actionAt + needle.size());

		const size_t keyAt = text.find("\"muzzleOffset\"", actionAt);
		if (keyAt == std::string::npos) {
			return false;
		}
		if (nextAt != std::string::npos && keyAt > nextAt) {
			return false; // この技には muzzleOffset が書かれていない
		}

		const size_t open = text.find('[', keyAt);
		if (open == std::string::npos) {
			return false;
		}
		const size_t close = text.find(']', open);
		if (close == std::string::npos) {
			return false;
		}

		char buffer[96];
		std::snprintf(buffer, sizeof(buffer), "[%.3f, %.3f, %.3f]", value.x, value.y, value.z);
		text.replace(open, close - open + 1, buffer);

		std::ofstream out(filePath, std::ios::binary | std::ios::trunc);
		if (!out) {
			return false;
		}
		out << text;
		return out.good();
	}

	/// <summary>直前の保存がどうなったかの表示。機体ごとに持つほどのものではない</summary>
	std::string g_muzzleStatus;
}

void ActionTable::DrawImGui() {
	if (!ImGui::CollapsingHeader("Muzzle")) {
		return;
	}

	auto& cache = TableCache();
	if (cache.empty()) {
		ImGui::TextDisabled("no machine loaded");
		return;
	}

	// ImGuiのフォントが日本語を持っていないので、表示文字列はASCIIにすること
	ImGui::TextDisabled("Edits affect real bullets immediately (shared by all units)");
	ImGui::TextDisabled("Turn on \"Show Muzzle\" in each unit to see the sphere");

	for (auto& entry : cache) {
		const std::string& modelName = entry.first;
		ActionTable& table = *entry.second;

		ImGui::PushID(modelName.c_str());
		if (ImGui::TreeNode(modelName.c_str())) {
			// このボーンの空間でオフセットが解釈される。空なら機体ローカル
			ImGui::TextDisabled("joint : %s",
				table.muzzleJoint_.empty() ? "(machine local)" : table.muzzleJoint_.c_str());

			const std::string filePath = "resources/actions/" + modelName + ".json";
			ImGui::TextDisabled("%s", filePath.c_str());

			int shown = 0;
			for (ActionData& action : table.actions_) {
				// 格闘は弾を撃たないので銃口を持たない
				if (action.melee.enabled) {
					continue;
				}
				++shown;

				ImGui::PushID(action.name.c_str());
				ImGui::DragFloat3(action.name.c_str(), &action.bullet.muzzleOffset.x,
					0.01f, -10.0f, 10.0f);

				if (ImGui::Button("Save")) {
					const bool ok = PatchMuzzleOffset(filePath, action.name, action.bullet.muzzleOffset);
					g_muzzleStatus = ok
						? ("saved " + modelName + " / " + action.name)
						: ("SAVE FAILED (use Copy): " + modelName + " / " + action.name);
				}
				ImGui::SameLine();
				if (ImGui::Button("Copy")) {
					char line[128];
					std::snprintf(line, sizeof(line), "\"muzzleOffset\": [%.3f, %.3f, %.3f],",
						action.bullet.muzzleOffset.x,
						action.bullet.muzzleOffset.y,
						action.bullet.muzzleOffset.z);
					ImGui::SetClipboardText(line);
					g_muzzleStatus = "copied to clipboard";
				}
				ImGui::PopID();
			}

			if (shown == 0) {
				ImGui::TextDisabled("no ranged action");
			}
			ImGui::TreePop();
		}
		ImGui::PopID();
	}

	if (!g_muzzleStatus.empty()) {
		ImGui::TextDisabled("%s", g_muzzleStatus.c_str());
	}
}
#endif
