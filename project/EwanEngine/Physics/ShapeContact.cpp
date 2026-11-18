#include "ShapeContact.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <utility>

using MyMath::Vector3;

namespace EwanEngine::Physics {

	namespace {
		//=============================================================================
		// 内部の道具（重なり）
		//=============================================================================


		constexpr float kEpsilon = 1e-6f; // 0 とみなす長さ（の2乗）
		/// <summary>箱の向きの外積がこれより短ければ平行とみなして、その軸は調べない</summary>
		constexpr float kParallelEpsilon = 1e-4f;
		/// <summary>箱×箱で、辺どうしの軸は面の軸よりこれだけ浅くないと選ばない（ほぼ同じ深さで軸が毎フレーム入れ替わり、押す向きが震えるのを防ぐ）</summary>
		constexpr float kEdgeAxisBias = 0.95f;
		/// <summary>カプセル×箱で、線分のどこが箱にいちばん近いかを探す回数（固定。黄金分割で 1/10^6 程度まで絞れる）</summary>
		constexpr int kSearchIterations = 32;

		// ===== ベクトルの i 番目の成分 =====
		float Get(const Vector3& v, int i) { return i == 0 ? v.x : (i == 1 ? v.y : v.z); }

		// ===== 0〜1 に収める =====
		float Clamp01(float v) { return (std::clamp)(v, 0.0f, 1.0f); }

		// ===== 長さの2乗 =====
		float LengthSq(const Vector3& v) { return MyMath::Dot(v, v); }

		// ===== 2本の線分のいちばん近い点 =====
		/// <summary>2本の線分のいちばん近い点（Ericson「Real-Time Collision Detection」5.1.9）</summary>
		void ClosestSegmentSegment(const Vector3& p1, const Vector3& q1, const Vector3& p2, const Vector3& q2,
			Vector3& c1, Vector3& c2) {
			const Vector3 d1 = q1 - p1;
			const Vector3 d2 = q2 - p2;
			const Vector3 r = p1 - p2;
			const float a = MyMath::Dot(d1, d1);
			const float e = MyMath::Dot(d2, d2);
			const float f = MyMath::Dot(d2, r);
			float s = 0.0f;
			float t = 0.0f;
			if (a <= kEpsilon && e <= kEpsilon) {
				// どちらも点
			} else if (a <= kEpsilon) {
				t = Clamp01(f / e);
			} else {
				const float c = MyMath::Dot(d1, r);
				if (e <= kEpsilon) {
					s = Clamp01(-c / a);
				} else {
					const float b = MyMath::Dot(d1, d2);
					const float denom = a * e - b * b;
					// 平行（denom が 0）なら s はどこでもよいので端の 0
					s = denom > kEpsilon ? Clamp01((b * f - c * e) / denom) : 0.0f;
					t = (b * s + f) / e;
					if (t < 0.0f) {
						t = 0.0f;
						s = Clamp01(-c / a);
					} else if (t > 1.0f) {
						t = 1.0f;
						s = Clamp01((b - c) / a);
					}
				}
			}
			c1 = p1 + d1 * s;
			c2 = p2 + d2 * t;
		}

		// ===== 点を箱のローカルへ =====
		/// <summary>点を箱のローカル（向き3本の成分）で見たもの</summary>
		Vector3 ToBoxLocal(const Shape& box, const Vector3& p) {
			const Vector3 d = p - box.center;
			return { MyMath::Dot(d, box.axes[0]), MyMath::Dot(d, box.axes[1]), MyMath::Dot(d, box.axes[2]) };
		}

		// ===== 箱のローカルの点をワールドへ =====
		Vector3 FromBoxLocal(const Shape& box, const Vector3& local) {
			return box.center + box.axes[0] * local.x + box.axes[1] * local.y + box.axes[2] * local.z;
		}

		// ===== ローカルの点を箱の中に収める =====
		Vector3 ClampToBox(const Shape& box, const Vector3& local) {
			return {
				(std::clamp)(local.x, -box.half.x, box.half.x),
				(std::clamp)(local.y, -box.half.y, box.half.y),
				(std::clamp)(local.z, -box.half.z, box.half.z),
			};
		}

