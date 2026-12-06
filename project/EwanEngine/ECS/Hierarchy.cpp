#include "Hierarchy.h"

#include <array>
#include <cmath>
#include <unordered_set>

#include "Components.h"
#include "UI/UIComponents.h"
#include "UI/UILayout.h"

using MyMath::Matrix4x4;
using MyMath::Quaternion;
using MyMath::Vector3;

namespace EwanEngine::Hierarchy {

	//=============================================================================
	// 内部の道具（行列を分け直す）
	//=============================================================================


	namespace {
		// ===== 回転の行列からクォータニオンを作る =====
		/// <summary>
		/// 回転の行列 → クォータニオン。**MyMath::MakeRotateMatrix の逆**（あちらは行ベクトルの流儀なので、教科書の式の転置になっている）
		/// </summary>
		Quaternion FromRotationRows(const std::array<Vector3, 3>& rows) {
			const float m00 = rows[0].x, m01 = rows[0].y, m02 = rows[0].z;
			const float m10 = rows[1].x, m11 = rows[1].y, m12 = rows[1].z;
			const float m20 = rows[2].x, m21 = rows[2].y, m22 = rows[2].z;
			const float trace = m00 + m11 + m22;
			Quaternion q{};
			// いちばん大きい成分から求める（小さい数で割って誤差が大きくならないように）
			if (trace > 0.0f) {
				const float s = std::sqrt(1.0f + trace) * 2.0f; // 4w
				q.w = 0.25f * s;
				q.x = (m12 - m21) / s;
				q.y = (m20 - m02) / s;
				q.z = (m01 - m10) / s;
			} else if (m00 > m11 && m00 > m22) {
				const float s = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f; // 4x
				q.x = 0.25f * s;
				q.w = (m12 - m21) / s;
				q.y = (m01 + m10) / s;
				q.z = (m20 + m02) / s;
			} else if (m11 > m22) {
				const float s = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f; // 4y
				q.y = 0.25f * s;
				q.w = (m20 - m02) / s;
				q.x = (m01 + m10) / s;
				q.z = (m12 + m21) / s;
			} else {
				const float s = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f; // 4z
				q.z = 0.25f * s;
				q.w = (m01 - m10) / s;
				q.x = (m20 + m02) / s;
				q.y = (m12 + m21) / s;
			}
			const float length = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
			return length > 0.0f ? Quaternion{ q.x / length, q.y / length, q.z / length, q.w / length } : Quaternion{ 0.0f, 0.0f, 0.0f, 1.0f };
		}

		// ===== 行列を大きさ・回転・位置に分ける =====
		/// <summary>
		/// 行列（MakeAffineMatrix = 大きさ × 回転 × 位置）を分け直す。1〜3行目が「大きさ × 回転の行」、4行目が位置
		/// </summary>
		void Decompose(const Matrix4x4& m, Vector3& scale, Quaternion& rotation, Vector3& position) {
			// 各行の長さが大きさ、長さで割った向きが回転の行
			std::array<Vector3, 3> rows;
			float* s = &scale.x;
			for (int i = 0; i < 3; ++i) {
				rows[i] = { m.m[i][0], m.m[i][1], m.m[i][2] };
				s[i] = MyMath::Length(rows[i]);
				if (s[i] > 1e-6f) { rows[i] = rows[i] / s[i]; }
			}
			// 左手と右手が入れ替わっている（大きさが負）なら、X の向きを裏返して回転を正しい形にする
			if (MyMath::Dot(MyMath::Cross(rows[0], rows[1]), rows[2]) < 0.0f) {
				scale.x = -scale.x;
				rows[0] = -rows[0];
			}
			rotation = FromRotationRows(rows);
			position = { m.m[3][0], m.m[3][1], m.m[3][2] };
		}

		// ===== 今のワールド行列 =====
		/// <summary>今のワールド行列（Transform が回った後の値。親が付いていなければ自分の値から作る）</summary>
		Matrix4x4 WorldOf(const TransformComponent& t) {
			return t.runtime.computed ? t.runtime.world : MyMath::MakeAffineMatrix(t.scale, t.rotation, t.position);
		}
	}

	//=============================================================================
	// 親子を辿る
	//=============================================================================


	// ===== 親の名前 =====
	const std::string& ParentName(const Entity& entity) {
		static const std::string kNone;
		if (const UIRectComponent* r = entity.Get<UIRectComponent>()) { return r->parent; }
		const TransformComponent* t = entity.Get<TransformComponent>();
		return t ? t->parent : kNone;
	}

	// ===== 直接の子 =====
	std::vector<Entity*> ChildrenOf(const World& world, const Entity& entity) {
		std::vector<Entity*> children;
		for (const auto& e : world.GetEntities()) {
			if (e.get() != &entity && ParentName(*e) == entity.GetName()) { children.push_back(e.get()); }
		}
		return children;
	}

