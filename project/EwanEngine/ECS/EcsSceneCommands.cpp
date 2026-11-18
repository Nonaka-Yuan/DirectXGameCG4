// EcsScene が外からの操作の窓口に載せる命令（scene.* / entity.* / input.* / render.stats）。
// 命令はフレームの頭で実行されるので、部品の付け外しやエンティティの作成をその場でしてよい（消すのは予約）
#include <algorithm>
#include <array>
#include <optional>
#include <filesystem>
#include <numbers>

#include "EcsScene.h"
#include "Components.h"
#include "EditorView.h"
#include "Hierarchy.h"
#include "Prefab.h"
#include "Registry.h"
#include "SceneCatalog.h"
#include "Systems.h"
#include "Debug/RemoteConsole.h"
#include "Math/JsonConverter.h"
#include "Input/InputComponents.h"
#include "Collision/CharacterBody.h"
#include "Collision/ColliderComponent.h"
#include "Collision/ColliderGizmo.h"
#include "Collision/PhysicsQuery.h"
#include "Effects/EffectAsset.h"
#include "Effects/EffectComponent.h"
#include "Effects/EffectInstance.h"
#include "Effects/EffectSystem.h"
#include "UI/UIComponents.h"
#include "CameraRig.h"
#include "UI/UILayout.h"
#include "UI/UIEvents.h"
#include "UI/UIEdit.h"
#include "UI/UIStates.h"
#include "UI/UIMotion.h"
#include "UI/UISystem.h"

using nlohmann::json;

namespace EwanEngine {

	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		/// <summary>載せる命令の名前（外すときにこの表を回す）</summary>
		constexpr std::array kCommandNames = {
			"scene.get", "scene.save", "scene.reload", "scene.save_as", "scene.state",
			"entity.list", "entity.get", "entity.set", "entity.add", "entity.remove", "entity.create", "entity.destroy",
			"input.press", "render.stats", "collision.hits", "debug.colliders", "prefab.list", "prefab.spawn",
			"prefab.save", "entity.parent", "entity.rename", "asset.list", "asset.import", "asset.place", "scene.open", "editor.select", "editor.focus",
			"editor.view", "editor.camera", "editor.pick", "editor.tool", "editor.undo", "editor.redo", "editor.history",
			"play.start", "play.stop", "play.pause", "play.step", "play.keep", "play.state",
			"time.state", "time.scale", "time.hitstop", "post.kick", "post.state", "effect.list", "effect.play", "effect.stop", "effect.state", "effect.stats", "animation.state", "animation.preview", "editor.new_script",
			"physics.raycast", "physics.overlap", "character.state", "camera.state", "camera.shake", "ui.rect", "ui.click", "ui.hover", "ui.press", "ui.state", "ui.play", "ui.show", "ui.hide", "ui.motion", "ui.focus", "ui.nav", "uimotion.open", "uimotion.state", "uimotion.set", "uimotion.key", "uimotion.addkey", "uimotion.save", "uimotion.undo", "uimotion.redo", "uimotion.close", "ui.pick", "ui.drag", "ui.anchor", "ui.create", "ui.view",
		};

		// ===== 引数のエンティティを探す =====
		/// <summary>args の "id"（番号）か "name" でエンティティを探す。無ければ例外（窓口がエラーとして返す）</summary>
		Entity& FindEntity(World& world, const json& args) {
			Entity* entity = nullptr;
			if (args.contains("id")) { entity = world.Find(args["id"].get<EntityId>()); }
			else if (args.contains("name")) { entity = world.FindByName(args["name"].get<std::string>()); }
			if (!entity) { throw std::runtime_error("entity not found: " + args.dump()); }
			return *entity;
		}

		// ===== 引数の部品の種類を探す =====
		const ComponentRegistry::Info& FindComponentType(const json& args) {
			const std::string name = args.at("component").get<std::string>();
			const ComponentRegistry::Info* info = ComponentRegistry::FindByName(name);
			if (!info) { throw std::runtime_error("unknown component: " + name); }
			return *info;
		}

		// ===== エンティティを JSON にする =====
		json EntityToJson(const Entity& entity) {
			json components = json::object();
			for (ComponentTypeId type : entity.GetComponentTypes()) {
				if (const ComponentRegistry::Info* info = ComponentRegistry::FindById(type)) {
					components[info->name] = entity.GetRaw(type)->Save();
				}
			}
			for (const auto& [name, data] : entity.GetUnregistered()) { components[name] = data; }
			json result = { { "id", entity.GetId() }, { "name", entity.GetName() }, { "components", components } };
			if (const Entity::PrefabLink& link = entity.GetPrefabLink(); !link.prefab.empty()) {
				result["prefab"] = { { "name", link.prefab }, { "local", link.localName }, { "root", link.root } };
			}
			// 親を足した後の、画面の上の位置（Transform が最後に回ったときの値）
			if (const TransformComponent* t = entity.Get<TransformComponent>(); t && t->runtime.computed) {
				const MyMath::Vector3 p = t->GetWorldPosition();
				result["worldPosition"] = { p.x, p.y, p.z };
			}
			return result;
		}

