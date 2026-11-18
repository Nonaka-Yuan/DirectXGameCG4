#include "EffectAsset.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <unordered_map>

#include "Base/Logger.h"

using nlohmann::json;
using MyMath::Vector3;
using MyMath::Vector4;
namespace fs = std::filesystem;

namespace EwanEngine {

	//=============================================================================
	// 乱数と値の4つの形
	//=============================================================================


	// ===== 種から 0〜1 の乱数を作る =====
	float EffectRandom01(uint32_t seed, uint32_t salt) {
		// PCG のハッシュ。整数だけで回すので、種が大きくなっても偏らない（GPUParticle と同じ）
		uint32_t state = seed * 747796405u + salt * 2891336453u + 1u;
		state = state * 747796405u + 2891336453u;
		const uint32_t word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
		return static_cast<float>(((word >> 22u) ^ word) & 0x00FFFFFFu) / 16777216.0f;
	}

	namespace {
		// ===== 緩急を掛ける =====
		float Ease(EffectEase ease, float t) {
			t = (std::clamp)(t, 0.0f, 1.0f);
			switch (ease) {
			case EffectEase::kIn: return t * t;
			case EffectEase::kOut: return 1.0f - (1.0f - t) * (1.0f - t);
			case EffectEase::kInOut: return t < 0.5f ? 2.0f * t * t : 1.0f - 2.0f * (1.0f - t) * (1.0f - t);
			default: return t;
			}
		}

		// ===== 2つの値を混ぜる（float・Vector3・Vector4） =====
		float Mix(float a, float b, float t) { return a + (b - a) * t; }
		Vector3 Mix(const Vector3& a, const Vector3& b, float t) { return a + (b - a) * t; }
		Vector4 Mix(const Vector4& a, const Vector4& b, float t) {
			return { Mix(a.x, b.x, t), Mix(a.y, b.y, t), Mix(a.z, b.z, t), Mix(a.w, b.w, t) };
		}

		// ===== 範囲から1つ選ぶ（float・Vector3・Vector4） =====
		/// <summary>範囲から1つ。ベクトルは成分ごとに別の乱数、色は2色の間を1つの割合で（色が濁らないように）</summary>
		float RandomBetween(float a, float b, uint32_t seed, uint32_t salt) { return Mix(a, b, EffectRandom01(seed, salt)); }
		Vector3 RandomBetween(const Vector3& a, const Vector3& b, uint32_t seed, uint32_t salt) {
			return { Mix(a.x, b.x, EffectRandom01(seed, salt)), Mix(a.y, b.y, EffectRandom01(seed, salt + 1)), Mix(a.z, b.z, EffectRandom01(seed, salt + 2)) };
		}
		Vector4 RandomBetween(const Vector4& a, const Vector4& b, uint32_t seed, uint32_t salt) { return Mix(a, b, EffectRandom01(seed, salt)); }

		// ===== 数だけ倍にする（秒をフレームに。ベクトルと色はそのまま） =====
		float Scaled(float v, float s) { return v * s; }
		Vector3 Scaled(const Vector3& v, float) { return v; }
		Vector4 Scaled(const Vector4& v, float) { return v; }

		//=============================================================================
		// JSON から読む
		//=============================================================================


		// ===== JSON の1つの値を読む（float・Vector3・Vector4） =====
		bool ReadScalar(const json& j, float& out) {
			if (!j.is_number()) { return false; }
			out = j.get<float>();
			return true;
		}
		bool ReadScalar(const json& j, Vector3& out) {
			if (!j.is_array() || j.size() != 3) { return false; }
			for (const json& e : j) { if (!e.is_number()) { return false; } }
			out = { j[0].get<float>(), j[1].get<float>(), j[2].get<float>() };
			return true;
		}
		/// <summary>色は [r, g, b] か [r, g, b, a]（a を省くと 1）</summary>
		bool ReadScalar(const json& j, Vector4& out) {
			if (!j.is_array() || (j.size() != 3 && j.size() != 4)) { return false; }
			for (const json& e : j) { if (!e.is_number()) { return false; } }
			out = { j[0].get<float>(), j[1].get<float>(), j[2].get<float>(), j.size() == 4 ? j[3].get<float>() : 1.0f };
			return true;
		}

