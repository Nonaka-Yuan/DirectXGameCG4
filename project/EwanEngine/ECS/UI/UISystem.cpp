#include "UISystem.h"
#include "UIComponents.h"
#include "UILayout.h"
#include "UIEvents.h"
#include "ECS/EditorView.h"
#include "Framework/Application.h"
#include "Input/Input.h"
#include "ECS/World.h"
#include "2D/Font.h"
#include "2D/Sprite.h"
#include "2D/Text.h"
#include "Base/AssetPath.h"
#include "Base/DirectXCommon.h"
#include "Base/Logger.h"
#include "Graphics/TextureManager.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <unordered_set>

using MyMath::Vector2;
using MyMath::Vector4;

namespace EwanEngine {

	namespace {
		constexpr std::string_view kEnginePrefix = "engine:";

		/// <summary>"engine:white1x1.png" → エンジンの resources のパス。それ以外はそのまま（ゲームのフォルダから）</summary>
		std::string ResolveTexture(const std::string& name) {
			if (name.starts_with(kEnginePrefix)) { return EngineAsset("resources/" + name.substr(kEnginePrefix.size())); }
			return name;
		}

		bool FileExists(const std::string& utf8Path) {
			// パスは UTF-8（日本語のフォルダでも読めるように、char8_t として渡す）
			const std::u8string u8(utf8Path.begin(), utf8Path.end());
			std::error_code ec;
			return std::filesystem::exists(std::filesystem::path(u8), ec);
		}

		/// <summary>"engine:NotoSansJP" → エンジンの resources/fonts/ の中の NotoSansJP.ttf / -VF.ttf / .otf の見つかったもの</summary>
		std::string ResolveFont(const std::string& name) {
			if (!name.starts_with(kEnginePrefix)) { return name; }
			const std::string base = name.substr(kEnginePrefix.size());
			for (const char* suffix : { ".ttf", "-VF.ttf", ".otf" }) {
				const std::string path = EngineAsset("resources/fonts/" + base + suffix);
				if (FileExists(path)) { return path; }
			}
			return EngineAsset("resources/fonts/" + base + ".ttf");
		}

		/// <summary>寄せ方の名前 → 0（左・上）/ 0.5（真ん中）/ 1（右・下）</summary>
		float AlignFraction(const std::string& align) {
			if (align == "center" || align == "middle") { return 0.5f; }
			if (align == "right" || align == "bottom") { return 1.0f; }
			return 0.0f;
		}

		Vector4 Multiply(const Vector4& a, const Vector4& b) { return { a.x * b.x, a.y * b.y, a.z * b.z, a.w * b.w }; }

		/// <summary>
		/// 絵の一部（uvBase〜uvBase+uvSize）を、画面の四角（左上 min・大きさ size。画面の画素）に描く。同じ Sprite を何度描いてもよい（描くたびに頂点と定数を写す）
		/// </summary>
		void DrawPiece(Sprite& sprite, uint32_t texture, const Vector2& min, const Vector2& size, const Vector2& uvBase, const Vector2& uvSize, const Vector4& color) {
			if (size.x <= 0.0f || size.y <= 0.0f) { return; }
			sprite.SetAnchorPoint({ 0.0f, 0.0f });
			sprite.SetPosition(min);
			sprite.SetSize(size);
			sprite.SetTexBase(uvBase);
			sprite.SetTexSize(uvSize);
			sprite.SetColor(color);
			sprite.Update();
			sprite.Draw(texture);
		}

		/// <summary>
		/// 9 スライス: 絵の端（画素）を同じ大きさのまま角に置き、辺と真ん中だけ伸ばす。四角が端より小さければ、端を同じ割合で縮める
		/// </summary>
		void DrawSliced(Sprite& sprite, uint32_t texture, const Vector2& min, const Vector2& size, const Vector4& slicePixels,
			const Vector2& textureSize, float scale, const Vector4& color) {
			// 画面の上の端の太さ（基準の画素 = 絵の画素として、画面の倍率を掛ける）
			float left = slicePixels.x * scale, right = slicePixels.y * scale, top = slicePixels.z * scale, bottom = slicePixels.w * scale;
			if (left + right > size.x && left + right > 0.0f) { const float k = size.x / (left + right); left *= k; right *= k; }
			if (top + bottom > size.y && top + bottom > 0.0f) { const float k = size.y / (top + bottom); top *= k; bottom *= k; }
			const float xs[4] = { min.x, min.x + left, min.x + size.x - right, min.x + size.x };
			const float ys[4] = { min.y, min.y + top, min.y + size.y - bottom, min.y + size.y };
			const float us[4] = { 0.0f, slicePixels.x / textureSize.x, 1.0f - slicePixels.y / textureSize.x, 1.0f };
			const float vs[4] = { 0.0f, slicePixels.z / textureSize.y, 1.0f - slicePixels.w / textureSize.y, 1.0f };
			for (int row = 0; row < 3; ++row) {
				for (int column = 0; column < 3; ++column) {
					DrawPiece(sprite, texture,
						{ xs[column], ys[row] }, { xs[column + 1] - xs[column], ys[row + 1] - ys[row] },
						{ us[column], vs[row] }, { us[column + 1] - us[column], vs[row + 1] - vs[row] }, color);
				}
			}
		}

