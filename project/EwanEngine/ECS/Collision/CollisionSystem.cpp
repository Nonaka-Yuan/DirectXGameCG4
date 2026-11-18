#include "CollisionSystem.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

#include "ColliderComponent.h"
#include "ECS/Components.h"
#include "ECS/Systems.h"
#include "ECS/World.h"
#include "Base/Logger.h"

using MyMath::Vector3;

namespace EwanEngine {

	namespace {

		//=============================================================================
		// 内部の道具
		//=============================================================================


		/// <summary>これだけ離れていても「触れている」。押し離した直後（距離がちょうど半径の和）も当たり続けるように</summary>
		constexpr float kContactSlop = 1e-3f;
		/// <summary>押し離しの繰り返し。3体以上の団子は1回で解けない（数フレームかけて解ける）ので、2〜3で足りる</summary>
		constexpr int kPushIterations = 2;

		struct Body {
			Entity* entity = nullptr;
			TransformComponent* transform = nullptr;
			ColliderComponent* collider = nullptr;
			/// <summary>今の形（押し離しで動く）</summary>
			Physics::Shape shape;
			/// <summary>当たりを調べる形（`sweep` の球は前の位置からのカプセル）</summary>
			Physics::Shape probe;
			/// <summary>押されて動けるか（movable で、親が無い）</summary>
			bool canMove = false;
		};

		// ===== 値を確かめる =====
		/// <summary>
		/// 値がおかしければ1回だけ問題として報告します。判定できない値なら false（この Collider は今回は無いものとする）
		/// </summary>
		bool Validate(const Entity& entity, ColliderComponent& c) {
			using ShapeType = ColliderComponent::ShapeType;
			const bool round = c.shape == ShapeType::Sphere || c.shape == ShapeType::Capsule;
			std::string error;
			bool usable = true;
			if (!c.runtime.unknownShape.empty()) {
				error = "unknown shape \"" + c.runtime.unknownShape + "\" (use sphere / capsule / aabb / obb)";
				usable = false;
			} else if (round && !(c.radius > 0.0f)) {
				error = "radius must be > 0";
				usable = false;
			} else if (!round && !(c.size.x > 0.0f && c.size.y > 0.0f && c.size.z > 0.0f)) {
				error = "size must be > 0";
				usable = false;
			} else if (c.sweep && c.shape != ShapeType::Sphere) {
				error = "sweep works only with shape \"sphere\" (ignored)"; // 判定はする。sweep を無視するだけ
			}
			if (error.empty()) {
				c.runtime.reported = false;
			} else if (!c.runtime.reported) {
				ReportProblem("[Collision] " + entity.GetName() + ": " + error);
				c.runtime.reported = true;
			}
			return usable;
		}

	}

	//=============================================================================
	// Collision システム
	//=============================================================================