		// ===== 緩急の名前を読む =====
		bool ReadEase(const std::string& name, EffectEase& out) {
			if (name == "linear") { out = EffectEase::kLinear; return true; }
			if (name == "in") { out = EffectEase::kIn; return true; }
			if (name == "out") { out = EffectEase::kOut; return true; }
			if (name == "inOut") { out = EffectEase::kInOut; return true; }
			return false;
		}

		/// <summary>読んでいる場所（問題の文に書く）と、問題を書き足す先</summary>
		struct Reader {
			std::vector<std::string>& problems;
			std::string where;

			// ===== 問題を書き足す =====
			void Problem(const std::string& message) const { problems.push_back(where + ": " + message); }

			// ===== 知らないキーを確かめる =====
			/// <summary>知らないキーを問題にする（打ち間違いが黙って既定値になるのを防ぐ）。"_" で始まるキーは書き込み用のメモ</summary>
			void CheckKeys(const json& j, std::initializer_list<const char*> known) const {
				for (const auto& [key, value] : j.items()) {
					if (key.starts_with("_")) { continue; }
					bool found = false;
					for (const char* k : known) { found |= key == k; }
					if (!found) { Problem("unknown key \"" + key + "\""); }
				}
			}

			// ===== 固定か範囲を読む =====
			/// <summary>固定か {"random": [a, b]}。from / to の中身に使う</summary>
			template <class T>
			bool ReadFixedOrRandom(const json& j, T& a, T& b, bool& random, float scale) const {
				if (ReadScalar(j, a)) { a = Scaled(a, scale); random = false; return true; }
				if (j.is_object() && j.contains("random") && j["random"].is_array() && j["random"].size() == 2
					&& ReadScalar(j["random"][0], a) && ReadScalar(j["random"][1], b)) {
					a = Scaled(a, scale);
					b = Scaled(b, scale);
					random = true;
					return true;
				}
				return false;
			}

			// ===== 値の4つの形を読む =====
			/// <summary>値の4つの形を読む。scale は秒をフレームに直すとき（60）</summary>
			template <class T>
			void ReadValue(const json& node, const char* key, EffectValue<T>& value, float scale = 1.0f) const {
				if (!node.contains(key)) { return; }
				const json& j = node[key];
				const uint32_t salt = value.salt;
				EffectValue<T> v;
				v.salt = salt;
				// --- 固定か範囲 ---
				bool random = false;
				if (ReadFixedOrRandom(j, v.a, v.b, random, scale)) {
					v.kind = random ? EffectValue<T>::Kind::kRandom : EffectValue<T>::Kind::kFixed;
					value = v;
					return;
				}
				// --- 始め → 終わり ---
				if (j.is_object() && j.contains("from") && j.contains("to")) {
					CheckKeys(j, { "from", "to", "ease" });
					v.kind = EffectValue<T>::Kind::kFromTo;
					if (!ReadFixedOrRandom(j["from"], v.a, v.b, v.fromRandom, scale) || !ReadFixedOrRandom(j["to"], v.c, v.d, v.toRandom, scale)) {
						Problem(std::string(key) + ": from / to must be a value or {\"random\": [a, b]}");
						return;
					}
					if (j.contains("ease") && (!j["ease"].is_string() || !ReadEase(j["ease"].get<std::string>(), v.ease))) {
						Problem(std::string(key) + ": ease must be \"linear\", \"in\", \"out\" or \"inOut\"");
					}
					value = v;
					return;
				}
				// --- カーブ ---
				if (j.is_object() && j.contains("curve") && j["curve"].is_array()) {
					CheckKeys(j, { "curve" });
					v.kind = EffectValue<T>::Kind::kCurve;
					for (const json& k : j["curve"]) {
						T point{};
						if (!k.is_array() || k.size() != 2 || !k[0].is_number() || !ReadScalar(k[1], point)) {
							Problem(std::string(key) + ": each curve point is [lifeRatio 0-1, value]");
							return;
						}
						v.keys.emplace_back((std::clamp)(k[0].get<float>(), 0.0f, 1.0f), Scaled(point, scale));
					}
					if (v.keys.empty()) { Problem(std::string(key) + ": the curve has no points"); return; }
					// 同じ割合の点は書いた順のまま（std::stable_sort は等しい物の並びを崩さない）
					std::stable_sort(v.keys.begin(), v.keys.end(), [](const auto& l, const auto& r) { return l.first < r.first; });
					value = v;
					return;
				}
				Problem(std::string(key) + ": write a value, {\"random\": [a, b]}, {\"from\": a, \"to\": b} or {\"curve\": [[0, a], [1, b]]}");
			}