		Text::Align ToAlign(const std::string& align) {
			if (align == "center") { return Text::Align::kCenter; }
			if (align == "right") { return Text::Align::kRight; }
			return Text::Align::kLeft;
		}
	}

	/// <summary>エンティティ1つぶんの描画用の分身。描画側の持ち物</summary>
	struct UISystem::Proxy {
		std::unique_ptr<Sprite> image;
		/// <summary>image を作ったときの絵（変わったら作り直す。Sprite は絵の大きさを作ったときに覚えるため）</summary>
		std::string imageTexture;
		uint32_t textureHandle = 0;
		std::unique_ptr<Text> text;
		Font* font = nullptr;
	};

	UISystem::UISystem() = default;

	UISystem::~UISystem() {
		// 前のフレームはまだ GPU が描いているかもしれない。分身とフォントは GPU が使い終わってから捨てる
		DirectXCommon* dx = DirectXCommon::GetInstance();
		for (auto& [id, proxy] : proxies_) { dx->DeferDelete(std::move(proxy)); }
		for (auto& [key, font] : fonts_) { dx->DeferDelete(std::move(font)); }
		// 読まれなかったボタンの控えを、次の World に持ち越さない
		if (world_) { UIEvents::Clear(*world_); }
	}

	float UISystem::CurrentScale() const {
		const float height = static_cast<float>(DirectXCommon::GetInstance()->GetHeight());
		return height > 0.0f ? height / kReferenceHeight : 1.0f;
	}

	void UISystem::ReportOnce(const std::string& key, const std::string& message) {
		if (reported_.insert(key).second) { ReportProblem(message); }
	}

	Font* UISystem::GetFont(const std::string& name, int weight, float pixelSize) {
		const int size = (std::max)(1, static_cast<int>(std::lround(pixelSize)));
		const std::string key = name + "|" + std::to_string(weight) + "|" + std::to_string(size);
		auto it = fonts_.find(key);
		if (it != fonts_.end()) { return it->second.get(); }
		const std::string path = ResolveFont(name);
		if (!FileExists(path)) {
			ReportOnce("font:" + name, "[UI] font not found: " + name + " (" + path + ")");
			return fonts_.emplace(key, nullptr).first->second.get();
		}
		std::unique_ptr<Font> font = Font::Load(path, static_cast<float>(size), weight);
		if (!font) { ReportOnce("font:" + name, "[UI] cannot load font: " + path); }
		return fonts_.emplace(key, std::move(font)).first->second.get();
	}