	// ===== 当たりを調べて押し離す =====
	void CollisionSystem::Update(World& world) {
		// --- 止めている間は形だけ作る ---
		// 止めている間（編集中・一時停止）は形だけ作る。当たり（runtime.hits）と sweep の前の位置はそのまま残す
		if (!world.IsSimulating()) {
			world.ForEach<TransformComponent, ColliderComponent>([&](Entity& entity, TransformComponent& transform, ColliderComponent& collider) {
				collider.runtime.hasShape = collider.enabled && transform.runtime.computed && Validate(entity, collider);
				if (collider.runtime.hasShape) { collider.runtime.shape = collider.BuildWorldShape(transform.runtime.world); }
			});
			return;
		}

		// --- 形を作る ---
		// 前の判定で触れていた相手（Enter / Exit を付けるため）。ここで覚えてから runtime.hits を作り直す
		std::unordered_map<ColliderComponent*, std::vector<ColliderHit>> previous;
		std::vector<Body> bodies;

		world.ForEach<TransformComponent, ColliderComponent>([&](Entity& entity, TransformComponent& transform, ColliderComponent& collider) {
			auto& hits = collider.runtime.hits;
			std::erase_if(hits, [](const ColliderHit& h) { return h.phase == HitPhase::Exit; }); // erase_if は条件に合う要素を全部取り除く
			previous[&collider] = std::move(hits);
			hits.clear();
			collider.runtime.hasShape = false;

			if (!collider.enabled || !transform.runtime.computed) {
				collider.runtime.hasPrevious = false;
				return;
			}
			if (!Validate(entity, collider)) { collider.runtime.hasPrevious = false; return; }

			Body body;
			body.entity = &entity;
			body.transform = &transform;
			body.collider = &collider;
			body.shape = collider.BuildWorldShape(transform.runtime.world);
			body.probe = body.shape;
			if (collider.sweep && collider.shape == ColliderComponent::ShapeType::Sphere && collider.runtime.hasPrevious) {
				body.probe.a = collider.runtime.previousCenter; // 前の位置 → 今の位置のカプセル
			}
			body.canMove = collider.solid && collider.movable && transform.parent.empty();
			bodies.push_back(body);
		});

		// --- 当たりを調べる（押す前の位置で）。作った順に i < j の組を1回ずつ ---
		for (size_t i = 0; i < bodies.size(); ++i) {
			const MyMath::AABB boundsI = Physics::Bounds(bodies[i].probe);
			for (size_t j = i + 1; j < bodies.size(); ++j) {
				ColliderComponent& ci = *bodies[i].collider;
				ColliderComponent& cj = *bodies[j].collider;
				const bool iWants = ci.Hits(cj.layer);
				const bool jWants = cj.Hits(ci.layer);
				if (!iWants && !jWants) { continue; }
				if (!Physics::Overlaps(boundsI, Physics::Bounds(bodies[j].probe), kContactSlop)) { continue; }
				Physics::Contact contact;
				if (!Physics::Intersect(bodies[i].probe, bodies[j].probe, contact, kContactSlop)) { continue; }
				const float depth = (std::max)(contact.depth, 0.0f);
				// normal は i → j。各自の hit には「自分を相手から離す向き」を入れる
				if (iWants) { ci.runtime.hits.push_back({ bodies[j].entity->GetId(), HitPhase::Enter, -contact.normal, contact.point, depth }); }
				if (jWants) { cj.runtime.hits.push_back({ bodies[i].entity->GetId(), HitPhase::Enter, contact.normal, contact.point, depth }); }
			}
		}

		// --- solid どうしを押し離す ---
		bool moved = false;
		for (int iteration = 0; iteration < kPushIterations; ++iteration) {
			for (size_t i = 0; i < bodies.size(); ++i) {
				for (size_t j = i + 1; j < bodies.size(); ++j) {
					Body& bi = bodies[i];
					Body& bj = bodies[j];
					if (!bi.collider->solid || !bj.collider->solid) { continue; }
					if (!bi.canMove && !bj.canMove) { continue; }
					if (!bi.collider->Hits(bj.collider->layer) && !bj.collider->Hits(bi.collider->layer)) { continue; }
					if (!Physics::Overlaps(Physics::Bounds(bi.shape), Physics::Bounds(bj.shape))) { continue; }
					Physics::Contact contact;
					if (!Physics::Intersect(bi.shape, bj.shape, contact) || contact.depth <= 0.0f) { continue; }
					// 動けるほうが受け持つ。両方動けるなら半分ずつ
					const float shareI = bi.canMove ? (bj.canMove ? 0.5f : 1.0f) : 0.0f;
					const float shareJ = 1.0f - shareI;
					if (shareI > 0.0f) {
						const Vector3 delta = contact.normal * (-contact.depth * shareI);
						bi.transform->position += delta;
						bi.shape.Translate(delta);
					}
					if (shareJ > 0.0f && bj.canMove) {
						const Vector3 delta = contact.normal * (contact.depth * shareJ);
						bj.transform->position += delta;
						bj.shape.Translate(delta);
					}
					moved = true;
				}
			}
		}
		if (moved) {
			// 押した結果をこのフレームの画面に出す（子も付いてくるよう、行列を全部作り直す）
			TransformSystem().Update(world);
		}

		// --- Enter / Stay / Exit を付ける ---
		for (Body& body : bodies) {
			ColliderComponent& c = *body.collider;
			c.runtime.shape = body.shape;
			c.runtime.hasShape = true;
			c.runtime.previousCenter = body.shape.a;
			c.runtime.hasPrevious = true;
		}
		for (auto& [collider, before] : previous) {
			auto& now = collider->runtime.hits;
			for (ColliderHit& hit : now) {
				const bool wasTouching = std::any_of(before.begin(), before.end(), [&](const ColliderHit& b) { return b.other == hit.other; });
				hit.phase = wasTouching ? HitPhase::Stay : HitPhase::Enter;
			}
			for (const ColliderHit& b : before) {
				const bool stillTouching = std::any_of(now.begin(), now.end(), [&](const ColliderHit& h) { return h.other == b.other; });
				if (stillTouching) { continue; }
				ColliderHit exit = b; // 向きと位置は最後に触れていたときのまま
				exit.phase = HitPhase::Exit;
				exit.depth = 0.0f;
				now.push_back(exit);
			}
		}
	}
}