			// ===== 時間のキーを読む（フレームか秒） =====
			/// <summary>単位を名前に書いた時間のキー（"lifeFrames" / "lifeSeconds"）。値はフレームで返す</summary>
			template <class T>
			void ReadTime(const json& node, const char* baseName, EffectValue<T>& value) const {
				const std::string frames = std::string(baseName) + "Frames";
				const std::string seconds = std::string(baseName) + "Seconds";
				if (node.contains(frames) && node.contains(seconds)) { Problem("write only one of " + frames + " / " + seconds); }
				ReadValue(node, frames.c_str(), value, 1.0f);
				ReadValue(node, seconds.c_str(), value, 60.0f);
			}

			// ===== 時間のキーを1つの数として読む =====
			float ReadTimeNumber(const json& node, const char* baseName, float fallback) const {
				EffectValue<float> v{ fallback };
				ReadTime(node, baseName, v);
				if (v.kind != EffectValue<float>::Kind::kFixed) { Problem(std::string(baseName) + ": write a plain number here"); }
				return v.a;
			}

			// ===== 数を読む =====
			float ReadNumber(const json& node, const char* key, float fallback) const {
				if (!node.contains(key)) { return fallback; }
				if (!node[key].is_number()) { Problem(std::string(key) + ": must be a number"); return fallback; }
				return node[key].get<float>();
			}

			// ===== [x, y, z] を読む =====
			Vector3 ReadVector(const json& node, const char* key, const Vector3& fallback) const {
				if (!node.contains(key)) { return fallback; }
				Vector3 v{};
				if (!ReadScalar(node[key], v)) { Problem(std::string(key) + ": must be [x, y, z]"); return fallback; }
				return v;
			}

			// ===== 真偽を読む =====
			bool ReadBool(const json& node, const char* key, bool fallback) const {
				if (!node.contains(key)) { return fallback; }
				if (!node[key].is_boolean()) { Problem(std::string(key) + ": must be true or false"); return fallback; }
				return node[key].get<bool>();
			}

			// ===== 粒に掛かる力を読む =====
			/// <summary>粒に掛かる力（drag・wind・vortex・curl・floor）</summary>
			void ReadForces(const json& j, EffectForces& forces) const {
				if (!j.is_object()) { Problem("forces must be an object"); return; }
				CheckKeys(j, { "drag", "wind", "vortex", "curl", "floor" });
				// --- 抵抗と風 ---
				forces.drag = (std::max)(0.0f, ReadNumber(j, "drag", forces.drag));
				if (j.contains("wind")) {
					const json& s = j["wind"];
					CheckKeys(s, { "velocity", "strength" });
					forces.windVelocity = ReadVector(s, "velocity", forces.windVelocity);
					forces.windStrength = (std::max)(0.0f, ReadNumber(s, "strength", 1.0f));
				}
				// --- 渦 ---
				if (j.contains("vortex")) {
					const json& s = j["vortex"];
					CheckKeys(s, { "axis", "center", "strength", "pull" });
					forces.vortexAxis = ReadVector(s, "axis", forces.vortexAxis);
					if (MyMath::Length(forces.vortexAxis) < 1e-6f) { Problem("forces.vortex.axis must not be [0, 0, 0]"); forces.vortexAxis = { 0.0f, 1.0f, 0.0f }; }
					forces.vortexAxis = MyMath::Normalize(forces.vortexAxis);
					forces.vortexCenter = ReadVector(s, "center", forces.vortexCenter);
					forces.vortexStrength = ReadNumber(s, "strength", forces.vortexStrength);
					forces.vortexPull = ReadNumber(s, "pull", forces.vortexPull);
				}
				// --- カールノイズ ---
				if (j.contains("curl")) {
					const json& s = j["curl"];
					CheckKeys(s, { "strength", "scale", "speed" });
					forces.curlStrength = ReadNumber(s, "strength", forces.curlStrength);
					forces.curlScale = (std::max)(0.001f, ReadNumber(s, "scale", forces.curlScale));
					forces.curlSpeed = ReadNumber(s, "speed", forces.curlSpeed);
				}
				// --- 床 ---
				if (j.contains("floor")) {
					const json& s = j["floor"];
					CheckKeys(s, { "height", "bounce", "friction", "kill" });
					forces.floor = ReadBool(s, "kill", false) ? EffectForces::Floor::kKill : EffectForces::Floor::kBounce;
					forces.floorHeight = ReadNumber(s, "height", forces.floorHeight);
					forces.floorBounce = (std::clamp)(ReadNumber(s, "bounce", forces.floorBounce), 0.0f, 1.0f);
					forces.floorFriction = (std::clamp)(ReadNumber(s, "friction", forces.floorFriction), 0.0f, 1.0f);
				}
			}

