#include "UISystem.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <unordered_set>

#include "externals/nlohmann/json.hpp"

#include "UIComponents.h"
#include "UILayout.h"
#include "UIEvents.h"
#include "UIStates.h"
#include "UIMotion.h"
#include "ECS/GameClock.h"
#include "ECS/EditorView.h"
#include "ECS/Input/InputMap.h"
#include "ECS/Input/InputMapLibrary.h"
#include "Framework/Application.h"
#include "Framework/LaunchOptions.h"
#include "Input/Input.h"
#include "ECS/World.h"
#include "2D/Font.h"
#include "2D/Sprite.h"
#include "2D/Text.h"
#include "Base/AssetPath.h"
#include "Base/GraphicsDevice.h"
#include "Base/Logger.h"
#include "Graphics/TextureManager.h"

using MyMath::Vector2;
using MyMath::Vector4;

namespace EwanEngine {

	namespace {

		//=============================================================================
		// 内部の道具（パス・描く道具）
		//=============================================================================


		constexpr std::string_view kEnginePrefix = "engine:";

		// ===== 絵の名前をパスに =====
		/// <summary>"engine:white1x1.png" → エンジンの resources のパス。それ以外はそのまま（ゲームのフォルダから）</summary>
		std::string ResolveTexture(const std::string& name) {
			if (name.starts_with(kEnginePrefix)) { return EngineAsset("resources/" + name.substr(kEnginePrefix.size())); }
			return name;
		}

		// ===== ファイルがあるか =====
		bool FileExists(const std::string& utf8Path) {
			// パスは UTF-8（日本語のフォルダでも読めるように、char8_t として渡す）
			const std::u8string u8(utf8Path.begin(), utf8Path.end());
			std::error_code ec;
			return std::filesystem::exists(std::filesystem::path(u8), ec);
		}

		// ===== フォントの名前をパスに =====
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

		// ===== 寄せ方の名前を割合に =====
		/// <summary>寄せ方の名前 → 0（左・上）/ 0.5（真ん中）/ 1（右・下）</summary>
		float AlignFraction(const std::string& align) {
			if (align == "center" || align == "middle") { return 0.5f; }
			if (align == "right" || align == "bottom") { return 1.0f; }
			return 0.0f;
		}

		// ===== 色を掛ける =====
		Vector4 Multiply(const Vector4& a, const Vector4& b) { return { a.x * b.x, a.y * b.y, a.z * b.z, a.w * b.w }; }

		// ===== 絵の一部を四角に描く =====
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

		// ===== 9 スライスで描く =====
		/// <summary>
		/// 9 スライス:絵の端（画素）を同じ大きさのまま角に置き、辺と真ん中だけ伸ばす。四角が端より小さければ、端を同じ割合で縮める
		/// </summary>
		void DrawSliced(Sprite& sprite, uint32_t texture, const Vector2& min, const Vector2& size, const Vector4& slicePixels,
			const Vector2& textureSize, const Vector2& scale, const Vector4& color) {
			// 画面の上の端の太さ（基準の画素 = 絵の画素として、画面の倍率と UIRect の拡大を掛ける）
			float left = slicePixels.x * scale.x, right = slicePixels.y * scale.x, top = slicePixels.z * scale.y, bottom = slicePixels.w * scale.y;
			if (left + right > size.x && left + right > 0.0f) { const float k = size.x / (left + right); left *= k; right *= k; }
			if (top + bottom > size.y && top + bottom > 0.0f) { const float k = size.y / (top + bottom); top *= k; bottom *= k; }
			// 4 本の線（外・端の内側・端の内側・外）で 3×3 の 9 枚に分ける。xs / ys は画面、us / vs は絵の割合
			const std::array<float, 4> xs = { min.x, min.x + left, min.x + size.x - right, min.x + size.x };
			const std::array<float, 4> ys = { min.y, min.y + top, min.y + size.y - bottom, min.y + size.y };
			const std::array<float, 4> us = { 0.0f, slicePixels.x / textureSize.x, 1.0f - slicePixels.y / textureSize.x, 1.0f };
			const std::array<float, 4> vs = { 0.0f, slicePixels.z / textureSize.y, 1.0f - slicePixels.w / textureSize.y, 1.0f };
			for (int row = 0; row < 3; ++row) {
				for (int column = 0; column < 3; ++column) {
					DrawPiece(sprite, texture,
						{ xs[column], ys[row] }, { xs[column + 1] - xs[column], ys[row + 1] - ys[row] },
						{ us[column], vs[row] }, { us[column + 1] - us[column], vs[row + 1] - vs[row] }, color);
				}
			}
		}

