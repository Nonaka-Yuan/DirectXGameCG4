#include "UILayout.h"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

#include "UIComponents.h"
#include "UIStates.h"
#include "ECS/Components.h"
#include "ECS/EditorView.h"
#include "ECS/World.h"
#include "Base/GraphicsDevice.h"

using MyMath::Vector2;

namespace EwanEngine::UILayout {

	namespace {

		//=============================================================================
		// 内部の道具
		//=============================================================================


		// ===== 向きごとの割合で混ぜる =====
		Vector2 Lerp(const Vector2& a, const Vector2& b, const Vector2& t) {
			return { a.x + (b.x - a.x) * t.x, a.y + (b.y - a.y) * t.y };
		}

		// ===== アンカーの2つの角 =====
		/// <summary>親の四角の中の、アンカーの2つの角（anchorMin と anchorMax の点）</summary>
		void AnchorCorners(const Rect& parent, const UIRectComponent& rect, Vector2& a0, Vector2& a1) {
			a0 = { parent.min.x + rect.anchorMin.x * parent.size.x, parent.min.y + rect.anchorMin.y * parent.size.y };
			a1 = { parent.min.x + rect.anchorMax.x * parent.size.x, parent.min.y + rect.anchorMax.y * parent.size.y };
		}
	}

	namespace {
		/// <summary>四角を解くのに使う値（保存してある値か、見た目の値）</summary>
		struct Placement {
			Vector2 position, size, pivot, scale;
			float opacity;
			bool visible;
		};

		// ===== 決めた値で四角を解く =====
		Rect ResolveWith(const Rect& parent, const UIRectComponent& rect, const Vector2& position, const Vector2& sizeDelta, const Vector2& pivot) {
			// Unity と同じ: 大きさ = アンカーの幅 + size、基準の点 = アンカーの2つの角を pivot の割合で分けた点 + position
			Vector2 a0, a1;
			AnchorCorners(parent, rect, a0, a1);
			const Vector2 size = { (a1.x - a0.x) + sizeDelta.x, (a1.y - a0.y) + sizeDelta.y };
			const Vector2 anchorPoint = Lerp(a0, a1, pivot);
			const Vector2 pivotPoint = { anchorPoint.x + position.x, anchorPoint.y + position.y };
			return { { pivotPoint.x - pivot.x * size.x, pivotPoint.y - pivot.y * size.y }, size };
		}

		// ===== 3D の点を画面へ写す =====
		/// <summary>
		/// worldAnchor の UI の置き場（基準の画素）。RenderSystem が直前に描いたカメラで写す（エフェクトと同じカメラ）。
		/// まだ描いていない・付いていく物が無い・カメラの後ろなら false（出さない）
		/// </summary>
		bool ProjectWorldPoint(World& world, const UIRectComponent& rect, float rootWidth, Vector2& out) {
			if (!EditorView::HasLastMatrices()) { return false; }
			MyMath::Vector3 point = rect.worldPoint;
			if (!rect.worldFollow.empty()) {
				const Entity* target = world.FindByName(rect.worldFollow);
				const TransformComponent* transform = target ? target->Get<TransformComponent>() : nullptr;
				if (!transform) { return false; }
				const MyMath::Vector3 base = transform->GetWorldPosition();
				point = { base.x + point.x, base.y + point.y, base.z + point.z };
			}
			// 行ベクトルの流儀: クリップ座標 = (点, 1) × ビュー × 射影。w で割る前に後ろかどうかを見る
			const MyMath::Matrix4x4 viewProjection = MyMath::Multiply(EditorView::GetLastView(), EditorView::GetLastProjection());
			const auto& m = viewProjection.m;
			const float x = point.x * m[0][0] + point.y * m[1][0] + point.z * m[2][0] + m[3][0];
			const float y = point.x * m[0][1] + point.y * m[1][1] + point.z * m[2][1] + m[3][1];
			const float w = point.x * m[0][3] + point.y * m[1][3] + point.z * m[2][3] + m[3][3];
			if (w <= 1e-4f) { return false; }
			// 正規化した座標（-1〜1・上が +）→ 基準の画素（左上が原点・下が +）
			out = { (x / w * 0.5f + 0.5f) * rootWidth, (0.5f - y / w * 0.5f) * kReferenceHeight };
			return true;
		}

		// ===== 根の UI の親の四角 =====
		/// <summary>根の UI の親。ふつうは画面、worldAnchor なら写した点（大きさ 0）。写せなければ visible を false に</summary>
		Rect RootParent(World& world, const UIRectComponent& rect, float rootWidth, bool& visible) {
			visible = true;
			const Rect screen = { { 0.0f, 0.0f }, { rootWidth, kReferenceHeight } };
			if (!rect.worldAnchor) { return screen; }
			Vector2 point;
			if (!ProjectWorldPoint(world, rect, rootWidth, point)) {
				visible = false;
				return screen;
			}
			return { point, { 0.0f, 0.0f } };
		}

