#include "UIStates.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

#include "UIComponents.h"
#include "ECS/EditorLabels.h"
#include "ECS/InspectContext.h"
#include "ECS/World.h"
#include "Base/Logger.h"

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

using nlohmann::json;
using MyMath::Vector2;
using MyMath::Vector4;

namespace EwanEngine {

	namespace {

		//=============================================================================
		// 内部の道具
		//=============================================================================


		// ===== n 個の数の配列か =====
		bool IsNumberArray(const json& v, size_t n) {
			if (!v.is_array() || v.size() != n) { return false; }
			for (const json& e : v) { if (!e.is_number()) { return false; } }
			return true;
		}

		// ===== JSON の配列を2つの数に =====
		Vector2 ToVector2(const json& v) { return { v[0].get<float>(), v[1].get<float>() }; }

		// ===== JSON の配列を4つの数に =====
		Vector4 ToVector4(const json& v) { return { v[0].get<float>(), v[1].get<float>(), v[2].get<float>(), v[3].get<float>() }; }

		// ===== 2つの数を JSON の配列に =====
		json FromVector2(const Vector2& v) { return json::array({ v.x, v.y }); }

		// ===== 4つの数を JSON の配列に =====
		json FromVector4(const Vector4& v) { return json::array({ v.x, v.y, v.z, v.w }); }

		// ===== 数を混ぜる =====
		float Mix(float a, float b, float t) { return a + (b - a) * t; }

		// ===== 2つの数を混ぜる =====
		Vector2 Mix(const Vector2& a, const Vector2& b, float t) { return { Mix(a.x, b.x, t), Mix(a.y, b.y, t) }; }

		// ===== 4つの数を混ぜる =====
		Vector4 Mix(const Vector4& a, const Vector4& b, float t) { return { Mix(a.x, b.x, t), Mix(a.y, b.y, t), Mix(a.z, b.z, t), Mix(a.w, b.w, t) }; }

		// ===== UI の親 =====
		/// <summary>UIRect の親（名前で指す）。無ければ nullptr</summary>
		const Entity* ParentOf(World& world, const Entity& entity) {
			const UIRectComponent* rect = entity.Get<UIRectComponent>();
			if (!rect || rect->parent.empty()) { return nullptr; }
			const Entity* parent = world.FindByName(rect->parent);
			return parent == &entity ? nullptr : parent;
		}

		// ===== ボタンの状態の名前 =====
		const char* ButtonStateName(ButtonComponent::State state) {
			switch (state) {
			case ButtonComponent::State::Hover: return "hover";
			case ButtonComponent::State::Pressed: return "pressed";
			case ButtonComponent::State::Disabled: return "disabled";
			case ButtonComponent::State::Selected: return "selected";
			default: return "normal";
			}
		}

		/// <summary>辿る深さの上限（親が輪になっていても止まる）</summary>
		constexpr int kMaxDepth = 64;
	}

	//=============================================================================
	// 見た目の値（UIShown）
	//=============================================================================


	// ===== 保存してある値を集める =====
	UIShown UIShown::FromAuthored(const Entity& entity) {
		UIShown s;
		if (const UIRectComponent* rect = entity.Get<UIRectComponent>()) {
			s.position = rect->position;
			s.size = rect->size;
			s.pivot = rect->pivot;
			s.scale = rect->scale;
			s.opacity = rect->opacity;
			s.visible = rect->visible;
		}
		if (const ImageComponent* image = entity.Get<ImageComponent>()) {
			s.imageColor = image->color;
			s.fillAmount = image->fill.amount;
			s.texture = image->texture;
		}
		if (const LabelComponent* label = entity.Get<LabelComponent>()) {
			s.labelColor = label->color;
			s.shadowColor = label->shadowColor;
			s.fontSize = label->fontSize;
			s.text = label->text;
		}
		return s;
	}

	//=============================================================================
	// チャンネル（UIChannel）
	//=============================================================================


