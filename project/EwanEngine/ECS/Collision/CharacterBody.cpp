#include "CharacterBody.h"
#include "ColliderComponent.h"
#include "Base/Logger.h"
#include "ECS/Components.h"
#include "ECS/World.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

using nlohmann::json;
using MyMath::Vector3;

namespace EwanEngine {

	namespace {
		/// <summary>押し戻しの繰り返し（角では2面に同時に触れる）</summary>
		constexpr int kResolveIterations = 4;
		/// <summary>1回の更新を細かく分ける上限。速い踏み込みが薄い壁を抜けないように</summary>
		constexpr int kMaxSubsteps = 16;
		/// <summary>これより浅いめり込みは無いものとする（小数の端数で触れたり離れたりしないように）</summary>
		constexpr float kMinDepth = 1e-5f;
		/// <summary>段差の角を調べる光線を、角より内側へ入れる距離（m）</summary>
		constexpr float kEdgeProbeInset = 0.02f;
		/// <summary>丸い足が角に乗っているとみなす、向きの上向きの下限（横からの当たりと分けるため）</summary>
		constexpr float kMinEdgeUp = 0.1f;
		/// <summary>システムが回っていないとみなす、たまった頼みの数</summary>
		constexpr int kMaxPendingRequests = 600;

		struct Obstacle {
			const Physics::Shape* shape = nullptr;
			const ColliderComponent* collider = nullptr;
			EntityId id = kInvalidEntity;
			/// <summary>動かない物（壁）。押せる物は、上に立つときだけここで解く（横は Collision が押し合う）</summary>
			bool isStatic = false;
			MyMath::AABB bounds;
		};

		/// <summary>1体を1回の更新ぶん動かす計算。形を平行に動かして、動いた量を `offset` に貯める</summary>
		struct Mover {
			const CharacterBodyComponent& body;
			const ColliderComponent& collider;
			EntityId self;
			const std::vector<Obstacle>& obstacles;
			Physics::Shape shape;
			float cosSlope;
			bool startedGrounded;
			Vector3& velocity;
			Vector3 offset = { 0.0f, 0.0f, 0.0f };
			bool grounded = false;
			Vector3 groundNormal = { 0.0f, 1.0f, 0.0f };

			void Translate(const Vector3& delta) {
				shape.Translate(delta);
				offset += delta;
			}

			/// <summary>
			/// 丸い足が段差の角に乗ったか。角の少し内側を真上から調べて、そこが立てる面なら床として扱う
			/// （急な坂なら内側の面も急なので、床にならない）
			/// </summary>
			bool IsWalkableEdge(const Physics::Shape& other, const Vector3& n) const {
				if (shape.kind != Physics::Shape::Kind::Capsule || body.stepHeight <= 0.0f || n.y < kMinEdgeUp) { return false; }
				if (shape.radius * (1.0f - n.y) > body.stepHeight) { return false; }
				const float flatLength = std::sqrt(n.x * n.x + n.z * n.z);
				if (flatLength < 1e-4f) { return false; }
				const Vector3 inward = { -n.x / flatLength, 0.0f, -n.z / flatLength };
				const Vector3& foot = shape.a.y < shape.b.y ? shape.a : shape.b;
				const Vector3 point = foot - n * shape.radius;
				const Vector3 origin = point + inward * kEdgeProbeInset + Vector3{ 0.0f, body.stepHeight, 0.0f };
				Physics::RayContact hit;
				if (!Physics::Raycast(other, origin, { 0.0f, -1.0f, 0.0f }, body.stepHeight * 2.0f, hit)) { return false; }
				// 距離 0 は始点が中＝角の上に stepHeight 以上の高さが続いている（越えられない）
				return hit.distance > 0.0f && hit.normal.y >= cosSlope;
			}

			/// <summary>めり込んでいる物から離れる。床は真上へ（坂で下へずれないように）、壁は面の向きへ</summary>
			void Resolve() {
				for (int iteration = 0; iteration < kResolveIterations; ++iteration) {
					bool any = false;
					const MyMath::AABB bounds = Physics::Bounds(shape);
					for (const Obstacle& obstacle : obstacles) {
						if (obstacle.id == self) { continue; }
						if (!collider.Hits(obstacle.collider->layer) && !obstacle.collider->Hits(collider.layer)) { continue; }
						if (!Physics::Overlaps(bounds, obstacle.bounds)) { continue; }
						Physics::Contact contact;
						if (!Physics::Intersect(shape, *obstacle.shape, contact) || contact.depth <= kMinDepth) { continue; }

						const Vector3 n = -contact.normal; // 自分を相手から離す向き
						if (n.y >= (std::max)(cosSlope, kMinEdgeUp) || IsWalkableEdge(*obstacle.shape, n)) {
							Translate({ 0.0f, contact.depth / n.y, 0.0f });
							grounded = true;
							groundNormal = n;
							velocity.y = (std::max)(velocity.y, 0.0f);
							any = true;
						} else if (obstacle.isStatic) {
							PushOffWall(n, contact.depth);
							any = true;
						}
					}
					if (!any) { return; }
				}
			}

			void PushOffWall(Vector3 n, float depth) {
				// 立っていた物は、急な坂でも上へは押されない（歩いて登れないように）
				if (startedGrounded && n.y > 0.0f) {
					const float flatLength = std::sqrt(n.x * n.x + n.z * n.z);
					if (flatLength < 1e-4f) { return; }
					depth /= flatLength;
					n = { n.x / flatLength, 0.0f, n.z / flatLength };
				}
				Translate(n * depth);
				const float into = MyMath::Dot(velocity, n);
				if (into < 0.0f) { velocity -= n * into; }
			}

