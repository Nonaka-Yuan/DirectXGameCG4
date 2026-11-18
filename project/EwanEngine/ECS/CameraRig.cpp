#include "CameraRig.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

#include "Components.h"
#include "World.h"
#include "EditorLabels.h"
#include "JsonInspector.h"
#include "Input/InputComponents.h"
#include "Collision/ColliderComponent.h"
#include "Collision/PhysicsQuery.h"
#include "Base/Logger.h"

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

using nlohmann::json;
using MyMath::Vector3;
using MyMath::Matrix4x4;

namespace EwanEngine {

	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		constexpr float kDegToRad = std::numbers::pi_v<float> / 180.0f;
		constexpr float kRadToDeg = 180.0f / std::numbers::pi_v<float>;

		// ===== 行列の1行を Vector3 で取る =====
		Vector3 Row(const Matrix4x4& m, int r) { return { m.m[r][0], m.m[r][1], m.m[r][2] }; }

		// ===== 長さ 1 にする（長さ 0 なら代わりの向き） =====
		Vector3 SafeNormalize(const Vector3& v, const Vector3& fallback) {
			const float length = MyMath::Length(v);
			return length > 1e-6f ? v / length : fallback;
		}

		// ===== JSON の3つの数を読む =====
		Vector3 ReadVector3(const json& j, const char* key, const Vector3& fallback) {
			if (!j.contains(key) || !j[key].is_array() || j[key].size() < 3) { return fallback; }
			return { j[key][0].get<float>(), j[key][1].get<float>(), j[key][2].get<float>() };
		}

		// ===== 名前でエンティティを探す =====
		/// <summary>名前で探す（プレハブの付け直しの "Player#2" も "Player" で）</summary>
		Entity* FindByBaseName(World& world, const std::string& name) {
			if (name.empty()) { return nullptr; }
			if (Entity* exact = world.FindByName(name)) { return exact; }
			Entity* found = nullptr;
			world.ForEach<TransformComponent>([&](Entity& e, TransformComponent&) {
				const std::string& n = e.GetName();
				if (!found && n.size() > name.size() && n.starts_with(name) && n[name.size()] == '#') { found = &e; }
			});
			return found;
		}

		// ===== yaw と pitch から前の向き =====
		/// <summary>yaw（水平）と pitch（上下。正で見下ろす）の向きの、前の向き（左手系・+Z が前）</summary>
		Vector3 ForwardOf(float yawDegrees, float pitchDegrees) {
			const float yaw = yawDegrees * kDegToRad, pitch = pitchDegrees * kDegToRad;
			return { std::cos(pitch) * std::sin(yaw), -std::sin(pitch), std::cos(pitch) * std::cos(yaw) };
		}