	namespace UIChannel {
		// ===== 全部のチャンネルの表 =====
		const std::vector<Info>& All() {
			static const std::vector<Info> kAll = {
				{ Id::Position, "UIRect.position", "UIRect", Kind::Vector2, true, "位置" },
				{ Id::Size, "UIRect.size", "UIRect", Kind::Vector2, true, "大きさ" },
				{ Id::Pivot, "UIRect.pivot", "UIRect", Kind::Vector2, true, "基準点" },
				{ Id::Scale, "UIRect.scale", "UIRect", Kind::Vector2, true, "拡大" },
				{ Id::Opacity, "UIRect.opacity", "UIRect", Kind::Float, true, "不透明度" },
				{ Id::Visible, "UIRect.visible", "UIRect", Kind::Bool, false, "表示" },
				{ Id::ImageColor, "Image.color", "Image", Kind::Color, true, "絵の色" },
				{ Id::FillAmount, "Image.fill.amount", "Image", Kind::Float, true, "塗りの割合" },
				{ Id::Texture, "Image.texture", "Image", Kind::String, false, "絵" },
				{ Id::LabelColor, "Label.color", "Label", Kind::Color, true, "文字の色" },
				{ Id::ShadowColor, "Label.shadowColor", "Label", Kind::Color, true, "影の色" },
				// 字の大きさは、つなぐと大きさごとにフォントができるので切り替えだけ（大きくするなら UIRect.scale で）
				{ Id::FontSize, "Label.fontSize", "Label", Kind::Float, false, "字の大きさ" },
				{ Id::Text, "Label.text", "Label", Kind::String, false, "文字" },
			};
			return kAll;
		}

		// ===== 名前で引く =====
		const Info* Find(const std::string& name) {
			for (const Info& info : All()) { if (name == info.name) { return &info; } }
			return nullptr;
		}

		// ===== 番号で引く（表は Id の順） =====
		const Info& Get(Id id) { return All()[static_cast<size_t>(id)]; }

		// ===== その物に使えるチャンネルか =====
		bool Applies(const Entity& entity, Id id) {
			const std::string component = Get(id).component;
			if (component == "UIRect") { return entity.Has<UIRectComponent>(); }
			if (component == "Image") { return entity.Has<ImageComponent>(); }
			return entity.Has<LabelComponent>();
		}

		// ===== JSON の値を見た目の値に入れる =====
		bool Apply(UIShown& s, Id id, const json& v) {
			switch (Get(id).kind) {
			case Kind::Float: if (!v.is_number()) { return false; } break;
			case Kind::Vector2: if (!IsNumberArray(v, 2)) { return false; } break;
			case Kind::Color: if (!IsNumberArray(v, 4)) { return false; } break;
			case Kind::Bool: if (!v.is_boolean()) { return false; } break;
			case Kind::String: if (!v.is_string()) { return false; } break;
			}
			switch (id) {
			case Id::Position: s.position = ToVector2(v); break;
			case Id::Size: s.size = ToVector2(v); break;
			case Id::Pivot: s.pivot = ToVector2(v); break;
			case Id::Scale: s.scale = ToVector2(v); break;
			case Id::Opacity: s.opacity = v.get<float>(); break;
			case Id::Visible: s.visible = v.get<bool>(); break;
			case Id::ImageColor: s.imageColor = ToVector4(v); break;
			case Id::FillAmount: s.fillAmount = v.get<float>(); break;
			case Id::Texture: s.texture = v.get<std::string>(); break;
			case Id::LabelColor: s.labelColor = ToVector4(v); break;
			case Id::ShadowColor: s.shadowColor = ToVector4(v); break;
			case Id::FontSize: s.fontSize = v.get<float>(); break;
			case Id::Text: s.text = v.get<std::string>(); break;
			}
			return true;
		}