		// ===== 点から箱までの距離の2乗 =====
		/// <summary>点から箱までの距離の2乗（中なら 0）</summary>
		float DistanceSqToBox(const Shape& box, const Vector3& p) {
			const Vector3 local = ToBoxLocal(box, p);
			return LengthSq(local - ClampToBox(box, local));
		}

		// ===== 球と箱 =====
		/// <summary>球×箱。`out.normal` は**箱から球へ**</summary>
		bool SphereBox(const Vector3& c, float r, const Shape& box, Contact& out, float slop) {
			const Vector3 local = ToBoxLocal(box, c);
			const Vector3 clamped = ClampToBox(box, local);
			const Vector3 diff = local - clamped;
			const float distSq = LengthSq(diff);
			if (distSq > kEpsilon * kEpsilon) {
				// 中心が箱の外: 箱のいちばん近い点から押す
				const float dist = std::sqrt(distSq);
				if (dist > r + slop) { return false; }
				const Vector3 n = diff / dist;
				out.normal = box.axes[0] * n.x + box.axes[1] * n.y + box.axes[2] * n.z;
				out.depth = r - dist;
				out.point = FromBoxLocal(box, clamped);
				return true;
			}
			// 中心が箱の中: いちばん近い面から外へ押す（同じ近さなら X → Y → Z の順に先のもの）
			int best = 0;
			float bestGap = box.half.x - std::abs(local.x);
			for (int i = 1; i < 3; ++i) {
				const float gap = Get(box.half, i) - std::abs(Get(local, i));
				if (gap < bestGap) { bestGap = gap; best = i; }
			}
			const float sign = Get(local, best) >= 0.0f ? 1.0f : -1.0f;
			out.normal = box.axes[best] * sign;
			out.depth = bestGap + r;
			out.point = c + out.normal * bestGap;
			return true;
		}

		// ===== カプセルとカプセル =====
		bool CapsuleCapsule(const Shape& a, const Shape& b, Contact& out, float slop) {
			Vector3 ca, cb;
			ClosestSegmentSegment(a.a, a.b, b.a, b.b, ca, cb);
			const Vector3 d = cb - ca;
			const float sum = a.radius + b.radius;
			const float distSq = LengthSq(d);
			if (distSq > (sum + slop) * (sum + slop)) { return false; }
			const float dist = std::sqrt(distSq);
			if (dist > kEpsilon) {
				out.normal = d / dist;
			} else {
				// 芯が重なっている: 真ん中どうしの向き、それも同じなら +X（決まった向きにしておく）
				const Vector3 mid = (b.a + b.b) * 0.5f - (a.a + a.b) * 0.5f;
				out.normal = LengthSq(mid) > kEpsilon * kEpsilon ? MyMath::Normalize(mid) : Vector3{ 1.0f, 0.0f, 0.0f };
			}
			out.depth = sum - dist;
			out.point = ca + out.normal * (a.radius - out.depth * 0.5f);
			return true;
		}

