#include "UIEdit.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "UIComponents.h"
#include "UIStates.h"
#include "ECS/Prefab.h"
#include "ECS/World.h"

using MyMath::Vector2;

namespace EwanEngine::UIEdit {

	namespace {

		//=============================================================================
		// 内部の道具
		//=============================================================================


		/// <summary>アンカーのプリセットの 0〜2 番の割合（左 / 上・真ん中・右 / 下）</summary>
		constexpr std::array kAnchorValues = { 0.0f, 0.5f, 1.0f };

		struct Context {
			std::vector<UILayout::Node> nodes;
			const UILayout::Node* self = nullptr;
			UILayout::Rect parent;
		};

		// ===== 自分と親の四角を探す =====
		/// <summary>今の四角を全部解き、自分と親の四角を探す</summary>
		bool Find(World& world, const Entity& entity, float rootWidth, Context& out) {
			out.nodes = UILayout::Resolve(world, rootWidth);
			out.parent = { { 0.0f, 0.0f }, { rootWidth, UILayout::kReferenceHeight } };
			for (const UILayout::Node& node : out.nodes) {
				if (node.entity == &entity) { out.self = &node; break; }
			}
			if (!out.self) { return false; }
			if (!out.self->parentMissing && !out.self->rect->parent.empty()) {
				for (const UILayout::Node& node : out.nodes) {
					if (node.entity->GetName() == out.self->rect->parent) { out.parent = node.resolved; break; }
				}
			}
			return true;
		}

		// ===== 候補の線へ吸い付ける =====
		/// <summary>動く辺の値を、候補の線へ吸い付ける。いちばん近い物が threshold 以内なら、ずらす量を返す（無ければ 0 と false）</summary>
		bool Snap(const std::vector<float>& moving, const std::vector<float>& candidates, float threshold, float& shift, float& line) {
			float best = threshold;
			bool found = false;
			for (float m : moving) {
				for (float c : candidates) {
					const float d = c - m;
					if (std::abs(d) < best) { best = std::abs(d); shift = d; line = c; found = true; }
				}
			}
			return found;
		}

		// ===== グリッドに合わせる =====
		float SnapToGrid(float value, float grid) { return std::round(value / grid) * grid; }
	}

	//=============================================================================
	// つかんで動かす
	//=============================================================================


	// ===== 名前からつかむ所に =====
	bool HandleFromName(const std::string& name, Handle& out) {
		static const std::array<std::pair<const char*, Handle>, 9> kNames = { {
			{ "move", Handle::Move }, { "left", Handle::Left }, { "right", Handle::Right }, { "top", Handle::Top }, { "bottom", Handle::Bottom },
			{ "top-left", Handle::TopLeft }, { "top-right", Handle::TopRight }, { "bottom-left", Handle::BottomLeft }, { "bottom-right", Handle::BottomRight },
		} };
		for (const auto& [n, h] : kNames) {
			if (name == n) { out = h; return true; }
		}
		return false;
	}