			// ===== 文字を読む（allowed があれば、その中のどれかだけ） =====
			std::string ReadString(const json& node, const char* key, const std::string& fallback, std::initializer_list<const char*> allowed = {}) const {
				if (!node.contains(key)) { return fallback; }
				if (!node[key].is_string()) { Problem(std::string(key) + ": must be a string"); return fallback; }
				std::string s = node[key].get<std::string>();
				if (allowed.size() == 0) { return s; }
				std::string list;
				for (const char* a : allowed) {
					if (s == a) { return s; }
					list += (list.empty() ? "" : ", ") + std::string("\"") + a + "\"";
				}
				Problem(std::string(key) + ": must be one of " + list);
				return fallback;
			}
		};

		// ===== ノード1つ（と子）を読む =====
		void ReadNode(const json& j, EffectAsset& asset, int parent, std::vector<std::string>& problems) {
			// --- ノードを足して、値ごとの乱数の番号を振る ---
			const uint32_t index = static_cast<uint32_t>(asset.nodes.size());
			asset.nodes.emplace_back();
			{
				EffectNode& node = asset.nodes.back();
				node.parent = parent;
				node.name = j.contains("name") && j["name"].is_string() ? j["name"].get<std::string>() : "node" + std::to_string(index);
				// 値ごとに乱数を変える（同じ粒の大きさと色が同じ乱数にならないように）
				const uint32_t base = index * 128u;
				node.lifeFrames.salt = base + 0;
				node.speed.salt = base + 8;
				node.velocity.salt = base + 16;
				node.size.salt = base + 24;
				node.rotation.salt = base + 32;
				node.color.salt = base + 40;
				node.intensity.salt = base + 48;
				node.angles.salt = base + 56;
				node.scale.salt = base + 64;
				node.dissolve.salt = base + 72;
				node.renderer.innerRadius.salt = base + 80;
				node.renderer.outerRadius.salt = base + 88;
				node.renderer.arcDegrees.salt = base + 96;
			}
			// --- 知らないキー ---
			const Reader r{ problems, asset.name + " / " + asset.nodes[index].name };
			if (!j.is_object()) { r.Problem("a node must be an object"); return; }
			r.CheckKeys(j, { "name", "spawn", "shape", "follow", "lifeFrames", "lifeSeconds", "speed", "velocity", "gravity",
				"size", "rotation", "angles", "scale", "dissolve", "color", "intensity", "renderer", "children", "description", "simulation", "forces" });

			{
				EffectNode& node = asset.nodes[index];
				// --- 出方 ---
				if (j.contains("spawn")) {
					const json& s = j["spawn"];
					r.CheckKeys(s, { "delayFrames", "delaySeconds", "count", "intervalFrames", "intervalSeconds", "perSpawn" });
					node.spawn.delayFrames = (std::max)(0.0f, r.ReadTimeNumber(s, "delay", 0.0f));
					node.spawn.intervalFrames = (std::max)(0.0f, r.ReadTimeNumber(s, "interval", 0.0f));
					node.spawn.count = static_cast<int>(r.ReadNumber(s, "count", 1.0f));
					node.spawn.perSpawn = (std::max)(1, static_cast<int>(r.ReadNumber(s, "perSpawn", 1.0f)));
					if (node.spawn.count < -1) { r.Problem("spawn.count: use -1 for endless, or 0 or more"); node.spawn.count = 0; }
					if (node.spawn.count == -1 && node.spawn.intervalFrames <= 0.0f) {
						r.Problem("spawn: endless (count -1) needs intervalFrames / intervalSeconds above 0");
						node.spawn.count = 1;
					}
				}
				// --- 出る形 ---
				if (j.contains("shape")) {
					const json& s = j["shape"];
					r.CheckKeys(s, { "type", "radius", "surface", "size", "offset", "direction", "spreadDegrees", "radial", "model" });
					const std::string type = r.ReadString(s, "type", "point", { "point", "sphere", "circle", "box", "model" });
					node.shape.type = type == "sphere" ? EffectShape::Type::kSphere : type == "circle" ? EffectShape::Type::kCircle
						: type == "box" ? EffectShape::Type::kBox : type == "model" ? EffectShape::Type::kModel : EffectShape::Type::kPoint;
					node.shape.model = r.ReadString(s, "model", "");
					if (node.shape.type == EffectShape::Type::kModel && node.shape.model.empty()) { r.Problem("shape.model: write the model name (\"engine:sphere\" or a folder under resources/)"); node.shape.type = EffectShape::Type::kPoint; }
					node.shape.radius = (std::max)(0.0f, r.ReadNumber(s, "radius", 0.0f));
					node.shape.surface = r.ReadBool(s, "surface", false);
					node.shape.boxSize = r.ReadVector(s, "size", node.shape.boxSize);
					node.shape.offset = r.ReadVector(s, "offset", node.shape.offset);
					node.shape.direction = r.ReadVector(s, "direction", node.shape.direction);
					if (MyMath::Length(node.shape.direction) < 1e-6f) { r.Problem("shape.direction must not be [0, 0, 0]"); node.shape.direction = { 0.0f, 1.0f, 0.0f }; }
					node.shape.direction = MyMath::Normalize(node.shape.direction);
					node.shape.spreadDegrees = (std::clamp)(r.ReadNumber(s, "spreadDegrees", 0.0f), 0.0f, 180.0f);
					node.shape.radial = r.ReadBool(s, "radial", false);
				}
				// --- 動き方と時間で変わる値 ---
				node.followAlways = r.ReadString(j, "follow", "spawn", { "spawn", "always" }) == "always";
				node.gpu = r.ReadString(j, "simulation", "cpu", { "cpu", "gpu" }) == "gpu";
				if (j.contains("forces")) { r.ReadForces(j["forces"], node.forces); }
				r.ReadTime(j, "life", node.lifeFrames);
				if (!node.lifeFrames.IsConstant()) { r.Problem("life must be a value or {\"random\": [a, b]}"); node.lifeFrames = EffectValue<float>{ 60.0f }; }
				r.ReadValue(j, "speed", node.speed);
				r.ReadValue(j, "velocity", node.velocity);
				node.gravity = r.ReadVector(j, "gravity", node.gravity);
				r.ReadValue(j, "size", node.size);
				r.ReadValue(j, "rotation", node.rotation);
				r.ReadValue(j, "angles", node.angles);
				r.ReadValue(j, "scale", node.scale);
				r.ReadValue(j, "dissolve", node.dissolve);
				r.ReadValue(j, "color", node.color);
				r.ReadValue(j, "intensity", node.intensity);
				// --- 描き方 ---
				if (j.contains("renderer")) {
					const json& s = j["renderer"];
					EffectRenderer& rd = node.renderer;
					r.CheckKeys(s, { "type", "texture", "blend", "align", "stretchSeconds", "model", "innerRadius", "outerRadius", "arcDegrees",
						"uvScroll", "flipbook", "dissolveEdgeWidth", "dissolveEdgeColor", "dissolveEdgeIntensity", "rimPower", "rimIntensity", "rimAlpha" });
					const std::string type = r.ReadString(s, "type", "sprite", { "sprite", "ring", "model", "ribbon", "none" });
					rd.type = type == "none" ? EffectRenderer::Type::kNone : type == "ring" ? EffectRenderer::Type::kRing
						: type == "model" ? EffectRenderer::Type::kModel : type == "ribbon" ? EffectRenderer::Type::kRibbon
						: EffectRenderer::Type::kSprite;
					rd.texture = r.ReadString(s, "texture", "");
					rd.blend = r.ReadString(s, "blend", "add", { "add", "normal" });
					if (rd.type == EffectRenderer::Type::kRibbon) {
						rd.align = r.ReadString(s, "align", "camera", { "camera", "local" });
					} else {
						rd.align = r.ReadString(s, "align", "camera", { "camera", "velocity" });
					}
					rd.stretchSeconds = (std::max)(0.0f, r.ReadNumber(s, "stretchSeconds", 0.05f));
					rd.model = r.ReadString(s, "model", "");
					if (rd.type == EffectRenderer::Type::kModel && rd.model.empty()) { r.Problem("renderer.model: write the model name (\"engine:sphere\" or a folder under resources/)"); }
					r.ReadValue(s, "innerRadius", rd.innerRadius);
					r.ReadValue(s, "outerRadius", rd.outerRadius);
					r.ReadValue(s, "arcDegrees", rd.arcDegrees);
					if (s.contains("uvScroll")) {
						const json& u = s["uvScroll"];
						if (u.is_array() && u.size() == 2 && u[0].is_number() && u[1].is_number()) { rd.uvScroll = { u[0].get<float>(), u[1].get<float>() }; }
						else { r.Problem("renderer.uvScroll: must be [u, v] (images per second)"); }
					}
					if (s.contains("flipbook")) {
						const json& f = s["flipbook"];
						r.CheckKeys(f, { "columns", "rows", "count", "fps", "overLife" });
						rd.flipbookColumns = (std::max)(1, static_cast<int>(r.ReadNumber(f, "columns", 1.0f)));
						rd.flipbookRows = (std::max)(1, static_cast<int>(r.ReadNumber(f, "rows", 1.0f)));
						rd.flipbookCount = (std::clamp)(static_cast<int>(r.ReadNumber(f, "count", 0.0f)), 0, rd.flipbookColumns * rd.flipbookRows);
						rd.flipbookFps = (std::max)(0.0f, r.ReadNumber(f, "fps", 30.0f));
						rd.flipbookOverLife = r.ReadBool(f, "overLife", !f.contains("fps"));
					}
					rd.dissolveEdgeWidth = (std::max)(0.0f, r.ReadNumber(s, "dissolveEdgeWidth", rd.dissolveEdgeWidth));
					rd.dissolveEdgeColor = r.ReadVector(s, "dissolveEdgeColor", rd.dissolveEdgeColor);
					rd.dissolveEdgeIntensity = r.ReadNumber(s, "dissolveEdgeIntensity", rd.dissolveEdgeIntensity);
					rd.rimPower = (std::max)(0.0f, r.ReadNumber(s, "rimPower", rd.rimPower));
					rd.rimIntensity = r.ReadNumber(s, "rimIntensity", rd.rimIntensity);
					rd.rimAlpha = r.ReadBool(s, "rimAlpha", rd.rimAlpha);
				}
			}

			// --- 子のノード ---
			if (j.contains("children")) {
				if (!j["children"].is_array()) { r.Problem("children must be an array of nodes"); return; }
				for (const json& child : j["children"]) {
					const uint32_t childIndex = static_cast<uint32_t>(asset.nodes.size());
					ReadNode(child, asset, static_cast<int>(index), problems);
					asset.nodes[index].children.push_back(childIndex); // ReadNode が nodes を伸ばすので、参照は持たずに番号で
				}
			}

			// --- GPU で動かせるか ---
			// GPU で動かせる物の確認。できない形は CPU のままにして、直してもらう
			EffectNode& node = asset.nodes[index];
			if (node.gpu) {
				if (node.renderer.type != EffectRenderer::Type::kSprite) { r.Problem("simulation \"gpu\" works only with the sprite renderer; using cpu"); node.gpu = false; }
				else if (!node.children.empty()) { r.Problem("simulation \"gpu\" cannot have children; using cpu"); node.gpu = false; }
				else if (node.followAlways) { r.Problem("simulation \"gpu\" works only with follow \"spawn\"; using cpu"); node.gpu = false; }
			}
			if (!node.gpu) {
				if (j.contains("forces")) { r.Problem("forces work only with \"simulation\": \"gpu\""); }
				if (node.shape.type == EffectShape::Type::kModel) { r.Problem("shape type \"model\" works only with \"simulation\": \"gpu\""); node.shape.type = EffectShape::Type::kPoint; }
			}
		}
	}

