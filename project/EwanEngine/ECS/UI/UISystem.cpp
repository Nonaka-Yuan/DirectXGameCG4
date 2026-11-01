#include "UISystem.h"
#include "UIComponents.h"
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

		for (auto it = proxies_.begin(); it != proxies_.end();) {
			if (alive.contains(it->first)) { ++it; continue; }
			dx->DeferDelete(std::move(it->second));
			it = proxies_.erase(it);
		}
	}

	void UISystem::DrawUI(World& world) {
		DirectXCommon* dx = DirectXCommon::GetInstance();
		const float width = static_cast<float>(dx->GetWidth());
		const float height = static_cast<float>(dx->GetHeight());
		const float scale = CurrentScale();

		struct Item {
			int order;
			size_t sequence;
			Entity* entity;
			const UIRectComponent* rect;
			Proxy* proxy;
		};
		std::vector<Item> items;
		world.ForEach<UIRectComponent>([&](Entity& entity, UIRectComponent& rect) {
			if (!rect.visible) { return; }
			auto it = proxies_.find(entity.GetId());
			if (it == proxies_.end()) { return; }
			items.push_back({ rect.order, items.size(), &entity, &rect, it->second.get() });
		});
		if (items.empty()) { return; }
		std::stable_sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.order < b.order; });

		Sprite::PreDraw();
		for (const Item& item : items) {
			const UIRectComponent& rect = *item.rect;
			// 起点（画面の anchor の点）からずらした点が、自分の pivot の点になる
			const Vector2 pivotPoint = {
				rect.anchor.x * width + rect.position.x * scale,
				rect.anchor.y * height + rect.position.y * scale,
			};
			const Vector2 size = { rect.size.x * scale, rect.size.y * scale };

			if (const ImageComponent* image = item.entity->Get<ImageComponent>(); image && item.proxy->image) {
				// Sprite の基準点（既定は真ん中）を pivot にして、pivot の点に置く
				Sprite& sprite = *item.proxy->image;
				sprite.SetAnchorPoint(rect.pivot);
				sprite.SetPosition(pivotPoint);
				sprite.SetSize(size);
				sprite.SetColor(image->color);
				sprite.Update();
				sprite.Draw(item.proxy->textureHandle);
			}
			if (const LabelComponent* label = item.entity->Get<LabelComponent>(); label && item.proxy->text && item.proxy->font) {
				Text& text = *item.proxy->text;
				text.SetFont(item.proxy->font);
				text.SetText(label->text);
				text.SetPosition(pivotPoint);
				text.SetAnchor(rect.pivot);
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