		// ===== 見た目の値を JSON で読む =====
		json Read(const UIShown& s, Id id) {
			switch (id) {
			case Id::Position: return FromVector2(s.position);
			case Id::Size: return FromVector2(s.size);
			case Id::Pivot: return FromVector2(s.pivot);
			case Id::Scale: return FromVector2(s.scale);
			case Id::Opacity: return s.opacity;
			case Id::Visible: return s.visible;
			case Id::ImageColor: return FromVector4(s.imageColor);
			case Id::FillAmount: return s.fillAmount;
			case Id::Texture: return s.texture;
			case Id::LabelColor: return FromVector4(s.labelColor);
			case Id::ShadowColor: return FromVector4(s.shadowColor);
			case Id::FontSize: return s.fontSize;
			case Id::Text: return s.text;
			}
			return nullptr;
		}

		// ===== 見た目の値を部品へ書く =====
		void Store(Entity& entity, Id id, const UIShown& s) {
			if (UIRectComponent* rect = entity.Get<UIRectComponent>()) {
				switch (id) {
				case Id::Position: rect->position = s.position; return;
				case Id::Size: rect->size = s.size; return;
				case Id::Pivot: rect->pivot = s.pivot; return;
				case Id::Scale: rect->scale = s.scale; return;
				case Id::Opacity: rect->opacity = s.opacity; return;
				case Id::Visible: rect->visible = s.visible; return;
				default: break;
				}
			}
			if (ImageComponent* image = entity.Get<ImageComponent>()) {
				switch (id) {
				case Id::ImageColor: image->color = s.imageColor; return;
				case Id::FillAmount: image->fill.amount = s.fillAmount; return;
				case Id::Texture: image->texture = s.texture; return;
				default: break;
				}
			}
			if (LabelComponent* label = entity.Get<LabelComponent>()) {
				switch (id) {
				case Id::LabelColor: label->color = s.labelColor; return;
				case Id::ShadowColor: label->shadowColor = s.shadowColor; return;
				case Id::FontSize: label->fontSize = s.fontSize; return;
				case Id::Text: label->text = s.text; return;
				default: break;
				}
			}
		}

		// ===== 同じ値か（数は少しの差を許す） =====
		bool Same(const json& a, const json& b) {
			if (a.is_number() && b.is_number()) { return std::abs(a.get<double>() - b.get<double>()) <= 1e-3; }
			if (a.is_array() && b.is_array() && a.size() == b.size()) {
				for (size_t i = 0; i < a.size(); ++i) { if (!Same(a[i], b[i])) { return false; } }
				return true;
			}
			return a == b;
		}

		// ===== 見た目の値を混ぜる（混ぜられない値は行き先のまま） =====
		UIShown Lerp(const UIShown& a, const UIShown& b, float t) {
			UIShown s = b;
			s.position = Mix(a.position, b.position, t);
			s.size = Mix(a.size, b.size, t);
			s.pivot = Mix(a.pivot, b.pivot, t);
			s.scale = Mix(a.scale, b.scale, t);
			s.opacity = Mix(a.opacity, b.opacity, t);
			s.imageColor = Mix(a.imageColor, b.imageColor, t);
			s.fillAmount = Mix(a.fillAmount, b.fillAmount, t);
			s.labelColor = Mix(a.labelColor, b.labelColor, t);
			s.shadowColor = Mix(a.shadowColor, b.shadowColor, t);
			return s;
		}
	}

	//=============================================================================
	// 緩急（UIEase）
	//=============================================================================


	namespace UIEase {
		// ===== 緩急の名前の一覧 =====
		const std::vector<const char*>& Names() {
			static const std::vector<const char*> kNames = { "linear", "in", "out", "inOut", "outBack", "outElastic", "outBounce", "step" };
			return kNames;
		}

		// ===== 知っている名前か =====
		bool IsKnown(const std::string& name) {
			for (const char* n : Names()) { if (name == n) { return true; } }
			return false;
		}

