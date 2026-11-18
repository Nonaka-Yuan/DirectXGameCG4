#include "CharacterBody.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

#include "ColliderComponent.h"
#include "Base/Logger.h"
#include "ECS/Components.h"
#include "ECS/EditorLabels.h"
#include "ECS/InspectContext.h"
#include "ECS/World.h"

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

using nlohmann::json;
using MyMath::Vector3;

namespace EwanEngine {

	namespace {

		//=============================================================================
		// 動かす計算（内部の道具）
		//=============================================================================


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

			// ===== 形を平行に動かす =====
			void Translate(const Vector3& delta) {
				shape.Translate(delta);
				offset += delta;
			}

			// ===== 段差の角に立てるか =====
			/// <summary>
			/// 丸い足が段差の角に乗ったか。角の少し内側を真上から調べて、そこが立てる面なら床として扱う
			/// （急な坂なら内側の面も急なので、床にならない）
			/// </summary>
			bool IsWalkableEdge(const Physics::Shape& other, const Vector3& n) const {
				if (shape.kind != Physics::Shape::Kind::Capsule || body.stepHeight <= 0.0f || n.y < kMinEdgeUp) { return false; }
				// 角に触れた点の高さは、足の一番下から radius * (1 - n.y) 上。それが段差の高さを超えれば越えられない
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

			// ===== めり込みを押し戻す =====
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
							// 面の向きに depth 離すのと同じだけ面から離れるよう、真上へ depth / n.y 上げる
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

			// ===== 壁から押し離す =====
			void PushOffWall(Vector3 n, float depth) {
				// 立っていた物は、急な坂でも上へは押されない（歩いて登れないように）
				if (startedGrounded && n.y > 0.0f) {
					const float flatLength = std::sqrt(n.x * n.x + n.z * n.z);
					if (flatLength < 1e-4f) { return; }
					depth /= flatLength;
					n = { n.x / flatLength, 0.0f, n.z / flatLength };
				}
				Translate(n * depth);
				// 壁へ向かう分の速さだけを消す（壁に沿って滑る）
				const float into = MyMath::Dot(velocity, n);
				if (into < 0.0f) { velocity -= n * into; }
			}

			// ===== 細かく分けて動く =====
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

			// ===== 足元の床へ下りる =====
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

	//=============================================================================
	// CharacterBody 部品
	//=============================================================================


	// ===== この更新だけの移動を頼む =====
	void CharacterBodyComponent::RequestMove(const Vector3& velocity) {
		runtime.move += velocity;
		++runtime.pendingRequests;
		if (runtime.pendingRequests > kMaxPendingRequests && !runtime.reported) {
			runtime.reported = true;
			ReportProblem("[Character] requests are piling up: add \"CharacterBody\" to \"systems\" (after Behaviours, before Transform)\n");
		}
	}

	// ===== JSON から読む =====
	void CharacterBodyComponent::Load(const json& j) {
		gravity = j.value("gravity", gravity);
		maxFallSpeed = j.value("maxFallSpeed", maxFallSpeed);
		drag = j.value("drag", drag);
		maxSlopeDegrees = j.value("maxSlopeDegrees", maxSlopeDegrees);
		stepHeight = j.value("stepHeight", stepHeight);
		snapDistance = j.value("snapDistance", snapDistance);
	}

	// ===== JSON に書く =====
	json CharacterBodyComponent::Save() const {
		return {
			{ "gravity", gravity }, { "maxFallSpeed", maxFallSpeed }, { "drag", drag },
			{ "maxSlopeDegrees", maxSlopeDegrees }, { "stepHeight", stepHeight }, { "snapDistance", snapDistance },
		};
	}

	// ===== 作り方の間違いを調べる =====
	CharacterBodyComponent::Diagnosis CharacterBodyComponent::Diagnose(World& world, const Entity& self) {
		// --- 足元のずれ ---
		Diagnosis result;
		const ColliderComponent* collider = self.Get<ColliderComponent>();
		if (!collider) {
			result.noCollider = true;
			return result;
		}
		// 足元: 形の下の端（ローカル）× 大きさ。箱と球も同じ考え方
		float bottom = collider->center.y;
		switch (collider->shape) {
		case ColliderComponent::ShapeType::Capsule: bottom -= (std::max)(collider->height * 0.5f, collider->radius); break;
		case ColliderComponent::ShapeType::Sphere: bottom -= collider->radius; break;
		default: bottom -= collider->size.y * 0.5f; break;
		}
		const TransformComponent* transform = self.Get<TransformComponent>();
		const float scaleY = transform ? transform->scale.y : 1.0f;
		result.footBelowOrigin = (std::max)(0.0f, -bottom * scaleY);
		result.suggestedCenterY = collider->center.y - bottom;

		// --- 床・壁になる相手 ---
		// CharacterBodySystem と同じ選び方: どちらかが相手を当たる相手に書いている
		bool anySolid = false;
		world.ForEach<ColliderComponent>([&](Entity& entity, ColliderComponent& other) {
			if (&entity == &self || !other.enabled) { return; }
			if (!collider->Hits(other.layer) && !other.Hits(collider->layer)) { return; }
			if (other.solid) {
				anySolid = true;
			} else if (std::find(collider->hits.begin(), collider->hits.end(), other.layer) != collider->hits.end()) {
				// "*" で拾った当たりだけの物（拾い物など）は、わざとなので数えない。名前で書いた相手だけ
				result.notSolid.push_back(entity.GetName());
			}
		});
		result.noSolidObstacle = !anySolid;
		return result;
	}

	// ===== Inspector の欄 =====
	void CharacterBodyComponent::Inspect() {
		IComponent::Inspect();
#ifdef USE_IMGUI
		World* world = InspectContext::world;
		const Entity* self = InspectContext::entity;
		if (!world || !self) { return; }
		const Diagnosis d = Diagnose(*world, *self);
		if (d.noCollider) {
			EditorLabels::Warning("Collider が要る（形 capsule をすすめる）");
			return;
		}
		if (!d.notSolid.empty()) {
			std::string names;
			for (const std::string& name : d.notSolid) { names += (names.empty() ? "" : ", ") + name; }
			EditorLabels::Warning("床・壁にならない（押し離すが切れている）: %s", names.c_str());
			ImGui::SetItemTooltip("CharacterBody が立つ・止まるのは、Collider の「押し離す」が入った物だけ。\n当たる相手に書いた物の Collider で「押し離す」を入れる");
		}
		if (d.noSolidObstacle) {
			EditorLabels::Warning("立てる床が無い（当たる相手に「押し離す」の Collider が無い）。落ち続ける");
		}
		if (d.footBelowOrigin > 0.01f) {
			EditorLabels::Warning("形の下の端が位置より %.2f m 下（中心の Y を %.2f にすると足元＝位置）", d.footBelowOrigin, d.suggestedCenterY);
		}
#endif
	}

	//=============================================================================
	// CharacterBody システム
	//=============================================================================


	// ===== キャラを動かす =====
	void CharacterBodySystem::Update(World& world) {
		const float dt = world.Clock().DeltaTime();

		// --- ぶつかる相手を集める ---
		// 形は前の Collision のもの（動く床は1フレーム遅れて見える）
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

		// --- キャラごとに動かす ---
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
			// 立てる坂の角度を、面の向きの上向きの下限（cos）にする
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