	// ===== つかんで動かす・伸ばす =====
	std::vector<Guide> Drag(World& world, Entity& entity, const UILayout::Rect& start, Handle handle, const Vector2& delta,
		const DragOptions& options, float rootWidth) {
		// --- 動く辺を決めて動かす ---
		std::vector<Guide> guides;
		UIRectComponent* rect = entity.Get<UIRectComponent>();
		Context context;
		if (!rect || !Find(world, entity, rootWidth, context)) { return guides; }

		const bool moveLeft = handle == Handle::Move || handle == Handle::Left || handle == Handle::TopLeft || handle == Handle::BottomLeft;
		const bool moveRight = handle == Handle::Move || handle == Handle::Right || handle == Handle::TopRight || handle == Handle::BottomRight;
		const bool moveTop = handle == Handle::Move || handle == Handle::Top || handle == Handle::TopLeft || handle == Handle::TopRight;
		const bool moveBottom = handle == Handle::Move || handle == Handle::Bottom || handle == Handle::BottomLeft || handle == Handle::BottomRight;

		float left = start.min.x, right = start.min.x + start.size.x;
		float top = start.min.y, bottom = start.min.y + start.size.y;
		if (moveLeft) { left += delta.x; }
		if (moveRight) { right += delta.x; }
		if (moveTop) { top += delta.y; }
		if (moveBottom) { bottom += delta.y; }

		// --- 角で縦横比を保つ: 大きく変わった向きに、もう一方を合わせる ---
		const bool corner = handle == Handle::TopLeft || handle == Handle::TopRight || handle == Handle::BottomLeft || handle == Handle::BottomRight;
		if (options.keepAspect && corner && start.size.x > 0.0f && start.size.y > 0.0f) {
			const float aspect = start.size.x / start.size.y;
			const float w = right - left, h = bottom - top;
			if (std::abs(w / start.size.x) >= std::abs(h / start.size.y)) {
				const float newH = w / aspect;
				if (moveTop) { top = bottom - newH; } else { bottom = top + newH; }
			} else {
				const float newW = h * aspect;
				if (moveLeft) { left = right - newW; } else { right = left + newW; }
			}
		}

		// --- 吸い付き: グリッドが先。無ければ親と兄弟の端・真ん中（スマートガイド） ---
		const bool xMoves = moveLeft || moveRight;
		const bool yMoves = moveTop || moveBottom;
		if (options.grid > 0.0f) {
			if (handle == Handle::Move) {
				const float dx = SnapToGrid(left, options.grid) - left;
				const float dy = SnapToGrid(top, options.grid) - top;
				left += dx; right += dx; top += dy; bottom += dy;
			} else {
				if (moveLeft) { left = SnapToGrid(left, options.grid); }
				if (moveRight) { right = SnapToGrid(right, options.grid); }
				if (moveTop) { top = SnapToGrid(top, options.grid); }
				if (moveBottom) { bottom = SnapToGrid(bottom, options.grid); }
			}
		} else if (options.guides) {
			std::vector<float> xs, ys;
			std::vector<UILayout::Rect> others = { context.parent };
			for (const UILayout::Node& node : context.nodes) {
				if (node.entity == &entity || !node.visible || node.rect->parent != rect->parent) { continue; }
				others.push_back(node.resolved);
			}
			for (const UILayout::Rect& o : others) {
				xs.insert(xs.end(), { o.min.x, o.min.x + o.size.x * 0.5f, o.min.x + o.size.x });
				ys.insert(ys.end(), { o.min.y, o.min.y + o.size.y * 0.5f, o.min.y + o.size.y });
			}
			float shift = 0.0f, line = 0.0f;
			if (xMoves) {
				std::vector<float> moving;
				if (handle == Handle::Move) { moving = { left, (left + right) * 0.5f, right }; }
				else if (moveLeft) { moving = { left }; }
				else { moving = { right }; }
				if (Snap(moving, xs, options.threshold, shift, line)) {
					if (moveLeft) { left += shift; }
					if (moveRight) { right += shift; }
					guides.push_back({ true, line, 0.0f, 0.0f });
				}
			}
			if (yMoves) {
				std::vector<float> moving;
				if (handle == Handle::Move) { moving = { top, (top + bottom) * 0.5f, bottom }; }
				else if (moveTop) { moving = { top }; }
				else { moving = { bottom }; }
				if (Snap(moving, ys, options.threshold, shift, line)) {
					if (moveTop) { top += shift; }
					if (moveBottom) { bottom += shift; }
					guides.push_back({ false, line, 0.0f, 0.0f });
				}
			}
			// 線の長さ: 動かした四角と親の四角をまたぐ
			for (Guide& g : guides) {
				if (g.vertical) {
					g.from = (std::min)(top, context.parent.min.y);
					g.to = (std::max)(bottom, context.parent.min.y + context.parent.size.y);
				} else {
					g.from = (std::min)(left, context.parent.min.x);
					g.to = (std::max)(right, context.parent.min.x + context.parent.size.x);
				}
			}
		}

		// --- 裏返らないように（動かした辺を止める） ---
		constexpr float kMinSize = 1.0f;
		if (right - left < kMinSize) { if (moveLeft && !moveRight) { left = right - kMinSize; } else { right = left + kMinSize; } }
		if (bottom - top < kMinSize) { if (moveTop && !moveBottom) { top = bottom - kMinSize; } else { bottom = top + kMinSize; } }

		// --- アンカーを変えずに position と size へ書き戻す ---
		UILayout::PlaceIn(context.parent, { { left, top }, { right - left, bottom - top } }, *rect);
		return guides;
	}