		// ===== 0〜1 の割合に緩急を掛ける =====
		float Evaluate(const std::string& name, float t) {
			// 式はよく使われる easing の形（outBack・outElastic・outBounce の数はその決まった値）
			t = (std::clamp)(t, 0.0f, 1.0f);
			if (name == "in") { return t * t; }
			if (name == "out") { return 1.0f - (1.0f - t) * (1.0f - t); }
			if (name == "inOut") { return t < 0.5f ? 2.0f * t * t : 1.0f - 2.0f * (1.0f - t) * (1.0f - t); }
			if (name == "outBack") {
				// 少し行き過ぎて戻る
				constexpr float c1 = 1.70158f, c3 = c1 + 1.0f;
				const float u = t - 1.0f;
				return 1.0f + c3 * u * u * u + c1 * u * u;
			}
			if (name == "outElastic") {
				if (t <= 0.0f || t >= 1.0f) { return t; }
				constexpr float c4 = 2.0f * std::numbers::pi_v<float> / 3.0f;
				return std::pow(2.0f, -10.0f * t) * std::sin((t * 10.0f - 0.75f) * c4) + 1.0f;
			}
			if (name == "outBounce") {
				constexpr float n1 = 7.5625f, d1 = 2.75f;
				if (t < 1.0f / d1) { return n1 * t * t; }
				if (t < 2.0f / d1) { t -= 1.5f / d1; return n1 * t * t + 0.75f; }
				if (t < 2.5f / d1) { t -= 2.25f / d1; return n1 * t * t + 0.9375f; }
				t -= 2.625f / d1;
				return n1 * t * t + 0.984375f;
			}
			if (name == "step") { return t < 1.0f ? 0.0f : 1.0f; }
			return t;
		}
	}

	//=============================================================================
	// UIStates 部品
	//=============================================================================


	// ===== 組み込みの状態の名前 =====
	const std::vector<const char*>& UIStatesComponent::BuiltinStates() {
		static const std::vector<const char*> kStates = { "hover", "pressed", "selected", "disabled" };
		return kStates;
	}

	// ===== 状態の名前に使えないキーか =====
	bool UIStatesComponent::IsReservedKey(const std::string& key) {
		return key == "seconds" || key == "ease" || key == "state" || key == "normal";
	}

	// ===== JSON から読む =====
	void UIStatesComponent::Load(const json& j) {
		states.clear();
		runtime.problems.clear();
		runtime.reported = false;
		if (!j.is_object()) { return; }
		for (const auto& [key, value] : j.items()) {
			if (key == "seconds") {
				if (value.is_number()) { seconds = (std::max)(0.0f, value.get<float>()); } else { runtime.problems.push_back("\"seconds\" must be a number"); }
			} else if (key == "ease") {
				if (value.is_string() && UIEase::IsKnown(value.get<std::string>())) { ease = value.get<std::string>(); }
				else { runtime.problems.push_back("unknown ease " + value.dump()); }
			} else if (key == "state") {
				// C# の SetUIState（保存しない）。空なら Button などから決める
				if (value.is_string()) { runtime.forced = value.get<std::string>(); }
			} else if (key == "normal") {
				runtime.problems.push_back("\"normal\" is the saved values themselves; write the differences under other states");
			} else if (!value.is_object()) {
				runtime.problems.push_back("state \"" + key + "\" must be an object of values");
			} else {
				State state;
				for (const auto& [name, v] : value.items()) {
					if (name == "seconds") {
						if (v.is_number()) { state.seconds = (std::max)(0.0f, v.get<float>()); } else { runtime.problems.push_back(key + ".seconds must be a number"); }
						continue;
					}
					if (name == "ease") {
						if (v.is_string() && UIEase::IsKnown(v.get<std::string>())) { state.ease = v.get<std::string>(); }
						else { runtime.problems.push_back(key + ": unknown ease " + v.dump()); }
						continue;
					}
					// 知らない名前・型の違う値も、保存で消さないよう持っておく（使わない）
					state.values[name] = v;
					const UIChannel::Info* info = UIChannel::Find(name);
					UIShown probe;
					if (!info) { runtime.problems.push_back(key + ": unknown value \"" + name + "\" (write Component.key, e.g. UIRect.scale)"); }
					else if (!UIChannel::Apply(probe, info->id, v)) { runtime.problems.push_back(key + ": wrong type for " + name + ": " + v.dump()); }
				}
				states[key] = std::move(state);
			}
		}
	}

