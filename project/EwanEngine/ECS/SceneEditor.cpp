#include "SceneEditor.h"
#include "Components.h"
#include "Hierarchy.h"
#include "Prefab.h"
#include "Registry.h"
#include "Collision/ColliderGizmo.h"
#include <algorithm>

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#include "externals/imgui/imgui_internal.h"
#endif

using MyMath::Vector3;

namespace EwanEngine {

	namespace {
#ifdef USE_IMGUI
		/// <summary>
		/// 初めて出すパネル（imgui.ini に配置が無い）を、"Engine" パネルと同じ場所にタブで重ねる。
		/// 保存された配置があれば何もしない（ユーザーが並べた配置を崩さない）
		/// </summary>
		void DockWithEngineOnFirstUse(const char* name) {
			if (ImGui::FindWindowByName(name) || ImGui::FindWindowSettingsByID(ImHashStr(name))) { return; }
			ImGuiWindow* engine = ImGui::FindWindowByName("Engine");
			if (engine && engine->DockId != 0) { ImGui::SetNextWindowDockID(engine->DockId, ImGuiCond_Always); }
		}

		const ImVec4 kPrefabColor = { 0.55f, 0.8f, 1.0f, 1.0f };
#endif

		/// <summary>active なカメラが見ている地面（y = 0）の点。地面を見ていなければ 10 先の真下。カメラが無ければ原点</summary>
		Vector3 LookPoint(World& world) {
			Vector3 point = { 0.0f, 0.0f, 0.0f };
			bool found = false;
			world.ForEach<CameraComponent, TransformComponent>([&](Entity&, CameraComponent& camera, TransformComponent& transform) {
				if (found || !camera.active || !camera.runtime.valid) { return; }
				found = true;
				const auto& m = transform.runtime.world.m;
				const Vector3 forward = MyMath::Normalize(Vector3{ m[2][0], m[2][1], m[2][2] }); // ローカルの +Z（行ベクトルの流儀で3行目）
				const Vector3 eye = camera.runtime.position;
				const float distance = forward.y < -0.05f ? (std::min)(-eye.y / forward.y, 50.0f) : 10.0f;
				point = eye + forward * distance;
				point.y = 0.0f;
			});
			return point;
		}
	}

	void SceneEditor::ApplyPending(World& world) {
		for (auto& action : pending_) {
			action(world);
		}
		pending_.clear();
	}

	Entity* SceneEditor::Place(World& world, const AssetBrowser::Asset& asset) {
		const Vector3 point = LookPoint(world);
		Entity* placed = nullptr;
		if (asset.kind == EditorDragDrop::AssetKind::Prefab) {
			placed = Prefab::Instantiate(world, asset.reference);
			// 高さはプレハブのまま（地面からの浮かせ方はプレハブが決めている）。横だけカメラが見ている所へ
			if (TransformComponent* t = placed ? placed->Get<TransformComponent>() : nullptr) {
				t->position.x = point.x;
				t->position.z = point.z;
			}
		} else if (asset.kind == EditorDragDrop::AssetKind::Model) {
			std::string name = asset.reference;
			if (name.starts_with("engine:")) { name = name.substr(7); }
			placed = &world.Create(Prefab::UniqueName(world, name));
			placed->Add<TransformComponent>().position = point;
			placed->Add<MeshRendererComponent>().model = asset.reference;
		}
		if (placed) { selected_ = placed->GetId(); }
		return placed;
	}

	void SceneEditor::DrawImGui(World& world, const char* scenePath, const std::vector<std::string>& systemNames, const Callbacks& callbacks) {
#ifdef USE_IMGUI
		// ImGui のフォントは日本語を持っていないので、表示は ASCII で
		DockWithEngineOnFirstUse("Hierarchy");
		ImGui::Begin("Hierarchy");
		DrawHierarchy(world, scenePath, systemNames, callbacks);
		ImGui::End();

		DockWithEngineOnFirstUse("Inspector");
		ImGui::Begin("Inspector");
		DrawInspector(world);
		ImGui::End();

		DockWithEngineOnFirstUse("Assets");
		ImGui::Begin("Assets");
		assets_.Draw({
			.place = [this, &world](const AssetBrowser::Asset& asset) { Place(world, asset); },
			.openScene = [&callbacks](const std::string& path) { if (callbacks.open) { callbacks.open(path); } },
			.saveAsPrefab = [&world](EntityId id) {
				if (Entity* entity = world.Find(id)) { Prefab::SaveAsPrefab(world, *entity); }
			},
		});
		ImGui::End();

		if (!focusRequest_.empty()) {
			ImGui::SetWindowFocus(focusRequest_.c_str());
			focusRequest_.clear();
		}
#else
		(void)world; (void)scenePath; (void)systemNames; (void)callbacks;
#endif
	}