	// ===== 子・孫を全部集める =====
	std::vector<Entity*> CollectTree(const World& world, Entity& root) {
		std::vector<Entity*> tree = { &root };
		std::unordered_set<std::string> names = { root.GetName() };
		std::unordered_set<const Entity*> taken = { &root };
		// 親が集めた名前の中にある物を足す。子が親より先に並んでいることもあるので、増えなくなるまで回す
		bool grew = true;
		while (grew) {
			grew = false;
			for (const auto& e : world.GetEntities()) {
				if (taken.contains(e.get())) { continue; }
				const std::string& parent = ParentName(*e);
				if (!parent.empty() && names.contains(parent)) {
					tree.push_back(e.get());
					taken.insert(e.get());
					names.insert(e->GetName());
					grew = true;
				}
			}
		}
		return tree;
	}

	// ===== 木をまとめて作る =====
	Tree BuildTree(const World& world) {
		Tree tree;
		for (const auto& e : world.GetEntities()) {
			const std::string& parentName = ParentName(*e);
			Entity* parent = parentName.empty() ? nullptr : world.FindByName(parentName);
			// 親が無い・見つからない・自分自身なら根（自分を親にしている物も、木から消えないように）
			if (!parent || parent == e.get()) {
				tree.roots.push_back(e.get());
				continue;
			}
			tree.children[parent].push_back(e.get());
		}
		return tree;
	}

	// ===== 木の直接の子 =====
	const std::vector<Entity*>& Tree::ChildrenOf(const Entity& entity) const {
		static const std::vector<Entity*> kNone;
		auto it = children.find(&entity);
		return it == children.end() ? kNone : it->second;
	}

	// ===== 自分か祖先か =====
	bool IsSelfOrAncestor(const World& world, const Entity& ancestor, const Entity& entity) {
		const Entity* current = &entity;
		// 輪になっていても止まるよう、辿る回数を数で縛る
		for (size_t guard = 0; current && guard <= world.GetEntities().size(); ++guard) {
			if (current == &ancestor) { return true; }
			const std::string& parent = ParentName(*current);
			current = parent.empty() ? nullptr : world.FindByName(parent);
		}
		return false;
	}

	//=============================================================================
	// 親子と名前を変える
	//=============================================================================


	// ===== 親を変える（見た目の位置はそのまま） =====
	bool SetParent(World& world, Entity& child, Entity* parent) {
		if (parent && IsSelfOrAncestor(world, child, *parent)) { return false; }

		// --- UI ---
		// UI: 画面の上の四角を保つ（親の四角の中で position と size を決め直す）
		if (UIRectComponent* r = child.Get<UIRectComponent>()) {
			if (parent && !parent->Has<UIRectComponent>()) { return false; }
			const float rootWidth = UILayout::RootWidthForScreen();
			UILayout::Rect current;
			if (!UILayout::Find(world, child, rootWidth, current)) { return false; }
			UILayout::Rect parentRect = { { 0.0f, 0.0f }, { rootWidth, UILayout::kReferenceHeight } };
			if (parent && !UILayout::Find(world, *parent, rootWidth, parentRect)) { return false; }
			UILayout::PlaceIn(parentRect, current, *r);
			r->parent = parent ? parent->GetName() : std::string();
			return true;
		}

		// --- 3D ---
		if (parent && parent->Has<UIRectComponent>()) { return false; }
		TransformComponent& t = child.Has<TransformComponent>() ? *child.Get<TransformComponent>() : child.Add<TransformComponent>();

		// 子のワールド = 子のローカル × 親のワールド（行ベクトルの流儀）なので、ローカル = ワールド × 親のワールドの逆
		const Matrix4x4 childWorld = WorldOf(t);
		Matrix4x4 local = childWorld;
		if (parent) {
			if (const TransformComponent* p = parent->Get<TransformComponent>()) {
				local = MyMath::Multiply(childWorld, MyMath::Inverse(WorldOf(*p)));
			}
		}
		Decompose(local, t.scale, t.rotation, t.position);
		t.parent = parent ? parent->GetName() : std::string();
		t.runtime.parentId = parent ? parent->GetId() : kInvalidEntity;
		return true;
	}

	// ===== ワールド行列を決めて書く =====
	bool SetWorldMatrix(World& world, Entity& entity, const Matrix4x4& worldMatrix) {
		TransformComponent* t = entity.Get<TransformComponent>();
		if (!t) { return false; }
		Matrix4x4 local = worldMatrix;
		if (!t->parent.empty()) {
			const Entity* parent = world.FindByName(t->parent);
			if (const TransformComponent* p = parent ? parent->Get<TransformComponent>() : nullptr) {
				local = MyMath::Multiply(worldMatrix, MyMath::Inverse(WorldOf(*p)));
			}
		}
		Decompose(local, t->scale, t->rotation, t->position);
		// 次の更新を待たずに、今の絵とギズモが新しい位置を指すように（子は次の更新で付いてくる）
		t->runtime.world = worldMatrix;
		return true;
	}

	// ===== 名前を変える（子の parent も） =====
	void Rename(World& world, Entity& entity, const std::string& name) {
		const std::string old = entity.GetName();
		if (old == name) { return; }
		for (const auto& e : world.GetEntities()) {
			if (e.get() == &entity) { continue; }
			if (UIRectComponent* r = e->Get<UIRectComponent>()) {
				if (r->parent == old) { r->parent = name; }
			} else if (TransformComponent* t = e->Get<TransformComponent>(); t && t->parent == old) {
				t->parent = name;
			}
		}
		world.Rename(entity, name);
	}
}
