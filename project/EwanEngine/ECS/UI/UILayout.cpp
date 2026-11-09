#include "UILayout.h"
#include "UIComponents.h"
#include "ECS/World.h"
#include "Base/DirectXCommon.h"
#include <algorithm>
#include <unordered_map>
#include <unordered_set>

using MyMath::Vector2;

namespace EwanEngine::UILayout {

	namespace {
		Vector2 Lerp(const Vector2& a, const Vector2& b, const Vector2& t) {
			return { a.x + (b.x - a.x) * t.x, a.y + (b.y - a.y) * t.y };
		}

		/// <summary>親の四角の中の、アンカーの2つの角（anchorMin と anchorMax の点）</summary>
		void AnchorCorners(const Rect& parent, const UIRectComponent& rect, Vector2& a0, Vector2& a1) {
			a0 = { parent.min.x + rect.anchorMin.x * parent.size.x, parent.min.y + rect.anchorMin.y * parent.size.y };
			a1 = { parent.min.x + rect.anchorMax.x * parent.size.x, parent.min.y + rect.anchorMax.y * parent.size.y };
		}
	}

	Rect ResolveIn(const Rect& parent, const UIRectComponent& rect) {
		// Unity と同じ: 大きさ = アンカーの幅 + size、基準の点 = アンカーの2つの角を pivot の割合で分けた点 + position
		Vector2 a0, a1;
		AnchorCorners(parent, rect, a0, a1);
		const Vector2 size = { (a1.x - a0.x) + rect.size.x, (a1.y - a0.y) + rect.size.y };
		const Vector2 anchorPoint = Lerp(a0, a1, rect.pivot);
		const Vector2 pivotPoint = { anchorPoint.x + rect.position.x, anchorPoint.y + rect.position.y };
		return { { pivotPoint.x - rect.pivot.x * size.x, pivotPoint.y - rect.pivot.y * size.y }, size };
	}

	void PlaceIn(const Rect& parent, const Rect& desired, UIRectComponent& rect) {
		// ResolveIn の逆: size = 欲しい大きさ - アンカーの幅、position = 欲しい基準の点 - アンカーの点
		Vector2 a0, a1;
		AnchorCorners(parent, rect, a0, a1);
		rect.size = { desired.size.x - (a1.x - a0.x), desired.size.y - (a1.y - a0.y) };
		const Vector2 anchorPoint = Lerp(a0, a1, rect.pivot);
		const Vector2 pivotPoint = { desired.min.x + rect.pivot.x * desired.size.x, desired.min.y + rect.pivot.y * desired.size.y };
		rect.position = { pivotPoint.x - anchorPoint.x, pivotPoint.y - anchorPoint.y };
	}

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

	float RootWidthForScreen() {
		const DirectXCommon* dx = DirectXCommon::GetInstance();
		const float height = static_cast<float>(dx->GetHeight());
		return height > 0.0f ? static_cast<float>(dx->GetWidth()) * kReferenceHeight / height : kReferenceHeight * 16.0f / 9.0f;
	}

	std::vector<Node> Resolve(World& world, float rootWidth) {
		// UI だけを集める（World に入った順）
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

		// 親ごとの子（親が見つからない・自分を指す物は根）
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

		// 親から子へ辿って解く（描く順）。輪になった物は、辿れずに残るので後で根として解く
		std::vector<Node> nodes;
		nodes.reserve(items.size());
		std::vector<bool> done(items.size(), false);
		const Rect screen = { { 0.0f, 0.0f }, { rootWidth, kReferenceHeight } };
		auto visit = [&](auto&& self, size_t index, const Rect& parentRect, bool parentVisible, int depth) -> void {
			if (done[index]) { return; }
			done[index] = true;
			Node node;
			node.entity = items[index].entity;
			node.rect = items[index].rect;
			node.resolved = ResolveIn(parentRect, *node.rect);
			node.visible = parentVisible && node.rect->visible;
			node.parentMissing = missing[index];
			node.depth = depth;
			nodes.push_back(node);
			const Rect mine = node.resolved;
			const bool visible = node.visible;
			for (size_t child : children[index]) { self(self, child, mine, visible, depth + 1); }
		};
		for (size_t root : roots) { visit(visit, root, screen, true, 0); }
		for (size_t i = 0; i < items.size(); ++i) {
			if (!done[i]) {
				missing[i] = true;
				visit(visit, i, screen, true, 0);
			}
		}
		return nodes;
	}

	bool Find(World& world, const Entity& entity, float rootWidth, Rect& out, Rect* parentOut) {
		const std::vector<Node> nodes = Resolve(world, rootWidth);
		const Rect screen = { { 0.0f, 0.0f }, { rootWidth, kReferenceHeight } };
		for (const Node& node : nodes) {
			if (node.entity != &entity) { continue; }
			out = node.resolved;
			if (parentOut) {
				*parentOut = screen;
				for (const Node& candidate : nodes) {
					if (!node.parentMissing && candidate.entity->GetName() == node.rect->parent) { *parentOut = candidate.resolved; break; }
				}
			}
			return true;
		}
		return false;
	}
}
