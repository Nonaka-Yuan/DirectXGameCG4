#include "ColliderGizmo.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

#include "ColliderComponent.h"
#include "ECS/World.h"
#include "3D/PrimitiveDrawer.h"

using MyMath::Vector3;
using MyMath::Vector4;

namespace EwanEngine {

	namespace {

		//=============================================================================
		// 線を描く道具
		//=============================================================================


		constexpr int kCircleSegments = 24;
		constexpr Vector4 kTouchingColor = { 1.0f, 0.3f, 0.2f, 1.0f };
		constexpr Vector4 kSolidColor = { 0.3f, 1.0f, 0.4f, 1.0f };
		constexpr Vector4 kTriggerColor = { 0.3f, 0.8f, 1.0f, 1.0f };

		/// <summary>物に隠れた所の濃さ。選んでいる物は濃く（中に埋まっていても形が分かるように）</summary>
		constexpr float kHiddenAlpha = 0.3f;
		constexpr float kSelectedHiddenAlpha = 0.9f;
		float hiddenAlpha = kHiddenAlpha;

		// ===== 線を1本描く =====
		/// <summary>見えている所は普通に、隠れた所（モデルの中・面と重なる線）は薄く描く</summary>
		void Line(const Vector3& a, const Vector3& b, const Vector4& color) {
			PrimitiveDrawer* drawer = PrimitiveDrawer::GetInstance();
			drawer->DrawLine3d(a, b, color);
			drawer->DrawLine3dOnTop(a, b, { color.x, color.y, color.z, color.w * hiddenAlpha });
		}

		// ===== 円弧を描く =====
		/// <summary>`center` を中心に、x・y の向きが張る面の円弧（from〜to ラジアン）</summary>
		void Arc(const Vector3& center, const Vector3& x, const Vector3& y, float radius, float from, float to, const Vector4& color) {
			const int segments = (std::max)(2, static_cast<int>(kCircleSegments * std::abs(to - from) / (2.0f * std::numbers::pi_v<float>)));
			Vector3 previous = center + (x * std::cos(from) + y * std::sin(from)) * radius;
			for (int i = 1; i <= segments; ++i) {
				const float t = from + (to - from) * static_cast<float>(i) / static_cast<float>(segments);
				const Vector3 p = center + (x * std::cos(t) + y * std::sin(t)) * radius;
				Line(previous, p, color);
				previous = p;
			}
		}

		// ===== カプセル・球を描く =====
		/// <summary>カプセル（球は a == b）。芯の向き u と、それに直交する v・w で輪と半球を描く</summary>
		void DrawCapsule(const Physics::Shape& s, const Vector4& color) {
			// --- 芯の向き u と、直交する v・w を作る ---
			constexpr float kTau = 2.0f * std::numbers::pi_v<float>;
			constexpr float kPi = std::numbers::pi_v<float>;
			const Vector3 d = s.b - s.a;
			const float length = MyMath::Length(d);
			const Vector3 u = length > 1e-5f ? d / length : Vector3{ 0.0f, 1.0f, 0.0f };
			// u と平行でない向きを1つ選び、外積で u に直交する向きを2つ作る
			const Vector3 helper = std::abs(u.x) < 0.9f ? Vector3{ 1.0f, 0.0f, 0.0f } : Vector3{ 0.0f, 0.0f, 1.0f };
			const Vector3 v = MyMath::Normalize(MyMath::Cross(u, helper));
			const Vector3 w = MyMath::Cross(u, v);

			// --- 輪と半球を描く ---
			if (length <= 1e-5f) {
				// 球: 3つの輪
				Arc(s.a, v, w, s.radius, 0.0f, kTau, color);
				Arc(s.a, u, v, s.radius, 0.0f, kTau, color);
				Arc(s.a, u, w, s.radius, 0.0f, kTau, color);
				return;
			}
			// 両端の輪と、それをつなぐ4本
			Arc(s.a, v, w, s.radius, 0.0f, kTau, color);
			Arc(s.b, v, w, s.radius, 0.0f, kTau, color);
			for (const Vector3& side : { v, -v, w, -w }) {
				Line(s.a + side * s.radius, s.b + side * s.radius, color);
			}
			// 両端の半球（b 側は +u へ、a 側は -u へふくらむ）
			Arc(s.b, v, u, s.radius, 0.0f, kPi, color);
			Arc(s.b, w, u, s.radius, 0.0f, kPi, color);
			Arc(s.a, v, -u, s.radius, 0.0f, kPi, color);
			Arc(s.a, w, -u, s.radius, 0.0f, kPi, color);
		}

		// ===== 箱を描く =====
		void DrawBox(const Physics::Shape& s, const Vector4& color) {
			const Vector3 x = s.axes[0] * s.half.x;
			const Vector3 y = s.axes[1] * s.half.y;
			const Vector3 z = s.axes[2] * s.half.z;
			// 番号の 1 / 2 / 4 のビットが、x / y / z のどちら側の角か
			std::array<Vector3, 8> corners;
			for (int i = 0; i < 8; ++i) {
				corners[i] = s.center + x * ((i & 1) ? 1.0f : -1.0f) + y * ((i & 2) ? 1.0f : -1.0f) + z * ((i & 4) ? 1.0f : -1.0f);
			}
			// 番号のビットが1つだけ違う角どうしが辺
			for (int i = 0; i < 8; ++i) {
				for (int bit : { 1, 2, 4 }) {
					if (!(i & bit)) { Line(corners[i], corners[i | bit], color); }
				}
			}
		}
	}

	//=============================================================================
	// ColliderGizmo システム
	//=============================================================================


	// ===== 当たり判定の形を線で描く =====
	void ColliderGizmoSystem::Draw(World& world) {
		if (!visible && selected == kInvalidEntity) { return; }
		world.ForEach<ColliderComponent>([&](Entity& entity, ColliderComponent& collider) {
			if (!collider.runtime.hasShape) { return; }
			if (!visible && entity.GetId() != selected) { return; }
			bool touching = false;
			for (const ColliderHit& hit : collider.runtime.hits) {
				if (hit.phase != HitPhase::Exit) { touching = true; break; }
			}
			const Vector4& color = touching ? kTouchingColor : (collider.solid ? kSolidColor : kTriggerColor);
			hiddenAlpha = entity.GetId() == selected ? kSelectedHiddenAlpha : kHiddenAlpha;
			const Physics::Shape& shape = collider.runtime.shape;
			if (shape.kind == Physics::Shape::Kind::Box) {
				DrawBox(shape, color);
			} else {
				DrawCapsule(shape, color);
			}
		});
	}
}