	//=============================================================================
	// 値を求める
	//=============================================================================


	// ===== 寿命の割合 t での値 =====
	template <class T>
	T EffectValue<T>::Evaluate(float t, uint32_t seed) const {
		switch (kind) {
		case Kind::kFixed: return a;
		case Kind::kRandom: return RandomBetween(a, b, seed, salt);
		case Kind::kFromTo: {
			const T from = fromRandom ? RandomBetween(a, b, seed, salt) : a;
			const T to = toRandom ? RandomBetween(c, d, seed, salt + 4) : c;
			return Mix(from, to, Ease(ease, t));
		}
		case Kind::kCurve: {
			if (t <= keys.front().first) { return keys.front().second; }
			for (size_t i = 1; i < keys.size(); ++i) {
				if (t <= keys[i].first) {
					const float span = keys[i].first - keys[i - 1].first;
					const float u = span > 0.0f ? (t - keys[i - 1].first) / span : 1.0f;
					return Mix(keys[i - 1].second, keys[i].second, u);
				}
			}
			return keys.back().second;
		}
		}
		return a;
	}

	// 中身をこの .cpp に書いたので、使う型（float・Vector3・Vector4）の分をここで作っておく（明示的なインスタンス化）
	template struct EffectValue<float>;
	template struct EffectValue<Vector3>;
	template struct EffectValue<Vector4>;