		// ===== カプセルと箱 =====
		/// <summary>カプセル×箱。`out.normal` は**箱からカプセルへ**</summary>
		bool CapsuleBox(const Shape& cap, const Shape& box, Contact& out, float slop) {
			const Vector3 d = cap.b - cap.a;
			if (LengthSq(d) <= kEpsilon) { return SphereBox(cap.a, cap.radius, box, out, slop); }

			// --- 線分の上で箱にいちばん近い所を探す ---
			// 箱までの距離は線分に沿って凸なので、黄金分割で絞れる
			constexpr float kGolden = 0.6180339887f;
			float lo = 0.0f;
			float hi = 1.0f;
			float x1 = hi - kGolden * (hi - lo);
			float x2 = lo + kGolden * (hi - lo);
			float f1 = DistanceSqToBox(box, cap.a + d * x1);
			float f2 = DistanceSqToBox(box, cap.a + d * x2);
			for (int i = 0; i < kSearchIterations; ++i) {
				if (f1 <= f2) {
					hi = x2; x2 = x1; f2 = f1;
					x1 = hi - kGolden * (hi - lo);
					f1 = DistanceSqToBox(box, cap.a + d * x1);
				} else {
					lo = x1; x1 = x2; f1 = f2;
					x2 = lo + kGolden * (hi - lo);
					f2 = DistanceSqToBox(box, cap.a + d * x2);
				}
			}
			float t = (lo + hi) * 0.5f;

			// --- 端と、突き抜けているときの選び直し ---
			// 端のほうが近いこともある（凸でも、絞った区間の外に最小があるとき）
			const float fa = DistanceSqToBox(box, cap.a);
			const float fb = DistanceSqToBox(box, cap.b);
			float ft = DistanceSqToBox(box, cap.a + d * t);
			if (fa < ft) { t = 0.0f; ft = fa; }
			if (fb < ft) { t = 1.0f; ft = fb; }

			// 線分が箱を突き抜けている（距離 0 の所が幅を持つ）ときは、箱の中心にいちばん近い所を使う
			// （どの 0 の点を選ぶかで押す向きが変わるため。中心寄りなら深くめり込んだ側から押し出せる）
			if (ft <= kEpsilon * kEpsilon) {
				const float tc = Clamp01(MyMath::Dot(box.center - cap.a, d) / LengthSq(d));
				if (DistanceSqToBox(box, cap.a + d * tc) <= kEpsilon * kEpsilon) { t = tc; }
			}
			return SphereBox(cap.a + d * t, cap.radius, box, out, slop);
		}

		// ===== 箱の中でいちばん近い点 =====
		/// <summary>箱の中で `p` にいちばん近い点</summary>
		Vector3 ClosestInBox(const Shape& box, const Vector3& p) {
			return FromBoxLocal(box, ClampToBox(box, ToBoxLocal(box, p)));
		}

		// ===== 箱と箱 =====
		/// <summary>箱×箱（分離軸: 面の向き 6 本と辺どうしの外積 9 本）</summary>
		bool BoxBox(const Shape& a, const Shape& b, Contact& out, float slop) {
			// --- 1本の軸で調べる（離れていれば false。重なりがいちばん浅い軸を覚える） ---
			const Vector3 t = b.center - a.center;
			float bestScore = 0.0f;
			float bestDepth = 0.0f;
			Vector3 bestAxis = { 1.0f, 0.0f, 0.0f };
			bool found = false;

			auto test = [&](Vector3 axis, bool isEdge) {
				const float lenSq = LengthSq(axis);
				if (lenSq < kParallelEpsilon * kParallelEpsilon) { return true; } // 平行な辺どうしの外積は調べない
				axis = axis / std::sqrt(lenSq);
				float ra = 0.0f;
				float rb = 0.0f;
				for (int i = 0; i < 3; ++i) {
					ra += Get(a.half, i) * std::abs(MyMath::Dot(a.axes[i], axis));
					rb += Get(b.half, i) * std::abs(MyMath::Dot(b.axes[i], axis));
				}
				const float dist = MyMath::Dot(t, axis);
				const float overlap = ra + rb - std::abs(dist);
				if (overlap < -slop) { return false; } // この軸で離れている
				const float score = isEdge ? overlap / kEdgeAxisBias : overlap;
				if (!found || score < bestScore) {
					found = true;
					bestScore = score;
					bestDepth = overlap;
					bestAxis = dist < 0.0f ? -axis : axis;
				}
				return true;
			};

			// --- 15 本の軸を順に調べる（面の向き → 辺どうしの外積） ---
			for (const Vector3& axisA : a.axes) { if (!test(axisA, false)) { return false; } }
			for (const Vector3& axisB : b.axes) { if (!test(axisB, false)) { return false; } }
			for (const Vector3& axisA : a.axes) {
				for (const Vector3& axisB : b.axes) {
					if (!test(MyMath::Cross(axisA, axisB), true)) { return false; }
				}
			}

			// --- いちばん浅い軸で押し離す ---
			out.normal = bestAxis;
			out.depth = bestDepth;
			// 当たった位置はだいたいでよいので、互いの中心にいちばん近い点の真ん中
			out.point = (ClosestInBox(a, b.center) + ClosestInBox(b, a.center)) * 0.5f;
			return true;
		}
	}