		/// <summary>拡大と移動（p → offset + p × scale）。親から子へ掛け合わせる</summary>
		struct Transform2 {
			Vector2 offset = { 0.0f, 0.0f };
			Vector2 scale = { 1.0f, 1.0f };

			// ===== 点を移す =====
			Vector2 Apply(const Vector2& p) const { return { offset.x + p.x * scale.x, offset.y + p.y * scale.y }; }
		};
	}

	//=============================================================================
	// 1つの四角
	//=============================================================================


	// ===== 親の中で四角を解く =====
	Rect ResolveIn(const Rect& parent, const UIRectComponent& rect) {
		return ResolveWith(parent, rect, rect.position, rect.size, rect.pivot);
	}

	// ===== 欲しい四角になる position と size を決める =====
	void PlaceIn(const Rect& parent, const Rect& desired, UIRectComponent& rect) {
		// ResolveIn の逆: size = 欲しい大きさ - アンカーの幅、position = 欲しい基準の点 - アンカーの点
		Vector2 a0, a1;
		AnchorCorners(parent, rect, a0, a1);
		rect.size = { desired.size.x - (a1.x - a0.x), desired.size.y - (a1.y - a0.y) };
		const Vector2 anchorPoint = Lerp(a0, a1, rect.pivot);
		const Vector2 pivotPoint = { desired.min.x + rect.pivot.x * desired.size.x, desired.min.y + rect.pivot.y * desired.size.y };
		rect.position = { pivotPoint.x - anchorPoint.x, pivotPoint.y - anchorPoint.y };
	}

	// ===== ゲージの塗りを当てる =====
	bool ApplyFill(const Rect& rect, float amount, const std::string& method, const std::string& origin,
		Rect& outRect, Vector2& uvBase, Vector2& uvSize) {
		const float a = (std::clamp)(amount, 0.0f, 1.0f);
		outRect = rect;
		uvBase = { 0.0f, 0.0f };
		uvSize = { 1.0f, 1.0f };
		if (method == "horizontal") {
			if (origin != "left" && origin != "right") { return false; }
			outRect.size.x = rect.size.x * a;
			uvSize.x = a;
			if (origin == "right") {
				// 右から塗る: 四角は右に寄せ、絵も右の端を使う
				outRect.min.x = rect.min.x + rect.size.x * (1.0f - a);
				uvBase.x = 1.0f - a;
			}
			return true;
		}
		if (method == "vertical") {
			if (origin != "top" && origin != "bottom") { return false; }
			outRect.size.y = rect.size.y * a;
			uvSize.y = a;
			if (origin == "bottom") {
				outRect.min.y = rect.min.y + rect.size.y * (1.0f - a);
				uvBase.y = 1.0f - a;
			}
			return true;
		}
		return false;
	}

	//=============================================================================
	// 画面の幅
	//=============================================================================


	// ===== 今の画面での根の横幅 =====
	float RootWidthForScreen() {
		const GraphicsDevice* dx = GraphicsDevice::GetInstance();
		const float height = static_cast<float>(dx->GetHeight());
		return height > 0.0f ? static_cast<float>(dx->GetWidth()) * kReferenceHeight / height : kReferenceHeight * 16.0f / 9.0f;
	}

	//=============================================================================
	// 全部の UI を解く・探す
	//=============================================================================