	//=============================================================================
	// ファイルを読む
	//=============================================================================


	// ===== JSON からエフェクトを読む =====
	std::shared_ptr<EffectAsset> EffectAsset::Parse(const json& j, const std::string& name, const std::string& path, std::vector<std::string>& problems) {
		auto asset = std::make_shared<EffectAsset>();
		asset->name = name;
		asset->path = path;
		const Reader r{ problems, name };
		if (!j.is_object()) { r.Problem("the file must be a JSON object"); return asset; }
		r.CheckKeys(j, { "time", "nodes", "description" });
		asset->time = r.ReadString(j, "time", "game", { "game", "ignoreHitStop", "unscaled" });
		if (!j.contains("nodes") || !j["nodes"].is_array()) {
			r.Problem("\"nodes\" (an array of nodes) is missing");
			return asset;
		}
		for (const json& node : j["nodes"]) {
			asset->roots.push_back(static_cast<uint32_t>(asset->nodes.size()));
			ReadNode(node, *asset, -1, problems);
		}
		return asset;
	}

	//=============================================================================
	// 名前で引く表
	//=============================================================================


	namespace EffectLibrary {
		namespace {
			// ===== UTF-8 の文字をパスに =====
			fs::path ToPath(const std::string& utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); }

			// ===== パスを UTF-8 の文字に =====
			std::string ToUtf8(const fs::path& path) {
				const std::u8string s = path.generic_u8string();
				return std::string(s.begin(), s.end());
			}