		// ===== 部品の値を一部だけ変える =====
		/// <summary>書いたキーだけ変える（今の値に重ねてから読ませる）</summary>
		json PatchComponent(IComponent& component, const json& patch) {
			json current = component.Save();
			current.merge_patch(patch); // merge_patch: patch に書いたキーだけ上書きする（null なら消す）
			component.Load(current);
			return component.Save();
		}
	}

	//=============================================================================
	// 窓口の命令
	//=============================================================================


	// ===== 命令を載せる =====
	void EcsScene::RegisterRemoteCommands() {
		using Result = std::optional<json>;
		commandsRegistered_ = true;

		// --- シーン ---
		RemoteConsole::Register("scene.get", "the whole scene as JSON (same shape as the scene file)", [this](const json&, uint64_t) -> Result {
			return json::parse(SceneSerializer::ToJson(world_, scene_).dump());
		});
		RemoteConsole::Register("scene.save", "save the scene to its file", [this](const json&, uint64_t) -> Result {
			// 再生中は保存しない（走った後の位置が焼かれる）。止めてから
			if (playMode_.InPlay()) { throw std::runtime_error("stop Play before saving (play.stop)"); }
			return json{ { "saved", Save() }, { "path", scenePath_ } };
		});
		RemoteConsole::Register("scene.reload", "discard changes and read the scene file again", [this](const json&, uint64_t) -> Result {
			Reload();
			return json{ { "entities", world_.GetEntities().size() } };
		});
		RemoteConsole::Register("scene.save_as", "save to a new scene file and keep editing that file. args: {name: \"stage2\" or \"stages/stage2\"}",
			[this](const json& args, uint64_t) -> Result {
				std::string error;
				if (!SaveAs(args.at("name").get<std::string>(), error)) { throw std::runtime_error(error); }
				return json{ { "path", scenePath_ } };
			});
		RemoteConsole::Register("scene.state", "the open scene: name, path, unsaved changes (dirty), play state", [this](const json&, uint64_t) -> Result {
			const char* state = playMode_.GetState() == PlayMode::State::kPlaying ? "playing"
				: playMode_.GetState() == PlayMode::State::kPaused ? "paused" : "editing";
			return json{ { "name", SceneCatalog::NameOf(scenePath_) }, { "path", scenePath_ }, { "dirty", editor_.GetHistory().IsDirty() },
				{ "play", state }, { "fromOtherScene", playMode_.CameFromOtherScene() } };
		});

		// --- エンティティと部品 ---
		RemoteConsole::Register("entity.list", "id, name and component names of every entity", [this](const json&, uint64_t) -> Result {
			json list = json::array();
			for (const auto& entity : world_.GetEntities()) {
				json names = json::array();
				for (ComponentTypeId type : entity->GetComponentTypes()) {
					if (const ComponentRegistry::Info* info = ComponentRegistry::FindById(type)) { names.push_back(info->name); }
				}
				list.push_back({ { "id", entity->GetId() }, { "name", entity->GetName() }, { "components", names } });
			}
			return list;
		});
		RemoteConsole::Register("entity.get", "one entity with all component values. args: {name} or {id}", [this](const json& args, uint64_t) -> Result {
			return EntityToJson(FindEntity(world_, args));
		});
		RemoteConsole::Register("entity.set",
			"change some values of a component (merge patch). args: {name, component, value: {...}}",
			[this](const json& args, uint64_t) -> Result {
				// 窓口から変えたものも、エディタと同じく元に戻せる（台本で元に戻すを確かめるため）
				Entity& entity = FindEntity(world_, args);
				const ComponentRegistry::Info& info = FindComponentType(args);
				IComponent* component = entity.GetRaw(info.id);
				if (!component) { throw std::runtime_error(entity.GetName() + " has no " + info.name); }
				auto before = std::vector{ EditorHistory::Capture(entity) };
				json result = PatchComponent(*component, args.value("value", json::object()));
				editor_.GetHistory().RecordModify("Set " + info.name + " of " + entity.GetName(), std::move(before), world_);
				return result;
			});
		RemoteConsole::Register("entity.add", "add a component. args: {name, component, value?: {...}, editor?: true (start from the values the Inspector's add-component gives, e.g. a solid Collider)}", [this](const json& args, uint64_t) -> Result {
			Entity& entity = FindEntity(world_, args);
			const ComponentRegistry::Info& info = FindComponentType(args);
			auto before = std::vector{ EditorHistory::Capture(entity) };
			if (!entity.GetRaw(info.id)) {
				auto component = info.create();
				if (args.value("editor", false)) { component->OnAddedInEditor(entity); }
				entity.AddRaw(info.id, std::move(component));
			}
			json result = PatchComponent(*entity.GetRaw(info.id), args.value("value", json::object()));
			editor_.GetHistory().RecordModify("Add " + info.name + " to " + entity.GetName(), std::move(before), world_);
			return result;
		});
		RemoteConsole::Register("entity.remove", "remove a component. args: {name, component}", [this](const json& args, uint64_t) -> Result {
			Entity& entity = FindEntity(world_, args);
			const ComponentRegistry::Info& info = FindComponentType(args);
			auto before = std::vector{ EditorHistory::Capture(entity) };
			entity.RemoveRaw(info.id);
			editor_.GetHistory().RecordModify("Remove " + info.name + " from " + entity.GetName(), std::move(before), world_);
			return json{ { "removed", true } };
		});
		RemoteConsole::Register("entity.create",
			"create an entity. args: {name, components: {\"Transform\": {...}, ...}} (same shape as the scene file)",
			[this](const json& args, uint64_t) -> Result {
				Entity& entity = world_.Create(args.value("name", std::string("Entity")));
				const json components = args.value("components", json::object());
				for (const auto& [typeName, data] : components.items()) {
					const ComponentRegistry::Info* info = ComponentRegistry::FindByName(typeName);
					if (!info) {
						entity.GetUnregistered().emplace_back(typeName, data);
						continue;
					}
					auto component = info->create();
					component->Load(data.is_object() ? data : json::object());
					entity.AddRaw(info->id, std::move(component));
				}
				editor_.GetHistory().RecordCreate("Create " + entity.GetName(), world_, { entity.GetId() });
				return EntityToJson(entity);
			});
		RemoteConsole::Register("entity.destroy",
			"destroy an entity with its children and prefab parts (at the end of this update). args: {name} or {id}",
			[this](const json& args, uint64_t) -> Result {
				Entity& entity = FindEntity(world_, args);
				editor_.GetHistory().RecordDelete("Delete " + entity.GetName(), EditorHistory::CaptureTree(world_, entity));
				Prefab::DestroyTree(world_, entity.GetId());
				return json{ { "destroyed", true } };
			});

		// --- プレハブとして書き出す・親子・名前 ---
		RemoteConsole::Register("prefab.save",
			"save an entity and its children as resources/prefabs/<name>.json and link them to it. args: {name} -> the prefab name",
			[this](const json& args, uint64_t) -> Result {
				Entity& entity = FindEntity(world_, args);
				auto before = EditorHistory::CaptureTree(world_, entity);
				const std::string prefab = Prefab::SaveAsPrefab(world_, entity);
				if (prefab.empty()) { throw std::runtime_error("cannot save prefab (see problems)"); }
				editor_.GetHistory().RecordModify("Save prefab " + entity.GetName(), std::move(before), world_);
				editor_.GetAssets().Refresh();
				return json{ { "prefab", prefab } };
			});
		RemoteConsole::Register("entity.parent",
			"set the parent, keeping the world position/rotation/scale (UI: keeping the rectangle on the screen; UI parents only UI, 3D only 3D). args: {name, parent?} (omit parent to unparent)",
			[this](const json& args, uint64_t) -> Result {
				Entity& child = FindEntity(world_, args);
				Entity* parent = nullptr;
				if (args.contains("parent")) {
					parent = world_.FindByName(args["parent"].get<std::string>());
					if (!parent) { throw std::runtime_error("parent not found: " + args["parent"].dump()); }
				}
				auto before = std::vector{ EditorHistory::Capture(child) };
				if (!Hierarchy::SetParent(world_, child, parent)) { throw std::runtime_error("cannot use that parent (it would make a loop, or mixes UI and 3D)"); }
				editor_.GetHistory().RecordModify("Parent " + child.GetName(), std::move(before), world_);
				return EntityToJson(child);
			});
		RemoteConsole::Register("entity.rename", "rename an entity and update its children's parent. args: {name, to}", [this](const json& args, uint64_t) -> Result {
			Entity& entity = FindEntity(world_, args);
			// 子の parent も変わるので、子も写す
			std::vector<EditorHistory::Snapshot> before = { EditorHistory::Capture(entity) };
			for (Entity* child : Hierarchy::ChildrenOf(world_, entity)) { before.push_back(EditorHistory::Capture(*child)); }
			Hierarchy::Rename(world_, entity, args.at("to").get<std::string>());
			editor_.GetHistory().RecordModify("Rename " + entity.GetName(), std::move(before), world_);
			return EntityToJson(entity);
		});

		// --- 元に戻す・やり直す ---
		RemoteConsole::Register("editor.undo", "undo the last editor change (same as Ctrl+Z)", [this](const json&, uint64_t) -> Result {
			const std::string label = editor_.GetHistory().UndoLabel();
			// 窓口の命令はフレームの頭（構造を変えてよい所）で動くので、その場で戻してよい
			return json{ { "undone", editor_.GetHistory().Undo(world_) ? json(label) : json(nullptr) } };
		});
		RemoteConsole::Register("editor.redo", "redo (same as Ctrl+Y)", [this](const json&, uint64_t) -> Result {
			const std::string label = editor_.GetHistory().RedoLabel();
			return json{ { "redone", editor_.GetHistory().Redo(world_) ? json(label) : json(nullptr) } };
		});

		// --- 再生・停止 ---
		// エディタの Play / Pause / Step / Stop / Keep と同じ。窓口の命令はフレームの頭で動くので、その場で当ててよい
		auto playState = [this] {
			const char* state = playMode_.GetState() == PlayMode::State::kPlaying ? "playing"
				: playMode_.GetState() == PlayMode::State::kPaused ? "paused" : "editing";
			return json{ { "state", state }, { "entities", world_.GetEntities().size() } };
		};
		RemoteConsole::Register("play.state", "editing / playing / paused", [playState](const json&, uint64_t) -> Result { return playState(); });
		RemoteConsole::Register("play.start", "play (saves the scene in memory for stop) or resume from pause", [this, playState](const json&, uint64_t) -> Result {
			playMode_.RequestPlay();
			playMode_.ApplyPending(world_, editor_.GetHistory());
			return playState();
		});
		RemoteConsole::Register("play.stop",
			"stop and restore everything to the moment play started (if play moved here from another scene, that scene opens again on the next update)",
			[this, playState](const json&, uint64_t) -> Result {
				playMode_.RequestStop();
				if (StopToOtherSceneIfRequested()) { return json{ { "state", "editing" }, { "returningToOrigin", true } }; }
				playMode_.ApplyPending(world_, editor_.GetHistory());
				return playState();
			});
		RemoteConsole::Register("play.pause", "pause while playing (nothing moves; editor and drawing keep running)", [this, playState](const json&, uint64_t) -> Result {
			playMode_.Pause();
			return playState();
		});
		RemoteConsole::Register("play.step", "while paused, advance some seconds (rounded to updates; default one update). args: {seconds?}", [this, playState](const json& args, uint64_t) -> Result {
			if (!playMode_.IsPaused()) { throw std::runtime_error("play.step works only while paused (play.pause)"); }
			if (args.contains("frames")) { throw std::runtime_error("play.step takes seconds now: use \"seconds\""); }
			const int updates = args.contains("seconds") ? GameClock::SecondsToUpdates(args["seconds"].get<double>()) : 1;
			for (int i = 0; i < updates; ++i) { playMode_.Step(); }
			return playState();
		});
		RemoteConsole::Register("play.keep", "keep the Transform of entities through stop. args: {name} or {id}, default = the selected one", [this](const json& args, uint64_t) -> Result {
			const EntityId id = (args.contains("name") || args.contains("id")) ? FindEntity(world_, args).GetId() : editor_.GetSelected();
			return json{ { "kept", playMode_.KeepTransforms(world_, { id }) } };
		});

		// --- ゲームの時間（スロー・ヒットストップ。C# の Time と同じ） ---
		auto timeState = [this] {
			const GameClock& clock = world_.Clock();
			return json{ { "time", clock.Time() }, { "timeScale", clock.TimeScale() }, { "hitStopped", clock.IsHitStopped() },
				{ "deltaTime", clock.DeltaTime() } };
		};
		RemoteConsole::Register("time.state", "game time (seconds), time scale, hit stop", [timeState](const json&, uint64_t) -> Result { return timeState(); });
		RemoteConsole::Register("time.scale", "set the game time scale (1 = normal, 0.5 = half). args: {value}", [this, timeState](const json& args, uint64_t) -> Result {
			world_.Clock().SetTimeScale(args.at("value").get<float>());
			return timeState();
		});
		RemoteConsole::Register("time.hitstop", "stop game time for N real frames (1 frame = 1/60 s). args: {frames}", [this, timeState](const json& args, uint64_t) -> Result {
			world_.Clock().HitStop(args.at("frames").get<float>());
			return timeState();
		});

		// --- ポストエフェクトの上乗せ ---
		// ポストエフェクトの上乗せ（C# の PostEffects.Kick と同じ所）。見た目だけ
		auto postState = [this]() -> json {
			const PostKicks& kicks = world_.PostEffectKicks();
			json values = json::object();
			for (int i = 0; i < static_cast<int>(PostKicks::Target::kCount); ++i) {
				const auto target = static_cast<PostKicks::Target>(i);
				values[PostKicks::Name(target)] = kicks.Value(target);
			}
			const MyMath::Vector3 flash = kicks.FlashColor();
			return json{ { "kicks", values }, { "flashColor", { flash.x, flash.y, flash.z } } };
		};
		RemoteConsole::Register("post.kick",
			"add a short post effect on top of PostProcess that fades out in game time (like C# PostEffects.Kick). args: {effect: radialBlur|chromaticAberration|vignette|grain|flash, strength, seconds, color?: [r,g,b] (flash, sRGB)}",
			[this, postState](const json& args, uint64_t) -> Result {
				PostKicks::Target target;
				const std::string name = args.at("effect").get<std::string>();
				if (!PostKicks::Parse(name, target)) { throw std::runtime_error("unknown effect: " + name + " (" + PostKicks::Names() + ")"); }
				MyMath::Vector3 color = { 1.0f, 1.0f, 1.0f };
				if (args.contains("color")) { color = ReadVector3(args, "color", color); }
				world_.PostEffectKicks().Kick(target, args.at("strength").get<float>(), args.at("seconds").get<float>(), color);
				return postState();
			});
		RemoteConsole::Register("post.state", "current post effect kicks (strength of each, after fading) and the flash color", [postState](const json&, uint64_t) -> Result {
			return postState();
		});

		// --- 履歴・素材・シーンを開く ---
		RemoteConsole::Register("editor.history", "undo history (oldest first) and how many of them are done", [this](const json&, uint64_t) -> Result {
			return json{ { "steps", editor_.GetHistory().Labels() }, { "done", editor_.GetHistory().GetCursor() } };
		});
		RemoteConsole::Register("asset.list", "assets the editor's Assets panel shows (kind, reference)", [this](const json&, uint64_t) -> Result {
			editor_.GetAssets().Scan();
			json list = json::array();
			for (const AssetBrowser::Asset& a : editor_.GetAssets().GetAssets()) {
				list.push_back({ { "kind", EditorDragDrop::ToString(a.kind) }, { "reference", a.reference } });
			}
			return list;
		});
		RemoteConsole::Register("asset.import",
			"copy files into the game's resources/ (same as dropping them on the Assets panel). "
			"args: {paths: [\"C:/x/Sword.glb\"], conflict?: \"skip\" (default) | \"overwrite\" | \"rename\", "
			"root?: a folder under logs/ that stands in for resources (tests), fresh?: true to empty that folder first}",
			[this](const json& args, uint64_t) -> Result {
				const std::string mode = args.value("conflict", std::string("skip"));
				AssetImport::Conflict conflict = AssetImport::Conflict::Skip;
				if (mode == "overwrite") { conflict = AssetImport::Conflict::Overwrite; }
				else if (mode == "rename") { conflict = AssetImport::Conflict::Rename; }
				else if (mode != "skip") { throw std::runtime_error("conflict must be skip / overwrite / rename"); }
				std::string root = "resources";
				if (args.contains("root")) {
					// 台本が試すときだけ。消してよいのは logs/ の下だけにする
					root = args["root"].get<std::string>();
					if (!root.starts_with("logs/") || root.find("..") != std::string::npos) { throw std::runtime_error("root must be a folder under logs/"); }
					if (args.value("fresh", false)) {
						std::error_code ec;
						std::filesystem::remove_all(std::filesystem::path(std::u8string(root.begin(), root.end())), ec);
					}
				}
				json results = json::array();
				for (const AssetImport::Result& r : editor_.GetAssets().ImportNow(args.at("paths").get<std::vector<std::string>>(), conflict, root)) {
					results.push_back({ { "source", r.source }, { "status", r.status }, { "destination", r.destination },
						{ "reference", r.reference }, { "files", r.files }, { "error", r.error } });
				}
				return json{ { "results", results } };
			});
		RemoteConsole::Register("asset.place",
			"place a prefab or model where the camera looks (same as double-clicking it in Assets). args: {kind: \"Prefab\"|\"Model\", reference}",
			[this](const json& args, uint64_t) -> Result {
				const std::string kind = args.at("kind").get<std::string>();
				AssetBrowser::Asset asset{ kind == "Model" ? EditorDragDrop::AssetKind::Model : EditorDragDrop::AssetKind::Prefab,
					args.at("reference").get<std::string>(), {} };
				Entity* placed = editor_.Place(world_, asset);
				if (!placed) { throw std::runtime_error("cannot place (see problems)"); }
				return EntityToJson(*placed);
			});
		RemoteConsole::Register("scene.open",
			"open another scene on the next update. args: {name: \"stage1\"} or {path: \"resources/scenes/x.json\"}, "
			"unsaved?: \"discard\" (default) | \"save\", fade?: bool (default false). While playing, play continues in the next scene",
			[this](const json& args, uint64_t) -> Result {
				const std::string target = args.contains("name") ? args["name"].get<std::string>() : args.at("path").get<std::string>();
				const std::string unsaved = args.value("unsaved", std::string("discard"));
				if (unsaved != "discard" && unsaved != "save") { throw std::runtime_error("unsaved must be \"discard\" or \"save\""); }
				if (unsaved == "save" && !playMode_.InPlay() && editor_.GetHistory().IsDirty() && !Save()) {
					throw std::runtime_error("could not save the open scene");
				}
				std::string error;
				if (flow_) {
					if (!flow_->Open(target, args.value("fade", false), &error)) { throw std::runtime_error(error); }
				} else if (!OpenNow(target, &error)) {
					throw std::runtime_error(error);
				}
				return json{ { "opening", *SceneCatalog::Resolve(target) } };
			});

		// --- エディタの選ぶ・パネル ---
		RemoteConsole::Register("editor.select", "select an entity in the editor (Hierarchy / Inspector). args: {name} or {id}", [this](const json& args, uint64_t) -> Result {
			editor_.Select(FindEntity(world_, args).GetId());
			return json{ { "selected", editor_.GetSelected() } };
		});
		RemoteConsole::Register("editor.focus", "bring an editor panel's tab to the front. args: {panel: \"Hierarchy\"|\"Inspector\"|\"Assets\"|...}",
			[this](const json& args, uint64_t) -> Result {
				editor_.Focus(args.at("panel").get<std::string>());
				return json{ { "focus", args.at("panel") } };
			});

		// --- Game / Debug ビュー・自由なカメラ・クリックで選ぶ・ギズモ ---
		RemoteConsole::Register("editor.view", "switch Game / Debug view (same as Tab). args: {mode?: \"game\"|\"debug\"} (omit to read)", [](const json& args, uint64_t) -> Result {
			if (args.contains("mode")) {
				const std::string mode = args["mode"].get<std::string>();
				if (mode != "game" && mode != "debug") { throw std::runtime_error("mode must be game or debug"); }
				EditorView::SetMode(mode == "debug" ? EditorView::Mode::Debug : EditorView::Mode::Game);
			}
			return json{ { "mode", EditorView::IsDebug() ? "debug" : "game" } };
		});
		RemoteConsole::Register("editor.camera",
			"the Debug view's free camera. args: {position?: [x,y,z], yaw?: deg, pitch?: deg, fov?: deg} (omit to read)",
			[](const json& args, uint64_t) -> Result {
				EditorView::FreeCamera& camera = EditorView::GetCamera();
				if (args.contains("position")) {
					const json& p = args["position"];
					camera.position = { p.at(0).get<float>(), p.at(1).get<float>(), p.at(2).get<float>() };
					camera.initialized = true;
				}
				if (args.contains("yaw")) { camera.yawDegrees = args["yaw"].get<float>(); camera.initialized = true; }
				if (args.contains("pitch")) { camera.pitchDegrees = args["pitch"].get<float>(); camera.initialized = true; }
				if (args.contains("fov")) { camera.fovDegrees = args["fov"].get<float>(); }
				return json{ { "position", { camera.position.x, camera.position.y, camera.position.z } },
					{ "yaw", camera.yawDegrees }, { "pitch", camera.pitchDegrees }, { "fov", camera.fovDegrees } };
			});
		RemoteConsole::Register("editor.pick",
			"select what is under a point of the game image, like clicking it (again at the same point: the next one behind). "
			"args: {x, y} from 0 to 1 (top-left is 0,0). uses the camera of the last drawn frame",
			[this](const json& args, uint64_t) -> Result {
				Entity* picked = editor_.PickAt(world_, FindRenderSystem(), args.at("x").get<float>(), args.at("y").get<float>());
				return json{ { "selected", picked ? json(picked->GetName()) : json(nullptr) } };
			});
		RemoteConsole::Register("editor.tool", "gizmo tool and axes. args: {tool?: \"move\"|\"rotate\"|\"scale\", local?: bool}", [this](const json& args, uint64_t) -> Result {
			if (args.contains("tool")) {
				const std::string tool = args["tool"].get<std::string>();
				if (tool == "move") { editor_.SetTool(GizmoTool::Translate); }
				else if (tool == "rotate") { editor_.SetTool(GizmoTool::Rotate); }
				else if (tool == "scale") { editor_.SetTool(GizmoTool::Scale); }
				else { throw std::runtime_error("tool must be move / rotate / scale"); }
			}
			if (args.contains("local")) { editor_.SetLocalSpace(args["local"].get<bool>()); }
			static constexpr std::array<const char*, 3> kTools = { "move", "rotate", "scale" }; // GizmoTool の順
			return json{ { "tool", kTools[static_cast<size_t>(editor_.GetTool())] }, { "local", editor_.IsLocalSpace() } };
		});

		// --- プレハブ ---
		RemoteConsole::Register("prefab.list", "prefab names in resources/prefabs/", [](const json&, uint64_t) -> Result {
			return Prefab::List();
		});
		RemoteConsole::Register("prefab.spawn",
			"spawn a prefab now. args: {prefab, name?, position?: [x,y,z], rotation?: [deg x,y,z]} -> the root entity",
			[this](const json& args, uint64_t) -> Result {
				Prefab::SpawnOptions options;
				options.rootName = args.value("name", std::string());
				MyMath::Vector3 position{};
				MyMath::Quaternion rotation{};
				if (args.contains("position")) {
					const json& p = args["position"];
					position = { p.at(0).get<float>(), p.at(1).get<float>(), p.at(2).get<float>() };
					options.position = &position;
				}
				if (args.contains("rotation")) {
					const json& r = args["rotation"];
					constexpr float kDegToRad = std::numbers::pi_v<float> / 180.0f;
					rotation = MyMath::MakeQuaternionFromEuler({ r.at(0).get<float>() * kDegToRad, r.at(1).get<float>() * kDegToRad, r.at(2).get<float>() * kDegToRad });
					options.rotation = &rotation;
				}
				Entity* root = Prefab::Instantiate(world_, args.at("prefab").get<std::string>(), options);
				if (!root) { throw std::runtime_error("cannot spawn prefab (see problems)"); }
				std::vector<EntityId> ids;
				for (const EditorHistory::Snapshot& s : EditorHistory::CaptureTree(world_, *root)) { ids.push_back(s.id); }
				editor_.GetHistory().RecordCreate("Spawn " + root->GetName(), world_, ids);
				return EntityToJson(*root);
			});

		// --- エフェクト ---
		RemoteConsole::Register("effect.list", "effect names in resources/effects/ (name.effect.json)", [](const json&, uint64_t) -> Result {
			json names = json::array();
			for (const EffectLibrary::Entry& e : EffectLibrary::List()) {
				names.push_back({ { "name", e.name }, { "path", e.path }, { "duplicate", e.duplicate } });
			}
			return names;
		});
		RemoteConsole::Register("effect.play",
			"play an effect now on a new entity that is destroyed when it ends (same as C# Effect.Play). "
			"args: {effect, position?: [x,y,z], rotation?: [deg x,y,z]} -> the entity",
			[this](const json& args, uint64_t) -> Result {
				MyMath::Vector3 position{};
				MyMath::Quaternion rotation{ 0.0f, 0.0f, 0.0f, 1.0f };
				if (args.contains("position")) {
					const json& p = args["position"];
					position = { p.at(0).get<float>(), p.at(1).get<float>(), p.at(2).get<float>() };
				}
				if (args.contains("rotation")) {
					const json& r = args["rotation"];
					constexpr float kDegToRad = std::numbers::pi_v<float> / 180.0f;
					rotation = MyMath::MakeQuaternionFromEuler({ r.at(0).get<float>() * kDegToRad, r.at(1).get<float>() * kDegToRad, r.at(2).get<float>() * kDegToRad });
				}
				const std::string effect = args.at("effect").get<std::string>();
				// 無い名前は問題にしない（窓口の打ち間違い）。あるのに読めない物は表が問題として報告する
				const auto entries = EffectLibrary::List();
				if (std::none_of(entries.begin(), entries.end(), [&](const EffectLibrary::Entry& e) { return e.name == effect; })) {
					throw std::runtime_error("effect not found: " + effect + " (effect.list shows the names)");
				}
				if (!EffectLibrary::Get(effect)) { throw std::runtime_error("effect cannot be read: " + effect + " (see problems)"); }
				Entity* entity = world_.Find(EffectSystem::Play(world_, effect, position, rotation));
				return EntityToJson(*entity);
			});
		RemoteConsole::Register("effect.stop", "stop emitting new particles (the ones out keep moving until their life ends). args: {name} or {id}",
			[this](const json& args, uint64_t) -> Result {
				Entity& entity = FindEntity(world_, args);
				EffectEmitterComponent* emitter = entity.Get<EffectEmitterComponent>();
				if (!emitter) { throw std::runtime_error("no EffectEmitter on " + entity.GetName()); }
				emitter->runtime.requestStop = true;
				return json{ { "name", entity.GetName() } };
			});
		RemoteConsole::Register("effect.state",
			"a playing effect: time (frames), live particles, stopping. args: {name} or {id}, particles?: N (also list N particles: node, world position, life ratio)",
			[this](const json& args, uint64_t) -> Result {
				Entity& entity = FindEntity(world_, args);
				EffectEmitterComponent* emitter = entity.Get<EffectEmitterComponent>();
				if (!emitter) { throw std::runtime_error("no EffectEmitter on " + entity.GetName()); }
				json result = { { "name", entity.GetName() }, { "effect", emitter->effect }, { "playing", emitter->runtime.instance != nullptr } };
				const EffectInstance* instance = emitter->runtime.instance.get();
				if (!instance) { return result; }
				result["timeFrames"] = instance->Time();
				result["particles"] = instance->AliveCount();
				result["stopping"] = instance->IsStopping();
				result["seed"] = instance->Seed();
				const int listCount = args.value("particles", 0);
				if (listCount > 0) {
					json list = json::array();
					for (const EffectInstance::Particle& p : instance->Particles()) {
						if (!p.alive) { continue; }
						if (static_cast<int>(list.size()) >= listCount) { break; }
						list.push_back({
							{ "node", instance->Asset().nodes[p.node].name },
							{ "position", { p.worldPosition.x, p.worldPosition.y, p.worldPosition.z } },
							{ "life", p.LifeRatio() },
						});
					}
					result["list"] = list;
				}
				return result;
			});

		// --- 入力 ---
		RemoteConsole::Register("input.press",
			"press an input action for some seconds without touching the OS keyboard (rounded to updates, at least one). "
			"args: {action: \"Jump\", seconds?: 0.1, axis?: [x, y], name?: entity with InputCommand (default: the first)}",
			[this](const json& args, uint64_t) -> Result {
				InputCommandComponent* command = nullptr;
				if (args.contains("name") || args.contains("id")) {
					command = FindEntity(world_, args).Get<InputCommandComponent>();
				} else {
					world_.ForEach<InputCommandComponent>([&](Entity&, InputCommandComponent& c) { if (!command) { command = &c; } });
				}
				if (!command || !command->runtime.map) { throw std::runtime_error("no InputCommand (or its map is not loaded yet)"); }
				const std::string action = args.at("action").get<std::string>();
				const int index = command->runtime.map->FindIndex(action);
				if (index < 0) { throw std::runtime_error("unknown action: " + action); }

				InputCommandComponent::Runtime::Injection injection;
				injection.action = index;
				// 時間は秒（前はフレーム数の "frames"。書いたままだと黙って1回になるので止める）
				if (args.contains("frames")) { throw std::runtime_error("input.press takes seconds now: use \"seconds\" instead of \"frames\""); }
				injection.updatesLeft = args.contains("seconds") ? GameClock::SecondsToUpdates(args["seconds"].get<double>()) : 1;
				if (args.contains("axis")) {
					injection.axis = { args["axis"].at(0).get<float>(), args["axis"].at(1).get<float>() };
				} else {
					injection.down = true;
				}
				command->runtime.injections.push_back(injection);
				return json{ { "action", action }, { "updates", injection.updatesLeft } };
			});

		// --- エフェクトの数・新しいスクリプト ---
		RemoteConsole::Register("effect.stats", "effects drawn in the last frame, and effects still finishing after their entity was destroyed", [this](const json&, uint64_t) -> Result {
			for (const auto& system : scene_.systems) {
				if (const auto* effects = dynamic_cast<const EffectSystem*>(system.get())) {
					return json{ { "drawn", effects->GetLastDrawn() }, { "orphans", effects->GetOrphanCount() }, { "gpuAlive", effects->GetGpuAlive() } };
				}
			}
			throw std::runtime_error("no Effects system in this scene");
		});

		RemoteConsole::Register("editor.new_script", "create a script and add it to an entity when it has been built (same as Inspector > add component > new script; does not open the file). args: {name} or {id}, {script}", [this](const json& args, uint64_t) -> Result {
			Entity& entity = FindEntity(world_, args);
			std::string error;
			if (!editor_.RequestNewScript(entity.GetName(), args.at("script").get<std::string>(), false, &error)) { throw std::runtime_error(error); }
			return json::object();
		});

		// --- アニメーション ---
		RemoteConsole::Register("animation.preview", "show the pose at a time while stopped (same as the Inspector's slider). args: {name} or {id}, {seconds}", [this](const json& args, uint64_t) -> Result {
			Entity& entity = FindEntity(world_, args);
			AnimationComponent* animation = entity.Get<AnimationComponent>();
			if (!animation) { throw std::runtime_error("no Animation on " + entity.GetName()); }
			animation->runtime.previewSeconds = args.at("seconds").get<float>();
			return json{ { "seconds", animation->runtime.previewSeconds } };
		});

		RemoteConsole::Register("animation.state", "the animation of an entity now (read only; not for game logic). args: {name} or {id}", [this](const json& args, uint64_t) -> Result {
			Entity& entity = FindEntity(world_, args);
			const AnimationComponent* animation = entity.Get<AnimationComponent>();
			if (!animation) { throw std::runtime_error("no Animation on " + entity.GetName()); }
			for (const auto& system : scene_.systems) {
				if (const auto* render = dynamic_cast<const RenderSystem*>(system.get())) {
					RenderSystem::AnimationState state;
					if (!render->GetAnimationState(entity.GetId(), state)) { throw std::runtime_error("no model on " + entity.GetName()); }
					return json{ { "clip", animation->clip }, { "clips", animation->runtime.clips }, { "joints", animation->runtime.joints }, { "hasSkeleton", state.hasSkeleton },
						{ "time", state.time }, { "duration", state.duration }, { "fading", state.fading }, { "upperClip", animation->upperClip },
						{ "upperActive", state.layerActive }, { "upperTime", state.layerTime } };
				}
			}
			throw std::runtime_error("no Render system in this scene");
		});

		// --- 描画の数 ---
		RemoteConsole::Register("render.stats", "meshes drawn, culled (outside the camera's frustum) and pipeline binds in the last frame", [this](const json&, uint64_t) -> Result {
			for (const auto& system : scene_.systems) {
				if (const auto* render = dynamic_cast<const RenderSystem*>(system.get())) {
					return json{ { "drawn", render->GetLastDrawn() }, { "culled", render->GetLastCulled() },
						{ "triangles", render->GetLastTriangles() },
						{ "pipelineBinds", render->GetLastPipelineBinds() } };
				}
			}
			throw std::runtime_error("no Render system in this scene");
		});

		// --- 当たり判定・光線と範囲 ---
		RemoteConsole::Register("collision.hits",
			"hits of an entity's Collider from the last Collision update (normal pushes it away from the other). args: {name} or {id}",
			[this](const json& args, uint64_t) -> Result {
				Entity& entity = FindEntity(world_, args);
				const ColliderComponent* collider = entity.Get<ColliderComponent>();
				if (!collider) { throw std::runtime_error(entity.GetName() + " has no Collider"); }
				static constexpr std::array<const char*, 3> kPhase = { "enter", "stay", "exit" }; // HitPhase の順
				json hits = json::array();
				for (const ColliderHit& hit : collider->runtime.hits) {
					const Entity* other = world_.Find(hit.other);
					hits.push_back({
						{ "other", other ? other->GetName() : std::string() },
						{ "otherId", hit.other },
						{ "phase", kPhase[static_cast<size_t>(hit.phase)] },
						{ "normal", { hit.normal.x, hit.normal.y, hit.normal.z } },
						{ "point", { hit.point.x, hit.point.y, hit.point.z } },
						{ "depth", hit.depth },
					});
				}
				return json{ { "name", entity.GetName() }, { "judged", collider->runtime.hasShape }, { "hits", hits } };
			});

		RemoteConsole::Register("debug.colliders",
			"show or hide Collider shapes as lines (scene needs \"ColliderGizmo\" in systems). args: {on: true|false} (omit to just read)",
			[this](const json& args, uint64_t) -> Result {
				if (args.contains("on")) { ColliderGizmoSystem::visible = args["on"].get<bool>(); }
				bool listed = false;
				for (const std::string& name : scene_.systemNames) { listed |= name == "ColliderGizmo"; }
				return json{ { "on", ColliderGizmoSystem::visible }, { "gizmoInSystems", listed } };
			});

		RemoteConsole::Register("physics.raycast",
			"nearest Collider on a ray, using the shapes from the last Collision. args: {origin: [x,y,z], direction: [x,y,z], maxDistance?: 1000, layers?: \"Wall,Enemy\", ignore?: name}",
			[this](const json& args, uint64_t) -> Result {
				const auto origin = args.at("origin").get<std::array<float, 3>>();
				const auto direction = args.at("direction").get<std::array<float, 3>>();
				EntityId ignore = kInvalidEntity;
				if (args.contains("ignore")) { ignore = FindEntity(world_, json{ { "name", args["ignore"] } }).GetId(); }
				PhysicsQuery::RayHit hit;
				const bool found = PhysicsQuery::Raycast(world_, { origin[0], origin[1], origin[2] }, { direction[0], direction[1], direction[2] },
					args.value("maxDistance", 1000.0f), ColliderComponent::SplitLayers(args.value("layers", std::string())), ignore, hit);
				if (!found) { return json{ { "hit", false } }; }
				const Entity* entity = world_.Find(hit.entity);
				return json{
					{ "hit", true }, { "entity", entity ? entity->GetName() : std::string() }, { "distance", hit.distance },
					{ "point", { hit.point.x, hit.point.y, hit.point.z } }, { "normal", { hit.normal.x, hit.normal.y, hit.normal.z } },
				};
			});

		RemoteConsole::Register("physics.overlap",
			"Colliders touching a sphere, using the shapes from the last Collision. args: {center: [x,y,z], radius, layers?: \"Wall,Enemy\", ignore?: name}",
			[this](const json& args, uint64_t) -> Result {
				const auto center = args.at("center").get<std::array<float, 3>>();
				EntityId ignore = kInvalidEntity;
				if (args.contains("ignore")) { ignore = FindEntity(world_, json{ { "name", args["ignore"] } }).GetId(); }
				json names = json::array();
				for (EntityId id : PhysicsQuery::OverlapSphere(world_, { center[0], center[1], center[2] }, args.at("radius").get<float>(),
					ColliderComponent::SplitLayers(args.value("layers", std::string())), ignore)) {
					const Entity* entity = world_.Find(id);
					names.push_back(entity ? entity->GetName() : std::string());
				}
				return json{ { "entities", names }, { "count", names.size() } };
			});

		// --- UI の四角・クリック・指 ---
		RemoteConsole::Register("ui.rect",
			"the solved rectangle of a UI entity in reference pixels (height 1080; top-left origin) and whether it is shown. args: {name} or {id}, aspect?: width / height of the screen to lay out for (default: the window), shown?: true to lay out with the shown values (UIStates applied; what is drawn) instead of the saved values (what is hit)",
			[this](const json& args, uint64_t) -> Result {
				Entity& entity = FindEntity(world_, args);
				if (!entity.Has<UIRectComponent>()) { throw std::runtime_error(entity.GetName() + " has no UIRect"); }
				const float rootWidth = args.contains("aspect") ? UILayout::kReferenceHeight * args["aspect"].get<float>() : UILayout::RootWidthForScreen();
				const bool shown = args.value("shown", false);
				for (const UILayout::Node& node : UILayout::Resolve(world_, rootWidth, shown)) {
					if (node.entity != &entity) { continue; }
					const UILayout::Rect& r = node.resolved;
					json result = { { "x", r.min.x }, { "y", r.min.y }, { "width", r.size.x }, { "height", r.size.y },
						{ "visible", node.visible }, { "parentMissing", node.parentMissing }, { "depth", node.depth }, { "rootWidth", rootWidth },
						{ "scale", { node.scale.x, node.scale.y } }, { "opacity", node.opacity } };
					// 流れている動き（名前）
					if (const auto& motions = entity.Get<UIRectComponent>()->runtime.motions; !motions.empty()) {
						json names = json::array();
						for (const UIMotionPlaying& p : motions) { names.push_back(p.name); }
						result["motions"] = names;
					}
					// 状態ごとの見た目: 今の状態と、見た目の色（shown のとき）
					if (const UIStatesComponent* states = entity.Get<UIStatesComponent>()) {
						result["state"] = states->runtime.current;
					}
					if (const UIShown* shownValues = UIStates::ShownOf(entity); shown && shownValues) {
						{
							const UIShown& s = *shownValues;
							if (entity.Has<ImageComponent>()) { result["imageColor"] = { s.imageColor.x, s.imageColor.y, s.imageColor.z, s.imageColor.w }; }
							if (entity.Has<LabelComponent>()) { result["labelColor"] = { s.labelColor.x, s.labelColor.y, s.labelColor.z, s.labelColor.w }; }
						}
					}
					// ゲージの塗りを当てた四角（描く四角）
					if (const ImageComponent* image = entity.Get<ImageComponent>()) {
						UILayout::Rect drawn = r;
						MyMath::Vector2 uvBase, uvSize;
						if (image->fill.amount < 1.0f) {
							UILayout::ApplyFill(r, image->fill.amount, image->fill.method, image->fill.origin, drawn, uvBase, uvSize);
						}
						result["fill"] = { { "x", drawn.min.x }, { "y", drawn.min.y }, { "width", drawn.size.x }, { "height", drawn.size.y } };
					}
					if (const ButtonComponent* button = entity.Get<ButtonComponent>()) {
						static constexpr std::array<const char*, 5> kStates = { "normal", "hover", "pressed", "disabled", "selected" }; // ButtonComponent::State の順
						result["button"] = kStates[static_cast<size_t>(button->runtime.state)];
					}
					return result;
				}
				throw std::runtime_error("not laid out: " + entity.GetName());
			});
		RemoteConsole::Register("ui.click",
			"press a UI Button as if clicked (its action reaches OnUIAction of the button and its parents in the next Behaviours). args: {name} or {id}",
			[this](const json& args, uint64_t) -> Result {
				Entity& entity = FindEntity(world_, args);
				const ButtonComponent* button = entity.Get<ButtonComponent>();
				if (!button) { throw std::runtime_error(entity.GetName() + " has no Button"); }
				if (!button->interactable) { throw std::runtime_error(entity.GetName() + " is not interactable"); }
				for (const UILayout::Node& node : UILayout::Resolve(world_, UILayout::RootWidthForScreen())) {
					if (node.entity == &entity && !node.visible) { throw std::runtime_error(entity.GetName() + " is hidden"); }
				}
				const int delivered = UIEvents::Click(world_, entity, button->action);
				return json{ { "action", button->action }, { "delivered", delivered } };
			});
		// マウスの代わりの指（UISystem::remotePointer）。乗る・押す・離すを、OS の入力を通さずに作る（再生中だけ）
		auto pointAt = [this](const json& args, bool down) -> Result {
			if (!args.contains("name") && !args.contains("id")) {
				UISystem::remotePointer = {};
				return json{ { "pointer", nullptr } };
			}
			Entity& entity = FindEntity(world_, args);
			if (!entity.Has<UIRectComponent>()) { throw std::runtime_error(entity.GetName() + " has no UIRect"); }
			UISystem::remotePointer = { true, entity.GetId(), down };
			return json{ { "pointer", entity.GetName() }, { "down", down }, { "simulating", world_.IsSimulating() } };
		};
		RemoteConsole::Register("ui.hover",
			"put the remote pointer over a UI entity (instead of the mouse; only while playing). The Button there becomes hover; releasing over the button you pressed clicks it. args: {name} or {id}; {} to take the pointer away",
			[pointAt](const json& args, uint64_t) -> Result { return pointAt(args, false); });
		RemoteConsole::Register("ui.press",
			"put the remote pointer over a UI entity and hold it down (pressed). ui.hover on the same entity afterwards releases it (a click). args: {name} or {id}",
			[pointAt](const json& args, uint64_t) -> Result { return pointAt(args, true); });

		// --- UI の動き（C# の PlayUIMotion / StopUIMotion / ShowUI / HideUI と同じ） ---
		RemoteConsole::Register("ui.play",
			"play a UI motion (resources/ui/motions/<motion>.uimotion.json) on a UI entity like C# PlayUIMotion, or stop it with stop: true. args: {name} or {id}, motion, restart? (default true), stop?",
			[this](const json& args, uint64_t) -> Result {
				Entity& entity = FindEntity(world_, args);
				if (!entity.Has<UIRectComponent>()) { throw std::runtime_error(entity.GetName() + " has no UIRect"); }
				const std::string motion = args.at("motion").get<std::string>();
				if (args.value("stop", false)) { return json{ { "stopped", UIMotions::Stop(entity, motion) } }; }
				if (!UIMotions::Play(world_, entity, motion, args.value("restart", true))) { throw std::runtime_error("cannot play motion: " + motion); }
				json playing = json::array();
				for (const UIMotionPlaying& p : entity.Get<UIRectComponent>()->runtime.motions) { playing.push_back({ { "name", p.name }, { "time", p.time }, { "hide", p.hide } }); }
				return json{ { "playing", playing } };
			});
		RemoteConsole::Register("ui.show",
			"show a UI entity like C# ShowUI (visible = true; its UIMotion show motion plays while playing). args: {name} or {id}",
			[this](const json& args, uint64_t) -> Result {
				Entity& entity = FindEntity(world_, args);
				UIMotions::Show(entity);
				return json{ { "visible", true } };
			});
		RemoteConsole::Register("ui.hide",
			"hide a UI entity like C# HideUI (plays its UIMotion hide motion first, then visible = false). args: {name} or {id}",
			[this](const json& args, uint64_t) -> Result {
				Entity& entity = FindEntity(world_, args);
				UIMotions::Hide(world_, entity);
				const UIRectComponent* rect = entity.Get<UIRectComponent>();
				return json{ { "visible", rect && rect->visible } };
			});
		RemoteConsole::Register("ui.motion",
			"show a UI entity as a motion looks at a time, stopped there (like scrubbing the UI panel timeline; drawn only, nothing saved). args: {name} or {id}, motion, seconds; {} to end",
			[this](const json& args, uint64_t) -> Result {
				if (!args.contains("name") && !args.contains("id")) {
					UIMotions::preview = {};
					return json{ { "preview", nullptr } };
				}
				Entity& entity = FindEntity(world_, args);
				const std::string motion = args.at("motion").get<std::string>();
				auto asset = UIMotionLibrary::Get(motion);
				if (!asset) { throw std::runtime_error("motion not found: " + motion); }
				UIMotions::preview = { true, entity.GetId(), asset, args.value("seconds", 0.0f) };
				return json{ { "preview", motion }, { "lengthSeconds", asset->lengthSeconds } };
			});

		// --- UI パネルのタイムライン（中身は UIMotionEditor。パネルと同じ関数） ---
		auto motionState = [this]() -> json {
			UIMotionEditor& m = editor_.GetUIMotionEditor();
			if (!m.IsOpen()) { return json{ { "open", false } }; }
			const Entity* root = world_.Find(m.Root());
			return json{ { "open", true }, { "name", m.Name() }, { "root", root ? json(root->GetName()) : json(nullptr) }, { "time", m.Time() },
				{ "recording", m.IsRecording() }, { "playing", m.IsPlaying() }, { "dirty", m.IsDirty() }, { "motion", m.Asset()->ToJson() } };
		};
		RemoteConsole::Register("uimotion.open",
			"open a UI motion in the UI panel timeline (a new empty one if the file does not exist; saved only by uimotion.save). The root (the entity that plays it; tracks target its children by name) is {name}/{id} or the selected entity. args: {motion, name?|id?}",
			[this, motionState](const json& args, uint64_t) -> Result {
				EntityId root = editor_.GetSelected();
				if (args.contains("name") || args.contains("id")) { root = FindEntity(world_, args).GetId(); }
				editor_.GetUIMotionEditor().Open(args.at("motion").get<std::string>(), root);
				editor_.GetUIView().timeline = true;
				return motionState();
			});
		RemoteConsole::Register("uimotion.state", "the motion open in the timeline (name, root, time, recording, dirty, and its JSON)",
			[motionState](const json&, uint64_t) -> Result { return motionState(); });
		RemoteConsole::Register("uimotion.set",
			"timeline settings: time (seconds; the UI shows the motion stopped there), record (while on, ui.drag and Inspector edits of the root or its children become keys at that time), length, loop, hold, gameTime, curve (show the curve view), track / key (select them), play (true: play from here, false: pause), stop (true: stop and go back to 0 s). args: any of {time?, record?, length?, loop?, hold?, gameTime?, curve?, track?, key?, play?, stop?}",
			[this, motionState](const json& args, uint64_t) -> Result {
				UIMotionEditor& m = editor_.GetUIMotionEditor();
				if (!m.IsOpen()) { throw std::runtime_error("no motion is open (uimotion.open)"); }
				if (args.contains("length")) { m.SetLength(args["length"].get<float>()); }
				if (args.contains("loop")) { m.SetLoop(args["loop"].get<bool>()); }
				if (args.contains("hold")) { m.SetHold(args["hold"].get<bool>()); }
				if (args.contains("gameTime")) { m.SetGameTime(args["gameTime"].get<bool>()); }
				if (args.contains("record")) { m.SetRecording(args["record"].get<bool>()); }
				if (args.contains("time")) { m.SetTime(args["time"].get<float>()); }
				if (args.contains("curve")) { editor_.GetUIView().curve = args["curve"].get<bool>(); }
				if (args.contains("play")) { m.SetPlaying(args["play"].get<bool>()); }
				if (args.value("stop", false)) { m.Stop(); }
				if (args.contains("track")) { editor_.SelectUIMotionKey(args["track"].get<int>(), args.value("key", -1)); }
				m.ApplyPreview();
				return motionState();
			});
		RemoteConsole::Register("uimotion.key",
			"change a key like in the timeline / curve: move it (seconds), its value (like dragging a curve point or the key fields), its ease to the next key, or delete it. args: {track, key, seconds?, value?, ease?, delete?}",
			[this, motionState](const json& args, uint64_t) -> Result {
				UIMotionEditor& m = editor_.GetUIMotionEditor();
				if (!m.IsOpen()) { throw std::runtime_error("no motion is open (uimotion.open)"); }
				const int track = args.at("track").get<int>();
				int key = args.at("key").get<int>();
				if (args.value("delete", false)) {
					if (!m.RemoveKey(track, key)) { throw std::runtime_error("no such key"); }
					return motionState();
				}
				if (args.contains("seconds")) {
					key = m.MoveKey(track, key, args["seconds"].get<float>());
					if (key < 0) { throw std::runtime_error("no such key"); }
				}
				if (args.contains("value")) {
					const auto& tracks = m.Asset()->tracks;
					if (track < 0 || track >= static_cast<int>(tracks.size())) { throw std::runtime_error("no such track"); }
					bool ok = false;
					const UIMotionAsset::Value value = UIMotionAsset::FromJson(tracks[track].channel, args["value"], ok);
					if (!ok || !m.SetKeyValue(track, key, value)) { throw std::runtime_error("no such key or wrong value"); }
				}
				if (args.contains("ease") && !m.SetEase(track, key, args["ease"].get<std::string>())) { throw std::runtime_error("no such key or unknown ease"); }
				return motionState();
			});
		RemoteConsole::Register("uimotion.addkey",
			"add a key to a track at a time like double-clicking the curve (its value is the curve value there, so the shape does not change). Returns the key index. args: {track, seconds}",
			[this, motionState](const json& args, uint64_t) -> Result {
				UIMotionEditor& m = editor_.GetUIMotionEditor();
				if (!m.IsOpen()) { throw std::runtime_error("no motion is open (uimotion.open)"); }
				const int key = m.AddKey(args.at("track").get<int>(), args.at("seconds").get<float>());
				if (key < 0) { throw std::runtime_error("no such track"); }
				json state = motionState();
				state["key"] = key;
				return state;
			});
		RemoteConsole::Register("uimotion.save", "save the motion open in the timeline to resources/ui/motions/<name>.uimotion.json (playing motions of the same name change too)",
			[this, motionState](const json&, uint64_t) -> Result {
				std::string error;
				if (!editor_.GetUIMotionEditor().Save(&error)) { throw std::runtime_error(error.empty() ? "no motion is open" : error); }
				return motionState();
			});
		RemoteConsole::Register("uimotion.undo", "undo the last change in the timeline (separate from the scene history)",
			[this, motionState](const json&, uint64_t) -> Result { editor_.GetUIMotionEditor().Undo(); return motionState(); });
		RemoteConsole::Register("uimotion.redo", "redo in the timeline",
			[this, motionState](const json&, uint64_t) -> Result { editor_.GetUIMotionEditor().Redo(); return motionState(); });
		RemoteConsole::Register("uimotion.close", "close the timeline's motion (unsaved changes are dropped)",
			[this](const json&, uint64_t) -> Result { editor_.GetUIMotionEditor().Close(); editor_.GetUIView().timeline = false; return json{ { "open", false } }; });

		// --- パッド・キーで選ぶ（UISystem::focus。C# の FocusUI と同じ） ---
		auto focusName = [this]() -> json {
			const Entity* e = UISystem::focus == kInvalidEntity ? nullptr : world_.Find(UISystem::focus);
			return e ? json(e->GetName()) : json(nullptr);
		};
		RemoteConsole::Register("ui.focus",
			"choose the button selected by pad / keys like C# FocusUI ({} = choose none). Returns the selected one. args: {name} or {id}, or {}",
			[this, focusName](const json& args, uint64_t) -> Result {
				if (!args.contains("name") && !args.contains("id")) {
					UISystem::focus = kInvalidEntity;
					return json{ { "focus", nullptr } };
				}
				Entity& entity = FindEntity(world_, args);
				if (!UISystem::SetFocus(world_, entity.GetId())) { throw std::runtime_error(entity.GetName() + " cannot be selected (a visible, interactable Button)"); }
				return json{ { "focus", focusName() } };
			});
		RemoteConsole::Register("ui.nav",
			"pad / key navigation without the OS: move: up|down|left|right moves the selection to the nearest button that way (none selected: the Button with selectFirst), submit: true presses the selected button. Returns the selected one. args: {move?} or {submit?}",
			[this, focusName](const json& args, uint64_t) -> Result {
				if (args.contains("move")) {
					const std::string move = args["move"].get<std::string>();
					MyMath::Vector2 dir = { 0.0f, 0.0f };
					if (move == "up") { dir = { 0.0f, -1.0f }; }
					else if (move == "down") { dir = { 0.0f, 1.0f }; }
					else if (move == "left") { dir = { -1.0f, 0.0f }; }
					else if (move == "right") { dir = { 1.0f, 0.0f }; }
					else { throw std::runtime_error("move must be up / down / left / right"); }
					if (const EntityId next = UISystem::NextFocus(world_, UISystem::focus, dir, UILayout::RootWidthForScreen()); next != kInvalidEntity) { UISystem::focus = next; }
				}
				json result = { { "focus", focusName() } };
				if (args.value("submit", false)) {
					Entity* entity = UISystem::focus == kInvalidEntity ? nullptr : world_.Find(UISystem::focus);
					const ButtonComponent* button = entity ? entity->Get<ButtonComponent>() : nullptr;
					if (!button) { throw std::runtime_error("nothing is selected"); }
					result["action"] = button->action;
					result["delivered"] = UIEvents::Click(world_, *entity, button->action);
				}
				return result;
			});

		// --- UI の状態ごとの見た目（C# の SetUIState と同じ） ---
		RemoteConsole::Register("ui.state",
			"set the state of a UI entity like C# SetUIState (\"\" = back to the Button's state), or with preview: true show it in that state like the UI panel's state box (the entity and its children; \"normal\" ends the preview). Returns the current state. args: {name} or {id}, state, preview?",
			[this](const json& args, uint64_t) -> Result {
				Entity& entity = FindEntity(world_, args);
				const std::string state = args.value("state", std::string());
				if (args.value("preview", false)) {
					UIStates::preview = { state != "normal" && !state.empty(), entity.GetId(), state };
					// UI パネルの「状態」の欄も同じに（パネルは選んでいる物を、その状態で見せる）
					editor_.GetUIView().state = state.empty() ? "normal" : state;
					editor_.Select(entity.GetId());
				} else {
					UIStatesComponent* states = entity.Get<UIStatesComponent>();
					if (!states) { throw std::runtime_error(entity.GetName() + " has no UIStates"); }
					states->runtime.forced = state;
				}
				const UIStatesComponent* states = entity.Get<UIStatesComponent>();
				return json{ { "state", UIStates::StateOf(world_, entity) }, { "current", states ? json(states->runtime.current) : json(nullptr) } };
			});

		// --- UI パネルの操作 ---
		// 中身は UIEdit（パネルのマウス操作と同じ関数）。基準の画素（縦 1080・左上が原点）
		auto rootWidthOf = [this](const json& args) {
			return args.contains("aspect") ? UILayout::kReferenceHeight * args["aspect"].get<float>() : editor_.UIRootWidth();
		};
		auto rectJson = [](const UILayout::Rect& r) { return json{ { "x", r.min.x }, { "y", r.min.y }, { "width", r.size.x }, { "height", r.size.y } }; };
		RemoteConsole::Register("ui.pick",
			"select the UI under a point like clicking it in the UI panel (again at the same point: the next one behind). args: {x, y} in reference pixels (height 1080), aspect?",
			[this, rootWidthOf](const json& args, uint64_t) -> Result {
				const MyMath::Vector2 point = { args.at("x").get<float>(), args.at("y").get<float>() };
				Entity* picked = UIEdit::Pick(world_, point, rootWidthOf(args), args.value("again", false) ? editor_.GetSelected() : kInvalidEntity);
				editor_.Select(picked ? picked->GetId() : kInvalidEntity);
				return json{ { "selected", picked ? json(picked->GetName()) : json(nullptr) } };
			});
		RemoteConsole::Register("ui.drag",
			"move or resize a UI like dragging it in the UI panel (one drag from the current rectangle; undoable; while the UI panel state (ui.state preview) is not normal, the change goes into that state of UIStates instead of the saved values). args: {name, handle: move|left|right|top|bottom|top-left|top-right|bottom-left|bottom-right, dx, dy, grid?: px, guides?: bool (default true), keepAspect?, aspect?}",
			[this, rootWidthOf, rectJson](const json& args, uint64_t) -> Result {
				Entity& entity = FindEntity(world_, args);
				UIEdit::Handle handle;
				if (!UIEdit::HandleFromName(args.value("handle", std::string("move")), handle)) { throw std::runtime_error("unknown handle: " + args.value("handle", std::string())); }
				const float rootWidth = rootWidthOf(args);
				if (!entity.Has<UIRectComponent>()) { throw std::runtime_error(entity.GetName() + " has no UIRect"); }
				// UI パネルと同じ: 状態を直している間は、その状態の値を動かして UIStates へ入れる（履歴の写しは入れ替える前）
				auto before = std::vector{ EditorHistory::Capture(entity) };
				const std::string editTarget = editor_.UIEditTarget(world_, entity);
				std::unique_ptr<UIEditRedirect> stateScope = editor_.BeginUIEdit(world_, entity);
				UILayout::Rect start;
				UILayout::Find(world_, entity, rootWidth, start);
				UIEdit::DragOptions options;
				options.grid = args.value("grid", 0.0f);
				options.guides = args.value("guides", true);
				options.keepAspect = args.value("keepAspect", false);
				const std::vector<UIEdit::Guide> guides = UIEdit::Drag(world_, entity, start, handle, { args.value("dx", 0.0f), args.value("dy", 0.0f) }, options, rootWidth);
				UILayout::Rect now;
				UILayout::Find(world_, entity, rootWidth, now);
				if (stateScope) { stateScope->End(); }
				editor_.GetHistory().RecordModify((stateScope ? "Edit " + editTarget + " of " : "Move UI ") + entity.GetName(), std::move(before), world_);
				json guideList = json::array();
				for (const UIEdit::Guide& g : guides) { guideList.push_back({ { "vertical", g.vertical }, { "position", g.position } }); }
				json result = rectJson(now);
				result["guides"] = guideList;
				return result;
			});
		RemoteConsole::Register("ui.anchor",
			"set the anchors from a preset (same as the grid in the UIRect Inspector; undoable). args: {name, aspect?, x: left|center|right|stretch, y: top|middle|bottom|stretch, match?: also move the pivot and position (default false: keep the rectangle on the screen)}",
			[this, rootWidthOf, rectJson](const json& args, uint64_t) -> Result {
				Entity& entity = FindEntity(world_, args);
				const int x = UIEdit::AnchorIndexFromName(args.at("x").get<std::string>(), false);
				const int y = UIEdit::AnchorIndexFromName(args.at("y").get<std::string>(), true);
				if (x < 0 || y < 0) { throw std::runtime_error("x must be left / center / right / stretch and y top / middle / bottom / stretch"); }
				auto before = std::vector{ EditorHistory::Capture(entity) };
				if (!UIEdit::ApplyAnchorPreset(world_, entity, x, y, args.value("match", false), rootWidthOf(args))) {
					throw std::runtime_error(entity.GetName() + " has no UIRect");
				}
				editor_.GetHistory().RecordModify("Anchor " + entity.GetName(), std::move(before), world_);
				UILayout::Rect now;
				UILayout::Find(world_, entity, rootWidthOf(args), now);
				json result = EntityToJson(entity);
				result["rect"] = rectJson(now);
				return result;
			});
		RemoteConsole::Register("ui.create",
			"create a UI from a template (same as Hierarchy's + UI; undoable). args: {kind: panel|image|text|button|gauge, parent?: name of a UI} -> the created entities (parent first)",
			[this](const json& args, uint64_t) -> Result {
				UIEdit::Template kind;
				if (!UIEdit::TemplateFromName(args.at("kind").get<std::string>(), kind)) { throw std::runtime_error("kind must be panel / image / text / button / gauge"); }
				Entity* parent = args.contains("parent") ? world_.FindByName(args["parent"].get<std::string>()) : nullptr;
				if (args.contains("parent") && !parent) { throw std::runtime_error("parent not found: " + args["parent"].dump()); }
				std::vector<Entity*> created = UIEdit::Create(world_, kind, parent);
				std::vector<EntityId> ids;
				json names = json::array();
				for (Entity* e : created) { ids.push_back(e->GetId()); names.push_back(e->GetName()); }
				editor_.GetHistory().RecordCreate("Create " + created.front()->GetName(), world_, ids);
				editor_.Select(ids.front());
				return json{ { "created", names } };
			});
		RemoteConsole::Register("ui.view",
			"the UI panel's view (Debug draws it). args: {aspect?: index of the presets (0 = window, 1 = 16:9, 2 = 16:10, 3 = 4:3, 4 = 21:9, 5 = 9:16), zoom?, pan?: [x, y], background?: color|game, color?: [r,g,b,a], snapGrid?, grid?} (omit to read)",
			[this](const json& args, uint64_t) -> Result {
				SceneEditor::UIView& view = editor_.GetUIView();
				if (args.contains("aspect")) {
					const int aspect = args["aspect"].get<int>();
					if (aspect < 0 || aspect >= static_cast<int>(SceneEditor::UIAspects().size())) { throw std::runtime_error("aspect index out of range"); }
					view.aspect = aspect;
				}
				if (args.contains("zoom")) { view.zoom = (std::clamp)(args["zoom"].get<float>(), 0.1f, 16.0f); }
				if (args.contains("pan")) { view.pan = { args["pan"].at(0).get<float>(), args["pan"].at(1).get<float>() }; }
				if (args.contains("background")) {
					const std::string background = args["background"].get<std::string>();
					if (background != "color" && background != "game") { throw std::runtime_error("background must be color or game"); }
					view.gameBackground = background == "game";
				}
				if (args.contains("color")) { const json& c = args["color"]; view.color = { c.at(0).get<float>(), c.at(1).get<float>(), c.at(2).get<float>(), c.at(3).get<float>() }; }
				if (args.contains("snapGrid")) { view.snapGrid = args["snapGrid"].get<bool>(); }
				if (args.contains("grid")) { view.grid = args["grid"].get<float>(); }
				return json{ { "aspect", SceneEditor::UIAspects()[view.aspect].first }, { "rootWidth", editor_.UIRootWidth() }, { "zoom", view.zoom },
					{ "pan", { view.pan.x, view.pan.y } }, { "background", view.gameBackground ? "game" : "color" }, { "snapGrid", view.snapGrid }, { "grid", view.grid },
					{ "drawn", editor_.UIPreviewDrawn() } };
			});

		// --- カメラ（docs/design/camera.md） ---
		RemoteConsole::Register("camera.state",
			"the game camera being used (chosen by priority; with CameraZone overrides), its shown pose (blend and shake applied), the blend progress, the shake amount, and each camera's priority / CameraFollow state (yaw, pitch, distance, hitWall)",
			[this](const json&, uint64_t) -> Result {
				const Entity* usedEntity = nullptr;
				const CameraComponent* used = CameraRig::Used(world_, &usedEntity);
				json result = { { "used", usedEntity ? json(usedEntity->GetName()) : json(nullptr) }, { "shake", CameraRig::ShakeAmount() } };
				if (used) {
					const MyMath::Matrix4x4 w = MyMath::Inverse(used->runtime.view);
					result["position"] = { w.m[3][0], w.m[3][1], w.m[3][2] };
					result["forward"] = { w.m[2][0], w.m[2][1], w.m[2][2] };
					result["fov"] = used->runtime.fovDegrees;
				}
				const CameraSystem::BlendState& blend = CameraSystem::GetBlendState();
				result["blend"] = { { "elapsed", blend.elapsed }, { "duration", blend.duration } };
				json cameras = json::object();
				world_.ForEach<CameraComponent>([&](Entity& e, CameraComponent& c) {
					json item = { { "active", c.active }, { "priority", c.runtime.effectivePriority }, { "used", c.runtime.used } };
					if (const CameraFollowComponent* f = e.Get<CameraFollowComponent>()) {
						item["follow"] = { { "yaw", f->runtime.yaw }, { "pitch", f->runtime.pitch }, { "distance", f->runtime.distance }, { "hitWall", f->runtime.hitWall },
							{ "pivot", { f->runtime.pivot.x, f->runtime.pivot.y, f->runtime.pivot.z } } };
					}
					cameras[e.GetName()] = item;
				});
				result["cameras"] = cameras;
				return result;
			});
		RemoteConsole::Register("camera.shake",
			"shake the game camera like C# Camera.Shake (strength 0..1, added up to 1; fades over seconds on real time, so it shakes during hit stop too). args: {strength, seconds}",
			[](const json& args, uint64_t) -> Result {
				CameraRig::Shake(args.at("strength").get<float>(), args.value("seconds", 0.3f));
				return json{ { "shake", CameraRig::ShakeAmount() } };
			});

		// --- キャラの体 ---
		RemoteConsole::Register("character.state",
			"runtime state of a CharacterBody (not saved) and setup mistakes the Inspector warns about (check: noCollider, notSolid, noSolidObstacle, footBelowOrigin). args: {name} or {id}",
			[this](const json& args, uint64_t) -> Result {
				Entity& entity = FindEntity(world_, args);
				const CharacterBodyComponent* body = entity.Get<CharacterBodyComponent>();
				if (!body) { throw std::runtime_error(entity.GetName() + " has no CharacterBody"); }
				const auto& rt = body->runtime;
				const CharacterBodyComponent::Diagnosis d = CharacterBodyComponent::Diagnose(world_, entity);
				return json{
					{ "name", entity.GetName() }, { "grounded", rt.grounded },
					{ "velocity", { rt.velocity.x, rt.velocity.y, rt.velocity.z } },
					{ "groundNormal", { rt.groundNormal.x, rt.groundNormal.y, rt.groundNormal.z } },
					{ "check", {
						{ "noCollider", d.noCollider }, { "notSolid", d.notSolid }, { "noSolidObstacle", d.noSolidObstacle },
						{ "footBelowOrigin", d.footBelowOrigin }, { "suggestedCenterY", d.suggestedCenterY },
					} },
				};
			});
	}

	// ===== 命令を外す =====
	void EcsScene::UnregisterRemoteCommands() {
		// 外したシーンは GPU を待ってから壊れる。そのときには次のシーンが同じ名前で載せているので、外すのは1回だけ
		if (!commandsRegistered_) { return; }
		commandsRegistered_ = false;
		for (const char* name : kCommandNames) { RemoteConsole::Unregister(name); }
	}
}