	//=============================================================================
	// 形と重なり
	//=============================================================================


	// ===== 形を動かす =====
	void Shape::Translate(const Vector3& delta) {
		a += delta;
		b += delta;
		center += delta;
	}

	// ===== 2つの形が重なっているか（組み合わせで振り分ける） =====
	bool Intersect(const Shape& a, const Shape& b, Contact& out, float slop) {
		using Kind = Shape::Kind;
		if (a.kind == Kind::Capsule && b.kind == Kind::Capsule) { return CapsuleCapsule(a, b, out, slop); }
		if (a.kind == Kind::Box && b.kind == Kind::Box) { return BoxBox(a, b, out, slop); }
		if (a.kind == Kind::Capsule) {
			// 箱 → カプセルの向きで出てくるので、A → B（カプセル → 箱）に裏返す
			if (!CapsuleBox(a, b, out, slop)) { return false; }
			out.normal = -out.normal;
			return true;
		}
		return CapsuleBox(b, a, out, slop);
	}

	// ===== 形を囲む AABB =====
	MyMath::AABB Bounds(const Shape& shape) {
		if (shape.kind == Shape::Kind::Capsule) {
			const Vector3 r = { shape.radius, shape.radius, shape.radius };
			const Vector3 lo = { (std::min)(shape.a.x, shape.b.x), (std::min)(shape.a.y, shape.b.y), (std::min)(shape.a.z, shape.b.z) };
			const Vector3 hi = { (std::max)(shape.a.x, shape.b.x), (std::max)(shape.a.y, shape.b.y), (std::max)(shape.a.z, shape.b.z) };
			return { lo - r, hi + r };
		}
		Vector3 extent = { 0.0f, 0.0f, 0.0f };
		for (int i = 0; i < 3; ++i) {
			const float h = Get(shape.half, i);
			extent.x += std::abs(shape.axes[i].x) * h;
			extent.y += std::abs(shape.axes[i].y) * h;
			extent.z += std::abs(shape.axes[i].z) * h;
		}
		return { shape.center - extent, shape.center + extent };
	}

	// ===== AABB どうしが重なっているか =====
	bool Overlaps(const MyMath::AABB& a, const MyMath::AABB& b, float slop) {
		return a.min.x <= b.max.x + slop && b.min.x <= a.max.x + slop
			&& a.min.y <= b.max.y + slop && b.min.y <= a.max.y + slop
			&& a.min.z <= b.max.z + slop && b.min.z <= a.max.z + slop;
	}

	//=============================================================================
	// 光線
	//=============================================================================


	namespace {
		// ===== 光線と球 =====
		/// <summary>球の外から当たる距離（始点が中のときは呼ばない）</summary>
		bool RaySphere(const Vector3& origin, const Vector3& direction, const Vector3& center, float radius, float& t) {
			const Vector3 m = origin - center;
			const float b = MyMath::Dot(m, direction);
			const float c = MyMath::Dot(m, m) - radius * radius;
			const float discriminant = b * b - c;
			if (discriminant < 0.0f) { return false; }
			t = -b - std::sqrt(discriminant);
			return t >= 0.0f;
		}