	//=============================================================================
	// 選ぶ
	//=============================================================================


	// ===== 点の下の UI を選ぶ =====
	Entity* Pick(World& world, const Vector2& point, float rootWidth, EntityId behind) {
		const std::vector<UILayout::Node> nodes = UILayout::Resolve(world, rootWidth);
		std::vector<Entity*> hits;
		for (auto it = nodes.rbegin(); it != nodes.rend(); ++it) {
			if (!it->visible) { continue; }
			const UILayout::Rect& r = it->resolved;
			if (point.x >= r.min.x && point.y >= r.min.y && point.x < r.min.x + r.size.x && point.y < r.min.y + r.size.y) { hits.push_back(it->entity); }
		}
		if (hits.empty()) { return nullptr; }
		// 同じ点をもう一度: 前に選んだ物の次（奥）。いちばん奥の次は手前へ戻る
		for (size_t i = 0; i < hits.size(); ++i) {
			if (hits[i]->GetId() == behind) { return hits[(i + 1) % hits.size()]; }
		}
		return hits.front();
	}

	//=============================================================================
	// アンカーのプリセット
	//=============================================================================


	// ===== 名前からプリセットの番号に =====
	int AnchorIndexFromName(const std::string& name, bool vertical) {
		if (name == "stretch") { return 3; }
		if (name == (vertical ? "top" : "left")) { return 0; }
		if (name == (vertical ? "middle" : "center")) { return 1; }
		if (name == (vertical ? "bottom" : "right")) { return 2; }
		return -1;
	}

	// ===== プリセットのアンカーにする =====
	bool ApplyAnchorPreset(World& world, Entity& entity, int x, int y, bool match, float rootWidth) {
		UIRectComponent* rect = entity.Get<UIRectComponent>();
		Context context;
		if (!rect || x < 0 || x > 3 || y < 0 || y > 3 || !Find(world, entity, rootWidth, context)) { return false; }
		const UILayout::Rect current = context.self->resolved;
		rect->anchorMin = { x == 3 ? 0.0f : kAnchorValues[x], y == 3 ? 0.0f : kAnchorValues[y] };
		rect->anchorMax = { x == 3 ? 1.0f : kAnchorValues[x], y == 3 ? 1.0f : kAnchorValues[y] };
		if (!match) {
			// 画面の上の四角はそのまま（新しいアンカーから見た position と size に直す）
			UILayout::PlaceIn(context.parent, current, *rect);
			return true;
		}
		// pivot と位置も合わせる: 点ならその点にぴったり（大きさはそのまま）、伸びるなら親いっぱい
		rect->pivot = { x == 3 ? 0.5f : kAnchorValues[x], y == 3 ? 0.5f : kAnchorValues[y] };
		rect->position = { 0.0f, 0.0f };
		rect->size = { x == 3 ? 0.0f : current.size.x, y == 3 ? 0.0f : current.size.y };
		return true;
	}

	//=============================================================================
	// ひな形から作る（+ UI）
	//=============================================================================


	// ===== 名前からひな形に =====
	bool TemplateFromName(const std::string& name, Template& out) {
		static const std::array<std::pair<const char*, Template>, 5> kNames = { {
			{ "panel", Template::Panel }, { "image", Template::Image }, { "text", Template::Text }, { "button", Template::Button }, { "gauge", Template::Gauge },
		} };
		for (const auto& [n, t] : kNames) {
			if (name == n) { out = t; return true; }
		}
		return false;
	}