			struct Cached {
				std::string path;
				fs::file_time_type writeTime{};
				std::shared_ptr<const EffectAsset> asset;
			};

			// ===== 読んだ物の覚え =====
			std::unordered_map<std::string, Cached>& Cache() {
				static std::unordered_map<std::string, Cached> cache;
				return cache;
			}

			// ===== 報告した名前の覚え =====
			/// <summary>見つからなかった・2つあった名前（同じ報告を毎回出さない）</summary>
			std::set<std::string>& Missing() {
				static std::set<std::string> missing;
				return missing;
			}
			uint32_t version = 0;

			// ===== ファイルを読む =====
			/// <summary>読む。読めなければ nullptr。問題は全部報告する</summary>
			std::shared_ptr<const EffectAsset> Load(const std::string& name, const std::string& path) {
				std::ifstream file(ToPath(path), std::ios::binary);
				if (!file) {
					ReportProblem("[Effect] cannot open " + path + "\n");
					return nullptr;
				}
				const json j = json::parse(file, nullptr, false, true);
				if (j.is_discarded()) {
					ReportProblem("[Effect] broken JSON: " + path + "\n");
					return nullptr;
				}
				std::vector<std::string> problems;
				auto asset = EffectAsset::Parse(j, name, path, problems);
				for (const std::string& p : problems) { ReportProblem("[Effect] " + p + " (" + path + ")\n"); }
				return asset;
			}
		}