		// ===== 寄せ方の名前を Text の寄せ方に =====
		Text::Align ToAlign(const std::string& align) {
			if (align == "center") { return Text::Align::kCenter; }
			if (align == "right") { return Text::Align::kRight; }
			return Text::Align::kLeft;
		}
	}

	//=============================================================================
	// 描画用の分身・作る・壊す
	//=============================================================================


	/// <summary>エンティティ1つぶんの描画用の分身。描画側の持ち物</summary>
	struct UISystem::Proxy {
		std::unique_ptr<Sprite> image;
		/// <summary>image を作ったときの絵（変わったら作り直す。Sprite は絵の大きさを作ったときに覚えるため）</summary>
		std::string imageTexture;
		uint32_t textureHandle = 0;
		std::unique_ptr<Text> text;
		Font* font = nullptr;
	};

	// ===== 作る =====
	UISystem::UISystem() {
		// 窓口の指と、選んでいるボタンは、シーンをまたいで残さない
		remotePointer = {};
		focus = kInvalidEntity;
	}

	// ===== 壊す（分身とフォントは GPU が使い終わってから捨てる） =====
	UISystem::~UISystem() {
		// 前のフレームはまだ GPU が描いているかもしれない。分身とフォントは GPU が使い終わってから捨てる
		GraphicsDevice* dx = GraphicsDevice::GetInstance();
		for (auto& [id, proxy] : proxies_) { dx->DeferDelete(std::move(proxy)); }
		for (auto& [key, font] : fonts_) { dx->DeferDelete(std::move(font)); }
		// 読まれなかったボタンの控えを、次の World に持ち越さない
		if (world_) { UIEvents::Clear(*world_); }
	}

	//=============================================================================
	// 倍率・報告・フォント
	//=============================================================================


	// ===== 今の画面の倍率 =====
	float UISystem::CurrentScale() const {
		const float height = static_cast<float>(GraphicsDevice::GetInstance()->GetHeight());
		return height > 0.0f ? height / kReferenceHeight : 1.0f;
	}

	// ===== 同じ問題は1回だけ報告する =====
	void UISystem::ReportOnce(const std::string& key, const std::string& message) {
		// insert の second は「新しく入ったか」（前に入っていたら false で、報告しない）
		if (reported_.insert(key).second) { ReportProblem(message); }
	}

	// ===== 字の大きさごとのフォントを引く（初めてなら作る） =====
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

	//=============================================================================
	// 更新
	//=============================================================================