	void SceneEditor::DrawHierarchy(World& world, const char* scenePath, const std::vector<std::string>& systemNames, const Callbacks& callbacks) {
#ifdef USE_IMGUI
		ImGui::TextDisabled("%s", scenePath);
		if (ImGui::Button("Save") && callbacks.save) { callbacks.save(); }
		ImGui::SameLine();
		if (ImGui::Button("Reload") && callbacks.reload) { callbacks.reload(); }
		ImGui::SetItemTooltip("Discard unsaved changes and read the file again");
		ImGui::SameLine();
		if (ImGui::Button("+ Entity")) {
			// 作るのはすぐでよい（GPU の物はまだ何も持っていない）
			Entity& entity = world.Create(Prefab::UniqueName(world, "Entity"));
			entity.Add<TransformComponent>();
			selected_ = entity.GetId();
		}
		ImGui::SameLine();
		ImGui::Checkbox("Colliders", &ColliderGizmoSystem::visible);
		ImGui::SetItemTooltip("Draw Collider shapes as lines (needs \"ColliderGizmo\" in systems)\nred = touching, green = solid, cyan = trigger");

		if (ImGui::CollapsingHeader("Systems (update order)")) {
			for (size_t i = 0; i < systemNames.size(); ++i) {
				if (SystemRegistry::FindByName(systemNames[i])) {
					ImGui::BulletText("%zu. %s", i + 1, systemNames[i].c_str());
				} else {
					// 登録されていない名前。動かないが、保存では消さない
					ImGui::BulletText("%zu. %s (not registered)", i + 1, systemNames[i].c_str());
				}
			}
		}
		ImGui::Separator();

		// 根: 親が無いか、親の名前が見つからないもの。木は名前で親を辿って作る
		std::vector<Entity*> roots;
		for (const auto& entity : world.GetEntities()) {
			const TransformComponent* t = entity->Get<TransformComponent>();
			if (!t || t->parent.empty() || !world.FindByName(t->parent)) { roots.push_back(entity.get()); }
		}
		for (Entity* root : roots) { DrawHierarchyNode(world, *root); }

		// 木の下の空いた所: エンティティを落とすと親から外す、アセットを落とすと根に置く
		const ImVec2 rest = ImGui::GetContentRegionAvail();
		ImGui::Dummy(ImVec2((std::max)(rest.x, 1.0f), (std::max)(rest.y, 40.0f)));
		if (ImGui::BeginDragDropTarget()) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(EditorDragDrop::kEntity)) {
				if (Entity* dragged = world.Find(*static_cast<const EntityId*>(payload->Data))) { Hierarchy::SetParent(world, *dragged, nullptr); }
			}
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(EditorDragDrop::kAsset)) {
				const auto* asset = static_cast<const EditorDragDrop::AssetPayload*>(payload->Data);
				Place(world, { asset->kind, asset->reference, asset->reference });
			}
			ImGui::EndDragDropTarget();
		}
#else
		(void)world; (void)scenePath; (void)systemNames; (void)callbacks;
#endif
	}

	void SceneEditor::DrawHierarchyNode(World& world, Entity& entity) {
#ifdef USE_IMGUI
		const std::vector<Entity*> children = Hierarchy::ChildrenOf(world, entity);
		const EntityId id = entity.GetId();
		ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick
			| ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen;
		if (children.empty()) { flags |= ImGuiTreeNodeFlags_Leaf; }
		if (selected_ == id) { flags |= ImGuiTreeNodeFlags_Selected; }

		// プレハブから出たものは色を変える（Unity と同じ）
		const bool fromPrefab = !entity.GetPrefabLink().prefab.empty();
		if (fromPrefab) { ImGui::PushStyleColor(ImGuiCol_Text, kPrefabColor); }
		const bool open = ImGui::TreeNodeEx(reinterpret_cast<void*>(static_cast<uintptr_t>(id)), flags, "%s", entity.GetName().c_str());
		if (fromPrefab) { ImGui::PopStyleColor(); }
		if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) { selected_ = id; }

		if (ImGui::BeginDragDropSource()) {
			ImGui::SetDragDropPayload(EditorDragDrop::kEntity, &id, sizeof(id));
			ImGui::Text("%s", entity.GetName().c_str());
			ImGui::EndDragDropSource();
		}
		if (ImGui::BeginDragDropTarget()) {
			// エンティティ: この子にする（自分や自分の子孫の下には入れない）
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(EditorDragDrop::kEntity)) {
				Entity* dragged = world.Find(*static_cast<const EntityId*>(payload->Data));
				if (dragged && !Hierarchy::IsSelfOrAncestor(world, *dragged, entity)) { Hierarchy::SetParent(world, *dragged, &entity); }
			}
			// アセット: 置いてから、この子にする
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(EditorDragDrop::kAsset)) {
				const auto* asset = static_cast<const EditorDragDrop::AssetPayload*>(payload->Data);
				if (Entity* placed = Place(world, { asset->kind, asset->reference, asset->reference })) { Hierarchy::SetParent(world, *placed, &entity); }
			}
			ImGui::EndDragDropTarget();
		}

		if (ImGui::BeginPopupContextItem()) {
			selected_ = id;
			if (ImGui::MenuItem("Create child")) {
				Entity& child = world.Create(Prefab::UniqueName(world, "Entity"));
				child.Add<TransformComponent>().parent = entity.GetName();
				selected_ = child.GetId();
			}
			const TransformComponent* t = entity.Get<TransformComponent>();
			if (ImGui::MenuItem("Unparent", nullptr, false, t && !t->parent.empty())) { Hierarchy::SetParent(world, entity, nullptr); }
			if (ImGui::MenuItem("Save as prefab")) {
				Prefab::SaveAsPrefab(world, entity);
				assets_.Refresh();
			}
			ImGui::Separator();
			if (ImGui::MenuItem("Delete")) {
				pending_.push_back([id](World& w) { Prefab::DestroyTree(w, id); });
			}
			ImGui::EndPopup();
		}

		if (open && !children.empty()) {
			for (Entity* child : children) { DrawHierarchyNode(world, *child); }
		}
		if (open) { ImGui::TreePop(); }