		// ===== フォルダの中のエフェクトを全部並べる =====
		std::vector<Entry> List() {
			std::vector<Entry> entries;
			std::error_code ec;
			const fs::path root = ToPath(kFolder);
			if (!fs::is_directory(root, ec)) { return entries; }
			const std::string extension = kExtension;
			for (const auto& file : fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec)) {
				if (!file.is_regular_file()) { continue; }
				const std::string fileName = ToUtf8(file.path().filename());
				if (fileName.size() <= extension.size() || !fileName.ends_with(extension)) { continue; }
				Entry entry;
				entry.name = fileName.substr(0, fileName.size() - extension.size());
				entry.path = std::string(kFolder) + "/" + ToUtf8(fs::relative(file.path(), root, ec));
				entries.push_back(std::move(entry));
			}
			std::map<std::string, int> counts;
			for (const Entry& e : entries) { ++counts[e.name]; }
			for (Entry& e : entries) { e.duplicate = counts[e.name] > 1; }
			std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.name < b.name; });
			return entries;
		}

		// ===== 名前で引く =====
		std::shared_ptr<const EffectAsset> Get(const std::string& name) {
			auto& cache = Cache();
			if (auto it = cache.find(name); it != cache.end()) { return it->second.asset; }
			if (Missing().contains(name)) { return nullptr; }

			std::string path;
			int found = 0;
			for (const Entry& e : List()) {
				if (e.name == name) { path = e.path; ++found; }
			}
			if (found != 1) {
				Missing().insert(name);
				ReportProblem(found == 0
					? "[Effect] effect not found: " + name + " (no " + name + kExtension + " under " + kFolder + ")\n"
					: "[Effect] effect name used twice: " + name + " (rename one of the files under " + kFolder + ")\n");
				return nullptr;
			}
			Cached entry;
			entry.path = path;
			std::error_code ec;
			entry.writeTime = fs::last_write_time(ToPath(path), ec);
			// 読めなくても覚える（asset は空）。ファイルが直されたら Poll が読み直す
			entry.asset = Load(name, path);
			return cache.emplace(name, std::move(entry)).first->second.asset;
		}

		// ===== 書き換わったファイルを読み直す =====
		bool Poll() {
			bool changed = false;
			for (auto& [name, entry] : Cache()) {
				std::error_code ec;
				const fs::file_time_type time = fs::last_write_time(ToPath(entry.path), ec);
				if (ec || time == entry.writeTime) { continue; }
				entry.writeTime = time;
				// 書きかけのファイルを読むことがある。読めなければ前の物のまま（次に書き終わったときにまた読む）
				if (auto asset = Load(name, entry.path)) {
					entry.asset = std::move(asset);
					Log("[Effect] reloaded " + entry.path + "\n");
					changed = true;
				}
			}
			// 見つからなかった名前は、ファイルが足されていたら探せるように戻す（報告はもうしたので、黙って）
			if (!Missing().empty()) {
				for (const Entry& e : List()) {
					if (!e.duplicate && Missing().erase(e.name) > 0) { changed = true; }
				}
			}
			if (changed) { ++version; }
			return changed;
		}

		// ===== 読み直しの回数 =====
		uint32_t Version() { return version; }

		// ===== 覚えている物を全部忘れる =====
		void Clear() {
			Cache().clear();
			Missing().clear();
			++version;
		}
	}
}