	void UISystem::Update(World& world) {
		DirectXCommon* dx = DirectXCommon::GetInstance();
		// 前の更新で押されたボタンの控えは、Behaviours が読み終わっている（UI は Behaviours より後に回る）
		UIEvents::Clear(world);
		world_ = &world;
		const float scale = CurrentScale();
		std::unordered_set<EntityId> alive;

		world.ForEach<UIRectComponent>([&](Entity& entity, UIRectComponent&) {
			ImageComponent* image = entity.Get<ImageComponent>();
			LabelComponent* label = entity.Get<LabelComponent>();
			if (!image && !label) { return; }
			alive.insert(entity.GetId());
			std::unique_ptr<Proxy>& proxy = proxies_[entity.GetId()];
			if (!proxy) { proxy = std::make_unique<Proxy>(); }

			// 絵: 変わったら作り直す（古いものは GPU が使い終わってから捨てる）
			if (image && (!proxy->image || proxy->imageTexture != image->texture)) {
				dx->DeferDelete(std::move(proxy->image));
				proxy->imageTexture = image->texture;
				const std::string path = ResolveTexture(image->texture);
				if (FileExists(path)) {
					proxy->textureHandle = TextureManager::GetInstance()->Load(path);
					proxy->image = Sprite::Create(proxy->textureHandle, { 0.0f, 0.0f });
				} else {
					ReportOnce("texture:" + image->texture, "[UI] texture not found: " + image->texture + " (entity " + entity.GetName() + ")");
				}
			} else if (!image && proxy->image) {
				dx->DeferDelete(std::move(proxy->image));
				proxy->imageTexture.clear();
			}

			// 文字: フォントは今の画面の大きさでの字の大きさごと
			if (label) {
				if (label->align != "left" && label->align != "center" && label->align != "right") {
					ReportOnce("align:" + label->align, "[UI] " + entity.GetName() + ": align must be left / center / right (got \"" + label->align + "\")");
				}
				if (!proxy->text) { proxy->text = std::make_unique<Text>(); }
				proxy->font = GetFont(label->font, label->weight, label->fontSize * scale);
			} else if (proxy->text) {
				dx->DeferDelete(std::move(proxy->text));
				proxy->font = nullptr;
			}
		});

		const float rootWidth = UILayout::RootWidthForScreen();
		const std::vector<UILayout::Node> nodes = UILayout::Resolve(world, rootWidth);
		UpdateButtons(world, nodes, rootWidth);

		// 親の名前が見つからない UI は、画面を親として描く（1回だけ知らせる）。知らない塗りの向きも
		for (const UILayout::Node& node : nodes) {
			if (const ImageComponent* image = node.entity->Get<ImageComponent>(); image && image->fill.amount < 1.0f) {
				UILayout::Rect r;
				Vector2 b, s;
				if (!UILayout::ApplyFill(node.resolved, image->fill.amount, image->fill.method, image->fill.origin, r, b, s)) {
					ReportOnce("fill:" + node.entity->GetName(), "[UI] " + node.entity->GetName() + ": fill.method must be horizontal (origin left / right) or vertical (origin top / bottom); got \"" + image->fill.method + "\" / \"" + image->fill.origin + "\"");
				}
			}
			if (node.parentMissing) {
				ReportOnce("parent:" + node.entity->GetName() + "|" + node.rect->parent, "[UI] " + node.entity->GetName() + ": parent \"" + node.rect->parent + "\" is not a UI entity (or makes a loop); laid out on the screen instead");
			}
		}

		for (auto it = proxies_.begin(); it != proxies_.end();) {
			if (alive.contains(it->first)) { ++it; continue; }
			dx->DeferDelete(std::move(it->second));
			it = proxies_.erase(it);
		}
	}

	void UISystem::UpdateButtons(World& world, const std::vector<UILayout::Node>& nodes, float rootWidth) {
		// 押せるのは再生中の Game ビューだけ（止めている間・Debug ビューのマウスはエディタの物）
		const bool live = world.IsSimulating() && !EditorView::IsDebug();
		float u = 0.0f, v = 0.0f;
		const bool hasCursor = live && GetGameViewCursor(u, v);
		const Vector2 point = { u * rootWidth, v * UILayout::kReferenceHeight };

		// カーソルの下の、いちばん手前の物（描く順の後ろから）。絵かボタンのある物が上にあれば、その下のボタンには届かない
		Entity* top = nullptr;
		if (hasCursor) {
			for (auto it = nodes.rbegin(); it != nodes.rend(); ++it) {
				if (!it->visible || (!it->entity->Has<ImageComponent>() && !it->entity->Has<ButtonComponent>())) { continue; }
				const UILayout::Rect& r = it->resolved;
				if (point.x >= r.min.x && point.y >= r.min.y && point.x < r.min.x + r.size.x && point.y < r.min.y + r.size.y) {
					top = it->entity;
					break;
				}
			}
		}

		Input* input = Input::GetInstance();
		const bool down = live && input->PushMouseButton(0);
		const bool pressedNow = live && input->TriggerMouseButton(0);
		const bool releasedNow = live && input->ReleaseMouseButton(0);
		world.ForEach<ButtonComponent>([&](Entity& entity, ButtonComponent& button) {
			auto& rt = button.runtime;
			if (!button.interactable) {
				rt.state = ButtonComponent::State::Disabled;
				rt.pressing = false;
				return;
			}
			const bool hovered = top == &entity;
			if (hovered && pressedNow) { rt.pressing = true; }
			if (releasedNow) {
				// 押し始めたボタンの上で離したら、押したことにする（押したまま外へ出て離したら取り消し）
				if (rt.pressing && hovered) { UIEvents::Click(world, entity, button.action); }
				rt.pressing = false;
			}
			if (!down) { rt.pressing = false; }
			rt.state = hovered ? (rt.pressing ? ButtonComponent::State::Pressed : ButtonComponent::State::Hover) : ButtonComponent::State::Normal;
		});
	}