		// ===== 光線とカプセル =====
		bool RayCapsule(const Shape& capsule, const Vector3& origin, const Vector3& direction, float maxDistance, RayContact& out) {
			const Vector3 axis = capsule.b - capsule.a;
			const float axisSq = LengthSq(axis);
			const Vector3 fromA = origin - capsule.a;

			// --- 始点が中か（線分までの距離が半径以下） ---
			const float along = axisSq > kEpsilon ? Clamp01(MyMath::Dot(fromA, axis) / axisSq) : 0.0f;
			const Vector3 closest = capsule.a + axis * along;
			if (LengthSq(origin - closest) <= capsule.radius * capsule.radius) {
				out.distance = 0.0f;
				out.normal = -direction;
				return true;
			}

			bool found = false;
			float nearest = maxDistance;
			Vector3 normal = { 0.0f, 1.0f, 0.0f };

			// --- 筒の横腹（両端の丸は下の球で調べる） ---
			// 光線の点から軸までの距離 = 半径、を t の2次式にして解く（手前側の解）
			if (axisSq > kEpsilon) {
				const float axisDir = MyMath::Dot(axis, direction);
				const float axisFrom = MyMath::Dot(axis, fromA);
				const float a = axisSq - axisDir * axisDir;
				const float b = axisSq * MyMath::Dot(direction, fromA) - axisFrom * axisDir;
				const float c = axisSq * LengthSq(fromA) - axisFrom * axisFrom - capsule.radius * capsule.radius * axisSq;
				const float discriminant = b * b - a * c;
				if (a > kEpsilon && discriminant >= 0.0f) {
					const float t = (-b - std::sqrt(discriminant)) / a;
					const float height = axisFrom + t * axisDir;
					if (t >= 0.0f && t <= nearest && height >= 0.0f && height <= axisSq) {
						found = true;
						nearest = t;
						normal = (fromA + direction * t - axis * (height / axisSq)) / capsule.radius;
					}
				}
			}

			// --- 両端の丸 ---
			for (const Vector3* center : { &capsule.a, &capsule.b }) {
				float t = 0.0f;
				if (RaySphere(origin, direction, *center, capsule.radius, t) && t <= nearest) {
					found = true;
					nearest = t;
					normal = (origin + direction * t - *center) / capsule.radius;
				}
			}
			if (found) {
				out.distance = nearest;
				out.normal = normal;
			}
			return found;
		}

		// ===== 光線と箱 =====
		/// <summary>箱のローカルで、軸ごとの「入る距離・出る距離」を重ねていく（スラブ法）</summary>
		bool RayBox(const Shape& box, const Vector3& origin, const Vector3& direction, float maxDistance, RayContact& out) {
			const Vector3 from = ToBoxLocal(box, origin);
			const Vector3 dir = { MyMath::Dot(direction, box.axes[0]), MyMath::Dot(direction, box.axes[1]), MyMath::Dot(direction, box.axes[2]) };
			float enter = -FLT_MAX;
			float leave = FLT_MAX;
			int enterAxis = -1;
			float enterSign = 1.0f;
			for (int i = 0; i < 3; ++i) {
				const float o = Get(from, i);
				const float d = Get(dir, i);
				const float h = Get(box.half, i);
				if (std::abs(d) < kEpsilon) {
					if (o < -h || o > h) { return false; } // 平行で、面の間にいない
					continue;
				}
				float near_ = (-h - o) / d;
				float far_ = (h - o) / d;
				float sign = -1.0f; // -h の面から入る
				if (near_ > far_) {
					std::swap(near_, far_);
					sign = 1.0f;
				}
				if (near_ > enter) {
					enter = near_;
					enterAxis = i;
					enterSign = sign;
				}
				leave = (std::min)(leave, far_);
				if (enter > leave) { return false; }
			}
			if (leave < 0.0f) { return false; } // 後ろにある
			if (enter <= 0.0f || enterAxis < 0) {
				out.distance = 0.0f; // 始点が中
				out.normal = -direction;
				return true;
			}
			if (enter > maxDistance) { return false; }
			out.distance = enter;
			out.normal = box.axes[enterAxis] * enterSign;
			return true;
		}
	}

	// ===== 光線が形に当たるか（形で振り分ける） =====
	bool Raycast(const Shape& shape, const Vector3& origin, const Vector3& direction, float maxDistance, RayContact& out) {
		return shape.kind == Shape::Kind::Capsule
			? RayCapsule(shape, origin, direction, maxDistance, out)
			: RayBox(shape, origin, direction, maxDistance, out);
	}
}