	// ===== JSON に書く =====
	json UIStatesComponent::Save() const {
		json j = { { "seconds", seconds }, { "ease", ease } };
		for (const auto& [name, state] : states) {
			json s = state.values;
			if (state.seconds >= 0.0f) { s["seconds"] = state.seconds; }
			if (!state.ease.empty()) { s["ease"] = state.ease; }
			j[name] = std::move(s);
		}
		return j;
	}

	// ===== Inspector の欄 =====
	void UIStatesComponent::Inspect() {
#ifdef USE_IMGUI
		// --- 移る時間と緩急 ---
		const Entity* entity = InspectContext::entity;
		ImGui::DragFloat(EditorLabels::Label("seconds"), &seconds, 0.005f, 0.0f, 5.0f, "%.3f");
		EditorLabels::Help("seconds");
		if (ImGui::BeginCombo(EditorLabels::Label("ease"), ease.c_str())) {
			for (const char* name : UIEase::Names()) {
				if (ImGui::Selectable(name, ease == name)) { ease = name; }
			}
			ImGui::EndCombo();
		}
		EditorLabels::Help("ease");
		if (UIStates::preview.active && entity && UIStates::preview.entity == entity->GetId() && UIStates::preview.state != "normal") {
			ImGui::TextColored({ 1.0f, 0.75f, 0.3f, 1.0f }, "UI パネルで「%s」を直しています（UIRect・Image・Label の欄で変えた値が、ここに入る）", UIStates::preview.state.c_str());
		} else {
			ImGui::TextDisabled("UI パネルの「状態」で選ぶと、パネルと Inspector で直した値がここに入る");
		}

		// --- 状態ごとの値（組み込みの状態 → 自分で足した状態） ---
		std::vector<std::string> names;
		for (const char* name : BuiltinStates()) { names.push_back(name); }
		for (const auto& [name, state] : states) {
			if (std::find(names.begin(), names.end(), name) == names.end()) { names.push_back(name); }
		}
		std::string removeState;
		for (const std::string& name : names) {
			ImGui::PushID(name.c_str());
			auto found = states.find(name);
			const int count = found == states.end() ? 0 : static_cast<int>(found->second.values.size());
			const bool builtin = std::find_if(BuiltinStates().begin(), BuiltinStates().end(), [&](const char* b) { return name == b; }) != BuiltinStates().end();
			if (ImGui::TreeNodeEx("##state", ImGuiTreeNodeFlags_SpanAvailWidth, "%s（%d）", name.c_str(), count)) {
				if (found != states.end()) {
					State& state = found->second;
					std::vector<std::string> keys;
					for (const auto& [key, v] : state.values.items()) { keys.push_back(key); }
					std::string removeKey;
					for (const std::string& key : keys) {
						ImGui::PushID(key.c_str());
						json& value = state.values[key];
						const UIChannel::Info* info = UIChannel::Find(key);
						UIShown probe;
						if (!info || !UIChannel::Apply(probe, info->id, value)) {
							ImGui::TextColored({ 1.0f, 0.5f, 0.4f, 1.0f }, "%s（使えない値）", key.c_str());
						} else {
							switch (info->kind) {
							case UIChannel::Kind::Float: {
								float f = value.get<float>();
								if (ImGui::DragFloat(info->label, &f, 0.01f)) { value = f; }
								break;
							}
							case UIChannel::Kind::Vector2: {
								std::array<float, 2> v = { value[0].get<float>(), value[1].get<float>() };
								if (ImGui::DragFloat2(info->label, v.data(), info->id == UIChannel::Id::Scale || info->id == UIChannel::Id::Pivot ? 0.01f : 1.0f)) { value = json::array({ v[0], v[1] }); }
								break;
							}
							case UIChannel::Kind::Color: {
								std::array<float, 4> v = { value[0].get<float>(), value[1].get<float>(), value[2].get<float>(), value[3].get<float>() };
								if (ImGui::ColorEdit4(info->label, v.data())) { value = json::array({ v[0], v[1], v[2], v[3] }); }
								break;
							}
							case UIChannel::Kind::Bool: {
								bool b = value.get<bool>();
								if (ImGui::Checkbox(info->label, &b)) { value = b; }
								break;
							}
							case UIChannel::Kind::String: {
								std::array<char, 256> buffer = {};
								value.get<std::string>().copy(buffer.data(), buffer.size() - 1);
								if (ImGui::InputText(info->label, buffer.data(), buffer.size())) { value = std::string(buffer.data()); }
								break;
							}
							}
							ImGui::SetItemTooltip("%s", info->name);
						}
						ImGui::SameLine();
						if (ImGui::SmallButton("外す")) { removeKey = key; }
						ImGui::PopID();
					}
					if (!removeKey.empty()) { state.values.erase(removeKey); }
				}
				// --- 値を足す: この物が持っている部品の値で、まだ書いていない物。初めの値は今の保存してある値 ---
				if (entity && ImGui::BeginCombo("##addValue", "+ 値を足す")) {
					const UIShown authored = UIShown::FromAuthored(*entity);
					for (const UIChannel::Info& info : UIChannel::All()) {
						if (!UIChannel::Applies(*entity, info.id)) { continue; }
						if (found != states.end() && found->second.values.contains(info.name)) { continue; }
						const std::string label = std::string(info.label) + "（" + info.name + "）";
						if (ImGui::Selectable(label.c_str())) {
							states[name].values[info.name] = UIChannel::Read(authored, info.id);
							found = states.find(name);
						}
					}
					ImGui::EndCombo();
				}
				if (!builtin && ImGui::SmallButton("この状態を消す")) { removeState = name; }
				ImGui::TreePop();
			}
			ImGui::PopID();
		}
		if (!removeState.empty()) { states.erase(removeState); }

		// --- 自分で名前を付けた状態（C# の SetUIState("open") で入る） ---
		static std::array<char, 64> newState = {};
		ImGui::SetNextItemWidth(180.0f);
		ImGui::InputTextWithHint("##newState", "状態の名前（open など）", newState.data(), newState.size());
		ImGui::SameLine();
		const std::string candidate = newState.data();
		ImGui::BeginDisabled(candidate.empty() || IsReservedKey(candidate) || states.contains(candidate));
		if (ImGui::Button("状態を足す")) {
			states[candidate];
			newState[0] = '\0';
		}
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("C# の entity.SetUIState(\"名前\") でその状態になる（seconds / ease / state / normal は使えない）");
#endif
	}