	void UISystem::DrawUI(World& world) {
		if (hideOnScreen) { return; }
		// ゲームの絵: 左上から、画面の高さ / 1080 の倍率で、今の画面の縦横比の根の幅
		DrawTo(world, { { 0.0f, 0.0f }, CurrentScale(), UILayout::RootWidthForScreen() });
	}

	void UISystem::DrawTo(World& world, const DrawView& view) {
		const float scale = view.scale;
		const Vector2 origin = view.origin;
		// 親から子へ四角を解く（並びがそのまま描く順。子は親の上）
		const std::vector<UILayout::Node> nodes = UILayout::Resolve(world, view.rootWidth);

		struct Item {
			Entity* entity;
			const UIRectComponent* rect;
			UILayout::Rect resolved;
			Proxy* proxy;
		};
		std::vector<Item> items;
		for (const UILayout::Node& node : nodes) {
			if (!node.visible) { continue; }
			auto it = proxies_.find(node.entity->GetId());
			if (it == proxies_.end()) { continue; }
			items.push_back({ node.entity, node.rect, node.resolved, it->second.get() });
		}
		if (items.empty()) { return; }

		Sprite::PreDraw();
		for (const Item& item : items) {
			const UIRectComponent& rect = *item.rect;
			// 解いた四角（基準の画素）を画面の画素へ。pivot の点に、絵と文字の pivot を合わせて置く
			const Vector2 size = { item.resolved.size.x * scale, item.resolved.size.y * scale };
			const Vector2 pivotPoint = {
				origin.x + item.resolved.min.x * scale + rect.pivot.x * size.x,
				origin.y + item.resolved.min.y * scale + rect.pivot.y * size.y,
			};

			if (const ImageComponent* image = item.entity->Get<ImageComponent>(); image && item.proxy->image) {
				Sprite& sprite = *item.proxy->image;
				// ボタンなら、今の状態の色を掛ける（Unity の Color Tint）
				Vector4 color = image->color;
				if (const ButtonComponent* button = item.entity->Get<ButtonComponent>()) { color = Multiply(color, button->CurrentColor()); }
				// 塗り: 四角を縮め、絵は潰さずに切る（9 スライスなら、縮んだ四角を 9 スライスで描く）
				UILayout::Rect drawn = item.resolved;
				Vector2 uvBase = { 0.0f, 0.0f }, uvSize = { 1.0f, 1.0f };
				if (image->fill.amount < 1.0f) {
					UILayout::ApplyFill(item.resolved, image->fill.amount, image->fill.method, image->fill.origin, drawn, uvBase, uvSize);
				}
				const Vector2 min = { origin.x + drawn.min.x * scale, origin.y + drawn.min.y * scale };
				const Vector2 drawnSize = { drawn.size.x * scale, drawn.size.y * scale };
				uint32_t width = 0, height = 0;
				if (image->HasSlice() && TextureManager::GetInstance()->GetTextureSize(item.proxy->textureHandle, width, height)) {
					DrawSliced(sprite, item.proxy->textureHandle, min, drawnSize, image->slice,
						{ static_cast<float>(width), static_cast<float>(height) }, scale, color);
				} else {
					DrawPiece(sprite, item.proxy->textureHandle, min, drawnSize, uvBase, uvSize, color);
				}
			}
			if (const LabelComponent* label = item.entity->Get<LabelComponent>(); label && item.proxy->text) {
				// フォントはこの倍率での字の大きさのもの（UI パネルで拡大しても、にじまない）
				Font* font = GetFont(label->font, label->weight, label->fontSize * scale);
				if (!font) { continue; }
				Text& text = *item.proxy->text;
				text.SetFont(font);
				text.SetText(label->text);
				// 伸びている向きは、四角の中で寄せる（左・真ん中・右 / 上・真ん中・下）。伸びていない向きは pivot の点に合わせる
				Vector2 position = pivotPoint;
				Vector2 anchor = rect.pivot;
				if (rect.anchorMin.x != rect.anchorMax.x) {
					anchor.x = AlignFraction(label->align);
					position.x = origin.x + item.resolved.min.x * scale + anchor.x * size.x;
				}
				if (rect.anchorMin.y != rect.anchorMax.y) {
					anchor.y = AlignFraction(label->verticalAlign);
					position.y = origin.y + item.resolved.min.y * scale + anchor.y * size.y;
				}
				text.SetPosition(position);
				text.SetAnchor(anchor);
				text.SetColor(label->color);
				text.SetAlign(ToAlign(label->align));
				text.SetShadow({ label->shadow.x * scale, label->shadow.y * scale }, label->shadowColor);
				text.Update();
				text.Draw();
			}
		}
		Sprite::PostDraw();
	}
}