		// ===== なめらかに寄せる割合 =====
		/// <summary>時定数 seconds で寄せる割合（dt 秒ぶん。0 秒ならすぐ）</summary>
		float Approach(float dt, float seconds) {
			// 1 - e^(-dt/秒): 刻みの長さが変わっても、同じ時間で同じだけ寄る
			return seconds > 0.0f ? 1.0f - std::exp(-dt / seconds) : 1.0f;
		}
	}

	//=============================================================================
	// 姿勢（CameraPose）
	//=============================================================================


	// ===== ワールド行列にする =====
	Matrix4x4 CameraPose::World() const {
		// 行列の 0〜3 行目に 右・上・前・位置 を並べる
		Matrix4x4 m = MyMath::MakeIdentity4x4();
		const std::array<Vector3, 4> rows = { right, up, forward, position };
		for (int r = 0; r < 4; ++r) {
			m.m[r][0] = rows[r].x;
			m.m[r][1] = rows[r].y;
			m.m[r][2] = rows[r].z;
		}
		return m;
	}

	// ===== ワールド行列から作る =====
	CameraPose CameraPose::FromWorld(const Matrix4x4& world, float fovDegrees) {
		CameraPose pose;
		pose.position = Row(world, 3);
		pose.right = SafeNormalize(Row(world, 0), { 1.0f, 0.0f, 0.0f });
		pose.up = SafeNormalize(Row(world, 1), { 0.0f, 1.0f, 0.0f });
		pose.forward = SafeNormalize(Row(world, 2), { 0.0f, 0.0f, 1.0f });
		pose.fovDegrees = fovDegrees;
		return pose;
	}

	// ===== 位置と前の向きから作る =====
	CameraPose CameraPose::LookAlong(const Vector3& position, const Vector3& forward, float fovDegrees) {
		CameraPose pose;
		pose.position = position;
		pose.forward = SafeNormalize(forward, { 0.0f, 0.0f, 1.0f });
		// 左手系: 右 = 上 × 前、上 = 前 × 右。真上・真下を向いたら右は +X のまま
		pose.right = SafeNormalize(MyMath::Cross({ 0.0f, 1.0f, 0.0f }, pose.forward), { 1.0f, 0.0f, 0.0f });
		pose.up = MyMath::Cross(pose.forward, pose.right);
		pose.fovDegrees = fovDegrees;
		return pose;
	}

	// ===== 2つの姿勢を混ぜる =====
	CameraPose CameraPose::Blend(const CameraPose& a, const CameraPose& b, float t) {
		CameraPose pose;
		pose.position = MyMath::Lerp(a.position, b.position, t);
		pose.forward = SafeNormalize(MyMath::Lerp(a.forward, b.forward, t), b.forward);
		const Vector3 up = SafeNormalize(MyMath::Lerp(a.up, b.up, t), b.up);
		pose.right = SafeNormalize(MyMath::Cross(up, pose.forward), b.right);
		pose.up = MyMath::Cross(pose.forward, pose.right);
		pose.fovDegrees = a.fovDegrees + (b.fovDegrees - a.fovDegrees) * t;
		return pose;
	}

	//=============================================================================
	// CameraFollow 部品
	//=============================================================================


	// ===== JSON から読む =====
	void CameraFollowComponent::Load(const json& j) {
		target = j.value("target", target);
		pivot = ReadVector3(j, "pivot", pivot);
		distance = (std::max)(0.0f, j.value("distance", distance));
		minDistance = (std::max)(0.0f, j.value("minDistance", minDistance));
		yawDegrees = j.value("yawDegrees", yawDegrees);
		pitchDegrees = j.value("pitchDegrees", pitchDegrees);
		pitchMinDegrees = j.value("pitchMinDegrees", pitchMinDegrees);
		pitchMaxDegrees = j.value("pitchMaxDegrees", pitchMaxDegrees);
		look = j.value("look", look);
		yawSpeedDegrees = j.value("yawSpeedDegrees", yawSpeedDegrees);
		pitchSpeedDegrees = j.value("pitchSpeedDegrees", pitchSpeedDegrees);
		invertY = j.value("invertY", invertY);
		followSeconds = (std::max)(0.0f, j.value("followSeconds", followSeconds));
		avoidWalls = j.value("avoidWalls", avoidWalls);
		if (j.contains("wallLayers") && j["wallLayers"].is_array()) {
			wallLayers.clear();
			for (const json& v : j["wallLayers"]) { if (v.is_string()) { wallLayers.push_back(v.get<std::string>()); } }
		}
		wallMargin = (std::max)(0.0f, j.value("wallMargin", wallMargin));
		wallReturnSeconds = (std::max)(0.0f, j.value("wallReturnSeconds", wallReturnSeconds));
		startBehind = j.value("startBehind", startBehind);
	}

	// ===== JSON に書く =====
	json CameraFollowComponent::Save() const {
		return {
			{ "target", target },
			{ "pivot", { pivot.x, pivot.y, pivot.z } },
			{ "distance", distance },
			{ "minDistance", minDistance },
			{ "yawDegrees", yawDegrees },
			{ "pitchDegrees", pitchDegrees },
			{ "pitchMinDegrees", pitchMinDegrees },
			{ "pitchMaxDegrees", pitchMaxDegrees },
			{ "look", look },
			{ "yawSpeedDegrees", yawSpeedDegrees },
			{ "pitchSpeedDegrees", pitchSpeedDegrees },
			{ "invertY", invertY },
			{ "followSeconds", followSeconds },
			{ "avoidWalls", avoidWalls },
			{ "wallLayers", wallLayers },
			{ "wallMargin", wallMargin },
			{ "wallReturnSeconds", wallReturnSeconds },
			{ "startBehind", startBehind },
		};
	}

	// ===== Inspector の欄 =====
	void CameraFollowComponent::Inspect() {
#ifdef USE_IMGUI
		// --- 自動の欄 ---
		// 壁のレイヤー以外は JSON からの自動の欄（並びは辞書順）。壁のレイヤーは Collider と同じく、シーンとプレハブにある名前から選ぶ
		json values = Save();
		values.erase("wallLayers");
		if (InspectJson(values)) { Load(values); }

		// --- 壁のレイヤー ---
		std::string preview;
		for (const std::string& name : wallLayers) { preview += (preview.empty() ? "" : ", ") + name; }
		if (preview.empty()) { preview = "（全部）"; }
		if (ImGui::BeginCombo(EditorLabels::Label("wallLayers"), preview.c_str(), ImGuiComboFlags_HeightLarge)) {
			for (const std::string& name : ColliderComponent::KnownLayers()) {
				bool on = std::find(wallLayers.begin(), wallLayers.end(), name) != wallLayers.end();
				if (ImGui::Checkbox(name.c_str(), &on)) {
					if (on) { wallLayers.push_back(name); } else { std::erase(wallLayers, name); } // std::erase: 同じ値の要素を全部取り除く
				}
			}
			ImGui::EndCombo();
		}
		EditorLabels::Help("wallLayers");

		// --- 再生中の値 ---
		if (runtime.started) {
			ImGui::TextDisabled("再生中: yaw %.1f  pitch %.1f  距離 %.2f%s", runtime.yaw, runtime.pitch, runtime.distance, runtime.hitWall ? "（壁で寄っている）" : "");
		}
#endif
	}

	//=============================================================================
	// CameraZone 部品
	//=============================================================================


	// ===== JSON から読む =====
	void CameraZoneComponent::Load(const json& j) {
		target = j.value("target", target);
		camera = j.value("camera", camera);
		priority = j.value("priority", priority);
		exitMargin = (std::max)(0.0f, j.value("exitMargin", exitMargin));
	}

	// ===== JSON に書く =====
	json CameraZoneComponent::Save() const {
		return { { "target", target }, { "camera", camera }, { "priority", priority }, { "exitMargin", exitMargin } };
	}

	//=============================================================================
	// 計算（追従・CameraZone・使うカメラ）
	//=============================================================================


	namespace CameraRig {
		// ===== 追従の姿勢を計算する =====
		bool EvaluateFollow(World& world, Entity& camera, CameraFollowComponent& f, float fovDegrees, float dt, bool simulating, CameraPose& out) {
			// --- 相手を探す ---
			auto& rt = f.runtime;
			Entity* target = FindByBaseName(world, f.target);
			const TransformComponent* targetTransform = target ? target->Get<TransformComponent>() : nullptr;
			if (!targetTransform || !targetTransform->runtime.computed) {
				if (!rt.targetMissingReported) {
					rt.targetMissingReported = true;
					ReportProblem("[Camera] " + camera.GetName() + ": CameraFollow target \"" + f.target + "\" not found (an entity with Transform)");
				}
				return false;
			}
			rt.targetMissingReported = false;

			// --- 見る点 ---
			// 見る点: 相手の向き（伸び縮みは外す）で pivot だけずらした所
			const Matrix4x4& tw = targetTransform->runtime.world;
			const Vector3 tRight = SafeNormalize(Row(tw, 0), { 1.0f, 0.0f, 0.0f });
			const Vector3 tUp = SafeNormalize(Row(tw, 1), { 0.0f, 1.0f, 0.0f });
			const Vector3 tForward = SafeNormalize(Row(tw, 2), { 0.0f, 0.0f, 1.0f });
			const Vector3 pivotWorld = Row(tw, 3) + tRight * f.pivot.x + tUp * f.pivot.y + tForward * f.pivot.z;
			const float behindYaw = std::atan2(tForward.x, tForward.z) * kRadToDeg;
			const float pitchLo = (std::min)(f.pitchMinDegrees, f.pitchMaxDegrees), pitchHi = (std::max)(f.pitchMinDegrees, f.pitchMaxDegrees);

			// --- 向き（止めている間はすぐ置く・再生中は回して寄せる） ---
			bool instant = false;
			if (!simulating || !rt.started) {
				// 止めている間・再生の始め: 保存してある向き（か相手の真後ろ）に、すぐ置く
				rt.yaw = f.startBehind ? behindYaw + f.yawDegrees : f.yawDegrees;
				rt.pitch = (std::clamp)(f.pitchDegrees, pitchLo, pitchHi);
				rt.pivot = pivotWorld;
				rt.started = simulating;
				instant = true;
			} else {
				// 回す: 相手の操作の名前（2軸）。上へ倒すと見上げる（pitch が減る）
				if (!f.look.empty()) {
					if (const InputCommandComponent* command = target->Get<InputCommandComponent>()) {
						if (const InputActionState* s = command->Find(f.look)) {
							rt.yaw += s->axis.x * f.yawSpeedDegrees * dt;
							rt.pitch += (f.invertY ? 1.0f : -1.0f) * s->axis.y * f.pitchSpeedDegrees * dt;
						}
					}
				}
				rt.yaw = std::remainder(rt.yaw, 360.0f); // std::remainder: -180〜180 に戻す（360 で割った近い方の余り）
				rt.pitch = (std::clamp)(rt.pitch, pitchLo, pitchHi);
				rt.pivot = rt.pivot + (pivotWorld - rt.pivot) * Approach(dt, f.followSeconds);
			}

			const Vector3 forward = ForwardOf(rt.yaw, rt.pitch);
			rt.wanted = rt.pivot - forward * f.distance;

			// --- 壁で寄る ---
			// 壁: 見る点からカメラの方へ光線。当たったら手前へ（すぐ）、離れたら wallReturnSeconds で戻る
			float wantedDistance = f.distance;
			rt.hitWall = false;
			if (f.avoidWalls && f.distance > 0.0f) {
				PhysicsQuery::RayHit hit;
				if (PhysicsQuery::Raycast(world, rt.pivot, -forward, f.distance + f.wallMargin, f.wallLayers, target->GetId(), hit)) {
					wantedDistance = (std::clamp)(hit.distance - f.wallMargin, (std::min)(f.minDistance, f.distance), f.distance);
					rt.hitWall = true;
					rt.wallPoint = hit.point;
				}
			}
			if (instant || wantedDistance < rt.distance) {
				rt.distance = wantedDistance;
			} else {
				rt.distance += (wantedDistance - rt.distance) * Approach(dt, f.wallReturnSeconds);
			}

			// --- 姿勢を作る ---
			out = CameraPose::LookAlong(rt.pivot - forward * rt.distance, forward, fovDegrees);
			return true;
		}

		// ===== 相手が入っている CameraZone の優先度 =====
		std::unordered_map<std::string, int> ZonePriorities(World& world) {
			std::unordered_map<std::string, int> result;
			world.ForEach<TransformComponent, CameraZoneComponent>([&](Entity&, TransformComponent& transform, CameraZoneComponent& zone) {
				if (!transform.runtime.computed || zone.camera.empty()) { zone.runtime.inside = false; return; }
				Entity* target = FindByBaseName(world, zone.target);
				const TransformComponent* tt = target ? target->Get<TransformComponent>() : nullptr;
				if (!tt || !tt->runtime.computed) { zone.runtime.inside = false; return; }
				// 相手の位置を箱のローカル（±0.5）へ。出るときは exitMargin（m）だけ広げる
				const Matrix4x4& w = transform.runtime.world;
				const Vector3 local = MyMath::TransformVectorByMatrix(Row(tt->runtime.world, 3), MyMath::Inverse(w));
				const float sx = (std::max)(MyMath::Length(Row(w, 0)), 1e-4f), sy = (std::max)(MyMath::Length(Row(w, 1)), 1e-4f), sz = (std::max)(MyMath::Length(Row(w, 2)), 1e-4f);
				const float margin = zone.runtime.inside ? zone.exitMargin : 0.0f;
				zone.runtime.inside = std::abs(local.x) <= 0.5f + margin / sx && std::abs(local.y) <= 0.5f + margin / sy && std::abs(local.z) <= 0.5f + margin / sz;
				if (!zone.runtime.inside) { return; }
				// try_emplace: 無ければ足す。あれば足さずに inserted が false（大きい方を残す）
				auto [it, inserted] = result.try_emplace(zone.camera, zone.priority);
				if (!inserted) { it->second = (std::max)(it->second, zone.priority); }
			});
			return result;
		}

		// ===== 今使っているカメラ =====
		const CameraComponent* Used(World& world, const Entity** entity) {
			const CameraComponent* used = nullptr;
			const CameraComponent* first = nullptr;
			const Entity* usedEntity = nullptr;
			const Entity* firstEntity = nullptr;
			world.ForEach<CameraComponent>([&](Entity& e, CameraComponent& c) {
				if (!used && c.runtime.used && c.runtime.valid) { used = &c; usedEntity = &e; }
				if (!first && c.active && c.runtime.valid) { first = &c; firstEntity = &e; }
			});
			if (entity) { *entity = used ? usedEntity : firstEntity; }
			return used ? used : first;
		}

		//=============================================================================
		// 揺れ
		//=============================================================================


		namespace {
			struct ShakeItem {
				float strength;
				float remaining;
				float duration;
			};
			std::vector<ShakeItem> g_shakes;
			float g_shakeTime = 0.0f;

			// ===== なめらかに揺れる値 =====
			/// <summary>なめらかに揺れる -1〜1 の値（周波数の違う sin を重ねる。軸ごとに位相を変える）</summary>
			float Wobble(float t, float phase) {
				return std::sin(t * 23.0f + phase) * 0.55f + std::sin(t * 37.0f + phase * 2.3f) * 0.3f + std::sin(t * 61.0f + phase * 4.1f) * 0.15f;
			}
		}

		// ===== 揺れを足す =====
		void Shake(float strength, float seconds) {
			if (strength <= 0.0f) { return; }
			const float duration = (std::max)(seconds, 0.01f);
			g_shakes.push_back({ (std::min)(strength, 1.0f), duration, duration });
		}

		// ===== 今の揺れの強さ =====
		float ShakeAmount() {
			float amount = 0.0f;
			for (const ShakeItem& s : g_shakes) { amount += s.strength * (s.remaining / s.duration); }
			return (std::min)(amount, 1.0f);
		}

		// ===== 揺れを進めて、ずらす量を出す =====
		void AdvanceShake(float dt, float maxOffset, float maxDegrees, Vector3& offset, Vector3& degrees) {
			for (ShakeItem& s : g_shakes) { s.remaining -= dt; }
			// std::erase_if: 条件に合う要素（終わった揺れ）を全部取り除く
			std::erase_if(g_shakes, [](const ShakeItem& s) { return s.remaining <= 0.0f; });
			g_shakeTime += dt;
			const float amount = ShakeAmount();
			// 強さの2乗で効かせる（弱い揺れは小さく、強い揺れは大きく）
			const float k = amount * amount;
			const float t = g_shakeTime;
			offset = Vector3{ Wobble(t, 0.0f), Wobble(t, 1.7f), Wobble(t, 3.1f) } * (maxOffset * k);
			degrees = Vector3{ Wobble(t, 4.3f), Wobble(t, 5.9f), Wobble(t, 7.7f) } * (maxDegrees * k);
		}

		// ===== 揺れを全部止める =====
		void ClearShake() {
			g_shakes.clear();
			g_shakeTime = 0.0f;
		}
	}
}