	//=============================================================================
	// 状態を決めて進める（UIStates）
	//=============================================================================


	namespace UIStates {
		// ===== 今の状態の名前 =====
		std::string StateOf(World& world, const Entity& entity) {
			// エディタのプレビュー（UI パネルで選んだ状態）は、選んだ物とその子に効く
			if (preview.active) {
				const Entity* e = &entity;
				for (int depth = 0; e && depth < kMaxDepth; ++depth, e = ParentOf(world, *e)) {
					if (e->GetId() == preview.entity) { return preview.state.empty() ? "normal" : preview.state; }
				}
			}
			// 自分から親へ辿って、最初に見つかった C# の状態か Button の状態
			const Entity* e = &entity;
			for (int depth = 0; e && depth < kMaxDepth; ++depth, e = ParentOf(world, *e)) {
				if (const UIStatesComponent* states = e->Get<UIStatesComponent>(); states && !states->runtime.forced.empty()) { return states->runtime.forced; }
				if (const ButtonComponent* button = e->Get<ButtonComponent>()) { return ButtonStateName(button->runtime.state); }
			}
			return "normal";
		}

		// ===== その状態で行き着く見た目 =====
		UIShown Target(const Entity& entity, const std::string& state) {
			UIShown shown = UIShown::FromAuthored(entity);
			const UIStatesComponent* component = entity.Get<UIStatesComponent>();
			if (!component || state == "normal") { return shown; }
			auto it = component->states.find(state);
			if (it == component->states.end()) { return shown; }
			for (const auto& [name, value] : it->second.values.items()) {
				if (const UIChannel::Info* info = UIChannel::Find(name)) { UIChannel::Apply(shown, info->id, value); }
			}
			return shown;
		}