	// ===== ボタン・状態・動きを進めて分身を用意する =====
	void UISystem::Update(World& world) {
		// --- ボタンの控えを空にする ---
		GraphicsDevice* dx = GraphicsDevice::GetInstance();
		// 前の更新で押されたボタンの控えは、Behaviours が読み終わっている（UI は Behaviours より後に回る）
		UIEvents::Clear(world);
		world_ = &world;
		const float scale = CurrentScale();
		std::unordered_set<EntityId> alive;

		// --- ボタン → 状態 → 動き ---
		// ボタン（当たりは保存してある値の四角）→ 状態ごとの見た目（ボタンの状態を見るので後）。絵の作り直しは見た目の絵で決めるので、その後
		const float rootWidth = UILayout::RootWidthForScreen();
		const std::vector<UILayout::Node> nodes = UILayout::Resolve(world, rootWidth);
		UpdateButtons(world, nodes, rootWidth);
		// 本当の時間（スロー・ヒットストップ・一時停止に従わない。一時停止のメニューも動くように）
		UIStates::Update(world, kFixedDeltaTime);
		// 動き（決まった時に流す・進める）→ 保存してある値に状態と動きを重ねる
		UIMotions::Update(world, kFixedDeltaTime);
		UIMotions::Compose(world);

		// --- 描画用の分身を作る・作り直す ---
		world.ForEach<UIRectComponent>([&](Entity& entity, UIRectComponent&) {
			ImageComponent* image = entity.Get<ImageComponent>();
			LabelComponent* label = entity.Get<LabelComponent>();
			if (!image && !label) { return; }
			alive.insert(entity.GetId());
			std::unique_ptr<Proxy>& proxy = proxies_[entity.GetId()];
			if (!proxy) { proxy = std::make_unique<Proxy>(); }

			// 絵: 変わったら作り直す（古いものは GPU が使い終わってから捨てる）。状態で絵を替えていれば、その絵
			const UIShown* shown = UIStates::ShownOf(entity);
			const std::string texture = image ? (shown ? shown->texture : image->texture) : proxy->imageTexture;
			if (image && (!proxy->image || proxy->imageTexture != texture)) {
				dx->DeferDelete(std::move(proxy->image));
				proxy->imageTexture = texture;
				const std::string path = ResolveTexture(texture);
				if (FileExists(path)) {
					proxy->textureHandle = TextureManager::GetInstance()->Load(path);
					proxy->image = Sprite::Create(proxy->textureHandle, { 0.0f, 0.0f });
				} else {
					ReportOnce("texture:" + texture, "[UI] texture not found: " + texture + " (entity " + entity.GetName() + ")");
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
				proxy->font = GetFont(label->font, label->weight, (shown ? shown->fontSize : label->fontSize) * scale);
			} else if (proxy->text) {
				dx->DeferDelete(std::move(proxy->text));
				proxy->font = nullptr;
			}
		});

		// --- 親の名前が見つからない UI は、画面を親として描く（1回だけ知らせる）。知らない塗りの向きも ---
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

		// --- 消えた物の分身を捨てる ---
		for (auto it = proxies_.begin(); it != proxies_.end();) {
			if (alive.contains(it->first)) { ++it; continue; }
			dx->DeferDelete(std::move(it->second));
			it = proxies_.erase(it);
		}
	}

	// ===== ボタンの状態を決める =====
	void UISystem::UpdateButtons(World& world, const std::vector<UILayout::Node>& nodes, float rootWidth) {
		// --- マウスを読むか ---
		// 押せるのは再生中の Game ビューだけ（止めている間・Debug ビューのマウスはエディタの物）
		const bool remote = remotePointer.active && world.IsSimulating();
		// 台本（-test）の間は OS のマウスを読まない（台本の窓の上にあるユーザーのマウスで、結果が変わらないように。指は ui.hover / ui.press）
		const bool live = !remote && world.IsSimulating() && !EditorView::IsDebug() && GetLaunchOptions().test.empty();
		float u = 0.0f, v = 0.0f;
		const bool hasCursor = live && GetGameViewCursor(u, v);
		const Vector2 point = { u * rootWidth, v * UILayout::kReferenceHeight };

		// --- カーソルの下の、いちばん手前の物（描く順の後ろから）。絵かボタンのある物が上にあれば、その下のボタンには届かない ---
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

		// --- 押す・離す（マウスか窓口の指） ---
		Input* input = Input::GetInstance();
		bool down = live && input->PushMouseButton(0);
		bool pressedNow = live && input->TriggerMouseButton(0);
		bool releasedNow = live && input->ReleaseMouseButton(0);
		if (remote) {
			// 窓口の指: その物の上に乗っている（見えていなければ乗らない）
			for (const UILayout::Node& node : nodes) {
				if (node.entity->GetId() == remotePointer.entity && node.visible) { top = node.entity; }
			}
			down = remotePointer.down;
			pressedNow = down && !remoteWasDown_;
			releasedNow = !down && remoteWasDown_;
		}
		remoteWasDown_ = remote && remotePointer.down;
		// パッド・キーで選ぶ（マウスで押したら、選んでいる物はやめる）
		UpdateFocus(world, nodes, rootWidth, pressedNow && !remote);

		// --- ボタンごとの状態と、押したことの控え ---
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
			// 押している > 選んでいる（パッド・キー）> 乗っている（Unity と同じ順）
			const bool focused = entity.GetId() == focus;
			if (hovered && rt.pressing) { rt.state = ButtonComponent::State::Pressed; }
			else if (focused && submitHeld_) { rt.state = ButtonComponent::State::Pressed; }
			else if (focused) { rt.state = ButtonComponent::State::Selected; }
			else if (hovered) { rt.state = ButtonComponent::State::Hover; }
			else { rt.state = ButtonComponent::State::Normal; }
		});
	}

	//=============================================================================
	// パッド・キーで選ぶ
	//=============================================================================


	namespace {
		// ===== 選べるボタンか =====
		/// <summary>選べるボタン（見えていて押せる）か</summary>
		bool Focusable(const UILayout::Node& node) {
			const ButtonComponent* button = node.entity->Get<ButtonComponent>();
			return node.visible && button && button->interactable;
		}

		// ===== 四角の真ん中 =====
		MyMath::Vector2 Center(const UILayout::Rect& r) { return { r.min.x + r.size.x * 0.5f, r.min.y + r.size.y * 0.5f }; }

		// ===== エンジンの既定の割り当て =====
		/// <summary>ゲームに ui.json が無い・操作が書いていないときの割り当て（矢印・十字キーで選ぶ、Enter・A で決める）</summary>
		const InputMap& DefaultUIInputMap() {
			static const std::shared_ptr<InputMap> map = InputMap::Parse(nlohmann::ordered_json::parse(R"({ "actions": {
				"Navigate": { "type": "axis2", "bindings": [
					{ "up": "Key.Up", "down": "Key.Down", "left": "Key.Left", "right": "Key.Right" },
					{ "up": "Pad.DPadUp", "down": "Pad.DPadDown", "left": "Pad.DPadLeft", "right": "Pad.DPadRight" } ] },
				"Submit": { "type": "button", "bindings": [ "Key.Enter", "Pad.A" ] }
			} })"), "(engine default UI input map)");
			return *map;
		}

		// ===== 表の中の操作 =====
		/// <summary>無ければ nullptr</summary>
		const InputActionDef* FindAction(const InputMap* map, const char* name) {
			if (!map) { return nullptr; }
			const int index = map->FindIndex(name);
			return index < 0 ? nullptr : &map->GetActions()[index];
		}

		// ===== Navigate を上下左右の1つに =====
		/// <summary>
		/// 2軸の値（上が +Y）→ 画面の向き（下が +Y）の上下左右の1つか 0。深く倒した軸の方にする。
		/// 前と同じ向きは浅く戻しても（kKeep まで）保つ（スティックが閾値の辺りで震えても、何度も動かないように）
		/// </summary>
		MyMath::Vector2 QuantizeNavigate(const MyMath::Vector2& axis, const MyMath::Vector2& previous) {
			constexpr float kEnter = 0.5f; // ここまで倒したら入れたことにする
			constexpr float kKeep = 0.3f;  // 入れた向きは、ここまで戻すまで保つ
			const MyMath::Vector2 screen = { axis.x, -axis.y };
			if (screen.x * previous.x + screen.y * previous.y > kKeep) { return previous; }
			const float ax = std::abs(screen.x);
			const float ay = std::abs(screen.y);
			if ((std::max)(ax, ay) < kEnter) { return { 0.0f, 0.0f }; }
			if (ax >= ay) { return { screen.x > 0.0f ? 1.0f : -1.0f, 0.0f }; }
			return { 0.0f, screen.y > 0.0f ? 1.0f : -1.0f };
		}
	}

	// ===== 選ぶ物を決める =====
	bool UISystem::SetFocus(World& world, EntityId id) {
		for (const UILayout::Node& node : UILayout::Resolve(world, UILayout::RootWidthForScreen())) {
			if (node.entity->GetId() == id && Focusable(node)) {
				focus = id;
				return true;
			}
		}
		return false;
	}

	// ===== 向きの先の次のボタン =====
	EntityId UISystem::NextFocus(World& world, EntityId from, const Vector2& dir, float rootWidth) {
		// --- 今選んでいる物（無ければ selectFirst の物） ---
		const std::vector<UILayout::Node> nodes = UILayout::Resolve(world, rootWidth);
		const UILayout::Node* current = nullptr;
		for (const UILayout::Node& node : nodes) {
			if (node.entity->GetId() == from && Focusable(node)) { current = &node; }
		}
		if (!current) {
			// 何も選んでいない: selectFirst の物（無ければ選ばない。ゲームの操作と同じキーを割り当てても取り合わないように、決めた物だけ）
			for (const UILayout::Node& node : nodes) {
				if (Focusable(node) && node.entity->Get<ButtonComponent>()->selectFirst) { return node.entity->GetId(); }
			}
			return kInvalidEntity;
		}
		// --- 向きの先にある物のうち、向きに沿った距離 + 横のずれ × 2 がいちばん小さい物（真っすぐ先を選びやすく） ---
		// along は向きへの内積（先へどれだけ）、across は向きとの外積の大きさ（横にどれだけずれているか）
		const Vector2 origin = Center(current->resolved);
		EntityId best = kInvalidEntity;
		float bestScore = 1.0e30f;
		for (const UILayout::Node& node : nodes) {
			if (&node == current || !Focusable(node)) { continue; }
			const Vector2 c = Center(node.resolved);
			const Vector2 d = { c.x - origin.x, c.y - origin.y };
			const float along = d.x * dir.x + d.y * dir.y;
			if (along <= 1.0f) { continue; }
			const float across = std::abs(d.x * dir.y - d.y * dir.x);
			const float score = along + across * 2.0f;
			if (score < bestScore) { bestScore = score; best = node.entity->GetId(); }
		}
		return best;
	}

	// ===== パッド・キーで選ぶ・押す =====
	void UISystem::UpdateFocus(World& world, const std::vector<UILayout::Node>& nodes, float rootWidth, bool mouseClicked) {
		// --- 選んでいる物が消えた・隠れた・押せなくなったら、選ぶのをやめる ---
		if (focus != kInvalidEntity) {
			bool alive = false;
			for (const UILayout::Node& node : nodes) {
				if (node.entity->GetId() == focus && Focusable(node)) { alive = true; }
			}
			if (!alive) { focus = kInvalidEntity; }
		}
		if (mouseClicked) { focus = kInvalidEntity; }

		// --- 選ぶのは再生中だけ ---
		if (!world.IsSimulating()) {
			submitHeld_ = false;
			inputPrimed_ = false;
			firstShown_.clear(); // 再生を始めたら、見えている selectFirst の物は「新しく見えた」ことにする
			return;
		}

		// --- selectFirst のボタンが新しく選べるようになったら選ぶ（Unity の First Selected） ---
		// 出た時点で選ばれていれば、見た目が selected になり、選ぶ操作を入れなくてもすぐ決定で押せる。
		// 台本の間も同じ（窓口の ui.nav で確かめる挙動と、遊ぶときの挙動を揃える）
		std::unordered_set<EntityId> shownNow;
		for (const UILayout::Node& node : nodes) {
			if (!Focusable(node) || !node.entity->Get<ButtonComponent>()->selectFirst) { continue; }
			const EntityId id = node.entity->GetId();
			shownNow.insert(id);
			if (focus == kInvalidEntity && !firstShown_.contains(id)) { focus = id; }
		}
		firstShown_ = std::move(shownNow);

		// --- キーとパッドを読むか ---
		// Debug ビューで右ボタンで飛んでいる間はエディタの物。台本（-test）の間も読まない（窓口の ui.nav で動かす）
		if ((EditorView::IsDebug() && EditorView::IsEditorUsingKeys()) || !GetLaunchOptions().test.empty()) {
			submitHeld_ = false;
			inputPrimed_ = false;
			return;
		}

		// --- 割り当ての表（ゲームの ui.json。無い操作はエンジンの既定） ---
		// ファイルが無いときに InputMapLibrary へ頼むと「見つからない」が問題になるので、先に有るかを見る
		std::shared_ptr<InputMap> gameMap;
		if (std::filesystem::exists(kInputMapPath)) { gameMap = InputMapLibrary::Get(kInputMapPath); }
		auto action = [&](const char* name) {
			if (const InputActionDef* def = FindAction(gameMap.get(), name)) { return def; }
			if (gameMap) { ReportOnce(std::string("uimap:") + name, std::string("[UI] ") + kInputMapPath + " has no action \"" + name + "\" (using the engine default)"); }
			return FindAction(&DefaultUIInputMap(), name);
		};
		const InputActionDef* navigate = action("Navigate");
		const InputActionDef* submit = action("Submit");
		if (!navigate || !submit) { return; } // 既定の表は必ず読めるので、ここへは来ない

		// --- 読む（キー・パッド。マウスのボタンは UpdateButtons が見ているので、ここでは生の値） ---
		Vector2 axis = { 0.0f, 0.0f };
		for (const InputBinding& binding : navigate->bindings) {
			const Vector2 v = ReadAxis2(binding, 0);
			axis = { axis.x + v.x, axis.y + v.y };
		}
		const Vector2 nav = QuantizeNavigate(axis, navPrev_);
		bool submitDown = false;
		for (const InputBinding& binding : submit->bindings) { submitDown = submitDown || ReadButton(binding, 0); }

		// 入れた瞬間・押した瞬間（読み始めの更新は覚えるだけ）
		const bool primed = inputPrimed_;
		const bool navTriggered = primed && (nav.x != 0.0f || nav.y != 0.0f) && (nav.x != navPrev_.x || nav.y != navPrev_.y);
		const bool submitTriggered = primed && submitDown && !submitPrev_;
		navPrev_ = nav;
		submitPrev_ = submitDown;
		inputPrimed_ = true;

		// --- Navigate で隣のボタンへ ---
		if (navTriggered) {
			if (const EntityId next = NextFocus(world, focus, nav, rootWidth); next != kInvalidEntity) {
				focus = next;
				submitHeld_ = false;
			}
		}

		// --- 決定: 押している間は pressed、離したら押したことにする（選んでいる物があるときだけ） ---
		if (focus == kInvalidEntity) {
			submitHeld_ = false;
			return;
		}
		if (submitDown) {
			if (submitTriggered) { submitHeld_ = true; }
		} else if (submitHeld_) {
			submitHeld_ = false;
			if (Entity* entity = world.Find(focus)) {
				if (const ButtonComponent* button = entity->Get<ButtonComponent>()) { UIEvents::Click(world, *entity, button->action); }
			}
		}
	}

	//=============================================================================
	// 描画
	//=============================================================================


	// ===== ゲームの絵に描く =====
	void UISystem::DrawUI(World& world) {
		if (hideOnScreen) { return; }
		// ゲームの絵: 左上から、画面の高さ / 1080 の倍率で、今の画面の縦横比の根の幅
		DrawTo(world, { { 0.0f, 0.0f }, CurrentScale(), UILayout::RootWidthForScreen() });
	}

	// ===== 決めた倍率と位置で描く（ゲームの絵と UI パネルが同じ関数） =====
	void UISystem::DrawTo(World& world, const DrawView& view) {
		// --- 四角を解いて、描く物を集める ---
		const float scale = view.scale;
		const Vector2 origin = view.origin;
		// 親から子へ四角を解く（並びがそのまま描く順。子は親の上）
		// 見た目の値（状態を重ねた値）で解く
		const std::vector<UILayout::Node> nodes = UILayout::Resolve(world, view.rootWidth, true);

		struct Item {
			Entity* entity;
			const UIRectComponent* rect;
			UILayout::Rect resolved;
			Proxy* proxy;
			Vector2 pivot;
			/// <summary>UIRect の拡大（親から掛け合わせた物）</summary>
			Vector2 nodeScale;
			float opacity;
		};
		std::vector<Item> items;
		for (const UILayout::Node& node : nodes) {
			if (!node.visible) { continue; }
			auto it = proxies_.find(node.entity->GetId());
			if (it == proxies_.end()) { continue; }
			if (node.opacity <= 0.0f) { continue; }
			items.push_back({ node.entity, node.rect, node.resolved, it->second.get(), node.pivot, node.scale, node.opacity });
		}
		if (items.empty()) { return; }

		// --- 1つずつ絵と文字を描く ---
		Sprite::PreDraw();
		for (const Item& item : items) {
			const UIRectComponent& rect = *item.rect;
			const UIShown* shown = UIStates::ShownOf(*item.entity);
			// 解いた四角（基準の画素）を画面の画素へ。pivot の点に、絵と文字の pivot を合わせて置く
			const Vector2 size = { item.resolved.size.x * scale, item.resolved.size.y * scale };
			const Vector2 pivotPoint = {
				origin.x + item.resolved.min.x * scale + item.pivot.x * size.x,
				origin.y + item.resolved.min.y * scale + item.pivot.y * size.y,
			};
			// 不透明度（親から掛け合わせた物）を色の a に掛ける
			auto fade = [&](Vector4 c) { c.w *= item.opacity; return c; };

			if (const ImageComponent* image = item.entity->Get<ImageComponent>(); image && item.proxy->image) {
				Sprite& sprite = *item.proxy->image;
				// ボタンなら、今の状態の色を掛ける（Unity の Color Tint）。UIStates があれば掛けない（状態の見た目はそちらで書く）
				Vector4 color = shown ? shown->imageColor : image->color;
				if (const ButtonComponent* button = item.entity->Get<ButtonComponent>(); button && !shown) { color = Multiply(color, button->CurrentColor()); }
				color = fade(color);
				const float fillAmount = shown ? shown->fillAmount : image->fill.amount;
				// 塗り: 四角を縮め、絵は潰さずに切る（9 スライスなら、縮んだ四角を 9 スライスで描く）
				UILayout::Rect drawn = item.resolved;
				Vector2 uvBase = { 0.0f, 0.0f }, uvSize = { 1.0f, 1.0f };
				if (fillAmount < 1.0f) {
					UILayout::ApplyFill(item.resolved, fillAmount, image->fill.method, image->fill.origin, drawn, uvBase, uvSize);
				}
				const Vector2 min = { origin.x + drawn.min.x * scale, origin.y + drawn.min.y * scale };
				const Vector2 drawnSize = { drawn.size.x * scale, drawn.size.y * scale };
				uint32_t width = 0, height = 0;
				if (image->HasSlice() && TextureManager::GetInstance()->GetTextureSize(item.proxy->textureHandle, width, height)) {
					DrawSliced(sprite, item.proxy->textureHandle, min, drawnSize, image->slice,
						{ static_cast<float>(width), static_cast<float>(height) }, { scale * (std::abs)(item.nodeScale.x), scale * (std::abs)(item.nodeScale.y) }, color);
				} else {
					DrawPiece(sprite, item.proxy->textureHandle, min, drawnSize, uvBase, uvSize, color);
				}
			}
			if (const LabelComponent* label = item.entity->Get<LabelComponent>(); label && item.proxy->text) {
				// フォントはこの倍率での字の大きさのもの（UI パネルで拡大しても、UIRect の拡大でも、にじまない）
				const float textScale = scale * (std::abs)(item.nodeScale.y);
				Font* font = GetFont(label->font, label->weight, (shown ? shown->fontSize : label->fontSize) * textScale);
				if (!font) { continue; }
				Text& text = *item.proxy->text;
				text.SetFont(font);
				text.SetText(shown ? shown->text : label->text);
				// 伸びている向きは、四角の中で寄せる（左・真ん中・右 / 上・真ん中・下）。伸びていない向きは pivot の点に合わせる
				Vector2 position = pivotPoint;
				Vector2 anchor = item.pivot;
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
				text.SetColor(fade(shown ? shown->labelColor : label->color));
				text.SetAlign(ToAlign(label->align));
				text.SetShadow({ label->shadow.x * textScale, label->shadow.y * textScale }, fade(shown ? shown->shadowColor : label->shadowColor));
				text.Update();
				text.Draw();
			}
		}
		Sprite::PostDraw();
	}
}