	// ===== 全部の UIRect を描く順に解く =====
	std::vector<Node> Resolve(World& world, float rootWidth, bool shown) {
		// --- UI だけを集める（World に入った順） ---
		struct Item {
			Entity* entity;
			UIRectComponent* rect;
			size_t sequence;
		};
		std::vector<Item> items;
		std::unordered_map<std::string, size_t> indexByName;
		world.ForEach<UIRectComponent>([&](Entity& entity, UIRectComponent& rect) {
			indexByName.emplace(entity.GetName(), items.size());
			items.push_back({ &entity, &rect, items.size() });
		});

		// --- 親ごとの子（親が見つからない・自分を指す物は根） ---
		constexpr size_t kRoot = static_cast<size_t>(-1);
		std::vector<std::vector<size_t>> children(items.size());
		std::vector<size_t> roots;
		std::vector<bool> missing(items.size(), false);
		for (size_t i = 0; i < items.size(); ++i) {
			size_t parent = kRoot;
			if (!items[i].rect->parent.empty()) {
				auto it = indexByName.find(items[i].rect->parent);
				if (it != indexByName.end() && it->second != i) { parent = it->second; } else { missing[i] = true; }
			}
			if (parent == kRoot) { roots.push_back(i); } else { children[parent].push_back(i); }
		}
		auto byOrder = [&](size_t a, size_t b) {
			if (items[a].rect->order != items[b].rect->order) { return items[a].rect->order < items[b].rect->order; }
			return items[a].sequence < items[b].sequence;
		};
		std::sort(roots.begin(), roots.end(), byOrder);
		for (auto& list : children) { std::sort(list.begin(), list.end(), byOrder); }

		// --- 親から子へ辿って解く（描く順）。輪になった物は、辿れずに残るので後で根として解く ---
		std::vector<Node> nodes;
		nodes.reserve(items.size());
		std::vector<bool> done(items.size(), false);
		const Rect screen = { { 0.0f, 0.0f }, { rootWidth, kReferenceHeight } };
		// 子は、親の拡大を当てる前の四角（layout）の中で解き、親から子へ掛け合わせた拡大で画面へ移す（Unity の localScale と同じ）
		auto visit = [&](auto&& self, size_t index, const Rect& parentLayout, const Transform2& parentTransform, bool parentVisible, float parentOpacity, int depth) -> void {
			if (done[index]) { return; }
			done[index] = true;
			Node node;
			node.entity = items[index].entity;
			node.rect = items[index].rect;
			const UIRectComponent& rect = *node.rect;
			Placement p = { rect.position, rect.size, rect.pivot, rect.scale, rect.opacity, rect.visible };
			if (shown) {
				if (const UIShown* s = UIStates::ShownOf(*node.entity)) { p = { s->position, s->size, s->pivot, s->scale, s->opacity, s->visible }; }
			}
			node.layout = ResolveWith(parentLayout, rect, p.position, p.size, p.pivot);
			const Vector2 pivotPoint = { node.layout.min.x + p.pivot.x * node.layout.size.x, node.layout.min.y + p.pivot.y * node.layout.size.y };
			// 自分の拡大（基準点が中心）を親の拡大の内側に掛ける
			// 基準点 c を中心に s 倍する移しは p → (c - c × s) + p × s。それを親の移しで画面へ送る
			const Transform2 own = { { pivotPoint.x - pivotPoint.x * p.scale.x, pivotPoint.y - pivotPoint.y * p.scale.y }, p.scale };
			const Vector2 ownOffset = parentTransform.Apply(own.offset);
			const Transform2 transform = { ownOffset, { parentTransform.scale.x * own.scale.x, parentTransform.scale.y * own.scale.y } };
			Vector2 min = transform.Apply(node.layout.min);
			Vector2 size = { node.layout.size.x * transform.scale.x, node.layout.size.y * transform.scale.y };
			// 裏返し（負の拡大）でも、左上の角と正の大きさにする
			if (size.x < 0.0f) { min.x += size.x; size.x = -size.x; }
			if (size.y < 0.0f) { min.y += size.y; size.y = -size.y; }
			node.resolved = { min, size };
			node.pivot = p.pivot;
			node.scale = transform.scale;
			node.opacity = parentOpacity * (std::clamp)(p.opacity, 0.0f, 1.0f);
			node.visible = parentVisible && p.visible;
			node.parentMissing = missing[index];
			node.depth = depth;
			nodes.push_back(node);
			const Rect mine = node.layout;
			const bool visible = node.visible;
			const float opacity = node.opacity;
			for (size_t child : children[index]) { self(self, child, mine, transform, visible, opacity, depth + 1); }
		};
		const Transform2 identity;
		for (size_t root : roots) {
			// 根の親は画面（3D の点に置く物は、写した点）
			bool rootVisible = true;
			const Rect parent = missing[root] ? screen : RootParent(world, *items[root].rect, rootWidth, rootVisible);
			visit(visit, root, parent, identity, rootVisible, 1.0f, 0);
		}
		for (size_t i = 0; i < items.size(); ++i) {
			if (!done[i]) {
				missing[i] = true;
				visit(visit, i, screen, identity, true, 1.0f, 0);
			}
		}
		return nodes;
	}

	// ===== 1つの UI の今の四角を探す =====
	bool Find(World& world, const Entity& entity, float rootWidth, Rect& out, Rect* parentOut) {
		const std::vector<Node> nodes = Resolve(world, rootWidth);
		const Rect screen = { { 0.0f, 0.0f }, { rootWidth, kReferenceHeight } };
		for (const Node& node : nodes) {
			if (node.entity != &entity) { continue; }
			out = node.resolved;
			if (parentOut) {
				// 根なら画面（3D の点に置く物は写した点。エディタで動かしても position が画素のずれのまま保たれる）
				bool rootVisible = true;
				*parentOut = node.parentMissing ? screen : RootParent(world, *node.rect, rootWidth, rootVisible);
				for (const Node& candidate : nodes) {
					if (!node.parentMissing && candidate.entity->GetName() == node.rect->parent) { *parentOut = candidate.resolved; break; }
				}
			}
			return true;
		}
		return false;
	}
}