			/// <summary>細かく分けて動く（速くても壁を抜けないように）</summary>
			void Slide(const Vector3& motion) {
				const float length = std::sqrt(MyMath::Dot(motion, motion));
				if (length < 1e-7f) { return; }
				const float thickness = shape.kind == Physics::Shape::Kind::Capsule
					? shape.radius
					: (std::min)({ shape.half.x, shape.half.y, shape.half.z });
				const float stepLength = (std::max)(thickness * 0.5f, 0.02f);
				const int steps = (std::clamp)(static_cast<int>(std::ceil(length / stepLength)), 1, kMaxSubsteps);
				const Vector3 step = motion / static_cast<float>(steps);
				for (int i = 0; i < steps; ++i) {
					Translate(step);
					Resolve();
				}
			}

			/// <summary>立っていたのに足元が離れたら、近くの床まで下りる。無ければ元の高さのまま（落ち始める）</summary>
			void SnapToGround() {
				if (grounded || !startedGrounded || velocity.y > 0.0f || body.snapDistance <= 0.0f) { return; }
				const Physics::Shape savedShape = shape;
				const Vector3 savedOffset = offset;
				Translate({ 0.0f, -body.snapDistance, 0.0f });
				Resolve();
				if (!grounded) {
					shape = savedShape;
					offset = savedOffset;
				}
			}
		};
	}

	void CharacterBodyComponent::RequestMove(const Vector3& velocity) {
		runtime.move += velocity;
		++runtime.pendingRequests;
		if (runtime.pendingRequests > kMaxPendingRequests && !runtime.reported) {
			runtime.reported = true;
			ReportProblem("[Character] requests are piling up: add \"CharacterBody\" to \"systems\" (after Behaviours, before Transform)\n");
		}
	}

	void CharacterBodyComponent::Load(const json& j) {
		gravity = j.value("gravity", gravity);
		maxFallSpeed = j.value("maxFallSpeed", maxFallSpeed);
		drag = j.value("drag", drag);
		maxSlopeDegrees = j.value("maxSlopeDegrees", maxSlopeDegrees);
		stepHeight = j.value("stepHeight", stepHeight);
		snapDistance = j.value("snapDistance", snapDistance);
	}

	json CharacterBodyComponent::Save() const {
		return {
			{ "gravity", gravity }, { "maxFallSpeed", maxFallSpeed }, { "drag", drag },
			{ "maxSlopeDegrees", maxSlopeDegrees }, { "stepHeight", stepHeight }, { "snapDistance", snapDistance },
		};
	}

	void CharacterBodySystem::Update(World& world) {
		const float dt = world.Clock().DeltaTime();

		// ぶつかる相手。形は前の Collision のもの（動く床は1フレーム遅れて見える）
		std::vector<Obstacle> obstacles;
		world.ForEach<TransformComponent, ColliderComponent>([&](Entity& entity, TransformComponent& transform, ColliderComponent& collider) {
			if (!collider.solid || !collider.enabled || !collider.runtime.hasShape) { return; }
			Obstacle obstacle;
			obstacle.shape = &collider.runtime.shape;
			obstacle.collider = &collider;
			obstacle.id = entity.GetId();
			obstacle.isStatic = !collider.movable || !transform.parent.empty();
			obstacle.bounds = Physics::Bounds(collider.runtime.shape);
			obstacles.push_back(obstacle);
		});

		world.ForEach<TransformComponent, CharacterBodyComponent>([&](Entity& entity, TransformComponent& transform, CharacterBodyComponent& body) {
			auto& rt = body.runtime;
			const Vector3 move = rt.move;
			rt.move = { 0.0f, 0.0f, 0.0f };
			rt.pendingRequests = 0;

			const ColliderComponent* collider = entity.Get<ColliderComponent>();
			if (!collider || !transform.parent.empty()) {
				if (!rt.reported) {
					rt.reported = true;
					ReportProblem("[Character] " + entity.GetName() + ": " + (collider ? "CharacterBody cannot have a parent" : "CharacterBody needs a Collider") + "\n");
				}
				return;
			}
			// 時間が止まっている間（ヒットストップ）は動かない。立っているかなどはそのまま
			if (dt <= 0.0f) { return; }

			rt.velocity.y = (std::max)(rt.velocity.y - body.gravity * dt, -body.maxFallSpeed);
			const float keep = (std::max)(0.0f, 1.0f - body.drag * dt);
			rt.velocity.x *= keep;
			rt.velocity.z *= keep;

			// Transform の行列は前の更新のものなので、今の位置で作る（親が無いのでローカル＝ワールド）
			const MyMath::Matrix4x4 matrix = MyMath::MakeAffineMatrix(transform.scale, transform.rotation, transform.position);
			const float cosSlope = std::cos(body.maxSlopeDegrees * std::numbers::pi_v<float> / 180.0f);
			Mover mover{ body, *collider, entity.GetId(), obstacles, collider->BuildWorldShape(matrix), cosSlope, rt.grounded, rt.velocity };

			// 横を先に動かす（坂を上る分を床の押し戻しで得てから、落ちる）
			mover.Slide({ (rt.velocity.x + move.x) * dt, 0.0f, (rt.velocity.z + move.z) * dt });
			mover.Slide({ 0.0f, (rt.velocity.y + move.y) * dt, 0.0f });
			mover.SnapToGround();

			transform.position += mover.offset;
			rt.grounded = mover.grounded;
			rt.groundNormal = mover.grounded ? mover.groundNormal : Vector3{ 0.0f, 1.0f, 0.0f };
		});
	}
}