#else
		(void)world; (void)entity;
#endif
	}

	void SceneEditor::DrawInspector(World& world) {
#ifdef USE_IMGUI
		Entity* entity = world.Find(selected_);
		if (!entity) {
			ImGui::TextDisabled("(select an entity in Hierarchy)");
			return;
		}

		char name[128] = {};
		entity->GetName().copy(name, sizeof(name) - 1);
		if (ImGui::InputText("Name", name, sizeof(name))) {
			// 子は親を名前で指しているので、子の parent も一緒に書き換える
			Hierarchy::Rename(world, *entity, name);
		}
		ImGui::SameLine();
		if (ImGui::Button("Delete")) {
			// 子・孫とプレハブの部品もまとめて
			const EntityId id = entity->GetId();
			pending_.push_back([id](World& w) { Prefab::DestroyTree(w, id); });
		}
		if (const Entity::PrefabLink& link = entity->GetPrefabLink(); !link.prefab.empty()) {
			if (entity->IsPrefabRoot()) {
				ImGui::TextColored(kPrefabColor, "prefab: %s", link.prefab.c_str());
				ImGui::SetItemTooltip("Saved in the scene as differences from resources/prefabs/%s.json", link.prefab.c_str());
			} else {
				ImGui::TextColored(kPrefabColor, "part of prefab %s as \"%s\"", link.prefab.c_str(), link.localName.c_str());
				ImGui::SetItemTooltip("Not saved by itself; its differences go into the root's \"children\"");
			}
		}

		// 並びをコピーして回す（Remove の予約はここでは配列を変えないが、念のため）
		const std::vector<ComponentTypeId> types = entity->GetComponentTypes();
		for (ComponentTypeId type : types) {
			const ComponentRegistry::Info* info = ComponentRegistry::FindById(type);
			const char* label = info ? info->name.c_str() : "(unregistered)";
			ImGui::PushID(label);
			const bool open = ImGui::CollapsingHeader(label, ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_AllowOverlap);
			ImGui::SameLine(ImGui::GetContentRegionAvail().x - 50.0f);
			if (ImGui::SmallButton("Remove")) {
				const EntityId id = entity->GetId();
				pending_.push_back([id, type](World& w) {
					if (Entity* e = w.Find(id)) { e->RemoveRaw(type); }
				});
			}
			if (open) {
				entity->GetRaw(type)->Inspect();
			}
			ImGui::PopID();
		}

		// 登録されていない部品。中身は読んだまま持っているだけ（保存で書き戻す）。いらなければ外せる
		auto& unregistered = entity->GetUnregistered();
		for (size_t i = 0; i < unregistered.size(); ++i) {
			ImGui::PushID(static_cast<int>(i) + 10000);
			ImGui::TextDisabled("%s (not registered)", unregistered[i].first.c_str());
			ImGui::SetItemTooltip("%s", unregistered[i].second.dump(2).c_str());
			ImGui::SameLine(ImGui::GetContentRegionAvail().x - 50.0f);
			if (ImGui::SmallButton("Remove")) {
				const EntityId id = entity->GetId();
				const std::string typeName = unregistered[i].first;
				pending_.push_back([id, typeName](World& w) {
					if (Entity* e = w.Find(id)) {
						std::erase_if(e->GetUnregistered(), [&](const auto& p) { return p.first == typeName; });
					}
				});
			}
			ImGui::PopID();
		}

		if (ImGui::BeginCombo("##add", "+ Component")) {
			for (const ComponentRegistry::Info& info : ComponentRegistry::GetAll()) {
				if (entity->GetRaw(info.id)) { continue; }
				if (ImGui::Selectable(info.name.c_str())) {
					// 足すのもすぐでよい。GPU の物は次の更新でシステムが作る
					entity->AddRaw(info.id, info.create());
				}
			}
			ImGui::EndCombo();
		}
#else
		(void)world;
#endif
	}
}