		// ===== 状態の見た目へ移す =====
		void Update(World& world, float dt) {
			world.ForEach<UIStatesComponent>([&](Entity& entity, UIStatesComponent& component) {
				// --- 読んだときの問題を1回だけ報告 ---
				auto& rt = component.runtime;
				if (!rt.reported && !rt.problems.empty()) {
					for (const std::string& problem : rt.problems) { ReportProblem("[UI] " + entity.GetName() + ": UIStates: " + problem); }
				}
				rt.reported = true;
				if (!entity.Has<UIRectComponent>()) {
					rt.started = false;
					return;
				}

				// --- 状態と行き着く値を決める ---
				const std::string state = StateOf(world, entity);
				// 行き着く値は毎回、保存してある値から作り直す（移っている途中に保存してある値を変えても付いてくる）
				const UIShown target = Target(entity, state);
				if (!rt.started) {
					rt.started = true;
					rt.current = state;
					rt.from = rt.shown = target;
					rt.elapsed = rt.duration = 0.0f;
					return;
				}
				if (state != rt.current) {
					// 今の見た目から移り始める（移っている途中で変わっても跳ばない）
					rt.from = rt.shown;
					rt.current = state;
					rt.elapsed = 0.0f;
					auto it = component.states.find(state);
					rt.duration = (it != component.states.end() && it->second.seconds >= 0.0f) ? it->second.seconds : component.seconds;
					rt.easeName = (it != component.states.end() && !it->second.ease.empty()) ? it->second.ease : component.ease;
				}

				// --- 移る途中の見た目を進める ---
				rt.elapsed += dt;
				const float t = rt.duration > 0.0f ? (std::min)(rt.elapsed / rt.duration, 1.0f) : 1.0f;
				rt.shown = t >= 1.0f ? target : UIChannel::Lerp(rt.from, target, UIEase::Evaluate(rt.easeName, t));
			});
		}

		// ===== 重ねた見た目の値（無ければ nullptr） =====
		const UIShown* ShownOf(const Entity& entity) {
			// 状態と動きを重ねた値（UIMotions::Compose が作る）
			const UIRectComponent* rect = entity.Get<UIRectComponent>();
			return rect && rect->runtime.hasShown ? &rect->runtime.shown : nullptr;
		}

		//=============================================================================
		// エディタの入れ替え（EditScope）
		//=============================================================================


		// ===== 部品にその状態の見た目を入れる =====
		EditScope::EditScope(Entity& entity, std::string state)
			: entity_(&entity), state_(std::move(state)) {
			authored_ = UIShown::FromAuthored(entity);
			target_ = Target(entity, state_);
			for (const UIChannel::Info& info : UIChannel::All()) {
				if (UIChannel::Applies(entity, info.id)) { UIChannel::Store(entity, info.id, target_); }
			}
		}

		// ===== 壊すときに終える =====
		EditScope::~EditScope() { End(); }

		// ===== 変わった値を状態へ移して部品を戻す =====
		void EditScope::End() {
			if (ended_) { return; }
			ended_ = true;

			// --- 変わった値を状態の上書きへ ---
			Entity& entity = *entity_;
			const UIShown edited = UIShown::FromAuthored(entity);
			for (const UIChannel::Info& info : UIChannel::All()) {
				if (!UIChannel::Applies(entity, info.id)) { continue; }
				const json now = UIChannel::Read(edited, info.id);
				if (UIChannel::Same(now, UIChannel::Read(target_, info.id))) { continue; }
				// 変わった値をその状態の上書きへ（保存してある値と同じに戻したら、上書きを消す）
				UIStatesComponent& component = entity.Add<UIStatesComponent>();
				json& values = component.states[state_].values;
				if (UIChannel::Same(now, UIChannel::Read(authored_, info.id))) { values.erase(info.name); } else { values[info.name] = now; }
			}

			// --- 部品を保存してある値に戻す ---
			for (const UIChannel::Info& info : UIChannel::All()) {
				if (UIChannel::Applies(entity, info.id)) { UIChannel::Store(entity, info.id, authored_); }
			}
		}
	}
}