	// ===== ひな形のエンティティを作る =====
	std::vector<Entity*> Create(World& world, Template kind, Entity* parent) {
		// --- 四角の作り方 ---
		const std::string parentName = parent && parent->Has<UIRectComponent>() ? parent->GetName() : std::string();
		auto makeRect = [&](const std::string& parentOf, const Vector2& size) {
			UIRectComponent rect;
			rect.parent = parentOf;
			rect.anchorMin = rect.anchorMax = rect.pivot = { 0.5f, 0.5f };
			rect.position = { 0.0f, 0.0f };
			rect.size = size;
			return rect;
		};
		auto fillParent = [](const std::string& parentOf, const Vector2& inset) {
			UIRectComponent rect;
			rect.parent = parentOf;
			rect.anchorMin = { 0.0f, 0.0f };
			rect.anchorMax = { 1.0f, 1.0f };
			rect.pivot = { 0.5f, 0.5f };
			rect.position = { 0.0f, 0.0f };
			rect.size = { -inset.x * 2.0f, -inset.y * 2.0f };
			return rect;
		};

		std::vector<Entity*> created;
		auto create = [&](const char* base) -> Entity& {
			Entity& e = world.Create(Prefab::UniqueName(world, base));
			created.push_back(&e);
			return e;
		};

		// --- ひな形ごとに作る ---
		switch (kind) {
		case Template::Panel: {
			Entity& e = create("Panel");
			e.Add<UIRectComponent>() = makeRect(parentName, { 480.0f, 320.0f });
			e.Add<ImageComponent>().color = { 0.1f, 0.12f, 0.2f, 0.9f };
			break;
		}
		case Template::Image: {
			Entity& e = create("Image");
			e.Add<UIRectComponent>() = makeRect(parentName, { 128.0f, 128.0f });
			e.Add<ImageComponent>();
			break;
		}
		case Template::Text: {
			Entity& e = create("Text");
			e.Add<UIRectComponent>() = makeRect(parentName, { 240.0f, 60.0f });
			LabelComponent& label = e.Add<LabelComponent>();
			label.text = "Text";
			break;
		}
		case Template::Button: {
			Entity& e = create("Button");
			e.Add<UIRectComponent>() = makeRect(parentName, { 280.0f, 72.0f });
			e.Add<ImageComponent>().color = { 0.25f, 0.55f, 1.0f, 1.0f };
			e.Add<ButtonComponent>().action = "button";
			// 状態の見た目は UIStates（乗ると少し膨らんで明るく・押すと沈んで暗く）。Button の色は UIStates の付いた物には掛からない
			UIStatesComponent& states = e.Add<UIStatesComponent>();
			states.states["hover"].values = { { "UIRect.scale", { 1.05f, 1.05f } }, { "Image.color", { 0.38f, 0.66f, 1.0f, 1.0f } } };
			states.states["pressed"].values = { { "UIRect.scale", { 0.95f, 0.95f } }, { "Image.color", { 0.18f, 0.42f, 0.82f, 1.0f } } };
			states.states["pressed"].seconds = 0.04f;
			// パッド・キーで選んでいる間も、乗ったときと同じ見た目
			states.states["selected"] = states.states["hover"];
			states.states["disabled"].values = { { "UIRect.opacity", 0.5f } };
			// 文字は子（親いっぱい・真ん中寄せ）
			Entity& label = create("ButtonLabel");
			label.Add<UIRectComponent>() = fillParent(e.GetName(), { 0.0f, 0.0f });
			LabelComponent& l = label.Add<LabelComponent>();
			l.text = "Button";
			l.fontSize = 32.0f;
			l.weight = 700;
			l.align = "center";
			l.verticalAlign = "middle";
			break;
		}
		case Template::Gauge: {
			Entity& back = create("Gauge");
			back.Add<UIRectComponent>() = makeRect(parentName, { 360.0f, 28.0f });
			back.Add<ImageComponent>().color = { 0.0f, 0.0f, 0.0f, 0.6f };
			// 塗りは子（親いっぱいから少し内側）
			Entity& fill = create("GaugeFill");
			fill.Add<UIRectComponent>() = fillParent(back.GetName(), { 4.0f, 4.0f });
			ImageComponent& image = fill.Add<ImageComponent>();
			image.color = { 0.3f, 1.0f, 0.45f, 1.0f };
			image.fill.amount = 0.7f;
			break;
		}
		}
		return created;
	}
}
