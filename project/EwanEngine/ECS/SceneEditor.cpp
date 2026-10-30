#include "SceneEditor.h"
#include "Prefab.h"
#include "Registry.h"
#include "Collision/ColliderGizmo.h"

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

namespace EwanEngine {

	void SceneEditor::ApplyPending(World& world) {
		for (auto& action : pending_) {
			action(world);
		}
		pending_.clear();
	}

	void SceneEditor::DrawImGui(World& world, const char* scenePath, const std::vector<std::string>& systemNames, const Callbacks& callbacks) {
#ifdef USE_IMGUI
		// ImGui のフォントは日本語を持っていないので、表示は ASCII で
		ImGui::Begin("ECS");
		ImGui::TextDisabled("%s", scenePath);
		if (ImGui::Button("Save") && callbacks.save) { callbacks.save(); }
		ImGui::SameLine();
		if (ImGui::Button("Reload") && callbacks.reload) { callbacks.reload(); }
		ImGui::SetItemTooltip("Discard unsaved changes and read the file again");
		ImGui::SameLine();
		ImGui::Checkbox("Show colliders", &ColliderGizmoSystem::visible);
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

		ImGui::SeparatorText("Entities");
		DrawEntityList(world);
		ImGui::SeparatorText("Inspector");
		DrawInspector(world);
		ImGui::End();
#else
		(void)world; (void)scenePath; (void)systemNames; (void)callbacks;
#endif
	}

	void SceneEditor::DrawEntityList(World& world) {
#ifdef USE_IMGUI
		if (ImGui::Button("+ Entity")) {
			// 作るのはすぐでよい（GPU の物はまだ何も持っていない）
			selected_ = world.Create("Entity").GetId();
		}
		ImGui::BeginChild("EntityList", ImVec2(0, 150), ImGuiChildFlags_Borders);
		for (const auto& entity : world.GetEntities()) {
			ImGui::PushID(static_cast<int>(entity->GetId()));
			if (ImGui::Selectable(entity->GetName().c_str(), selected_ == entity->GetId())) {
				selected_ = entity->GetId();
			}
			ImGui::PopID();
		}
		ImGui::EndChild();
#else
		(void)world;
#endif
	}

	void SceneEditor::DrawInspector(World& world) {
#ifdef USE_IMGUI
		Entity* entity = world.Find(selected_);
		if (!entity) {
			ImGui::TextDisabled("(select an entity)");
			return;
		}

		char name[128] = {};
		entity->GetName().copy(name, sizeof(name) - 1);
		if (ImGui::InputText("Name", name, sizeof(name))) {
			entity->SetName(name);
		}
		ImGui::SameLine();
		if (ImGui::Button("Delete")) {
			// 子・孫とプレハブの部品もまとめて
			const EntityId id = entity->GetId();
			pending_.push_back([id](World& w) { Prefab::DestroyTree(w, id); });
		}
		if (const Entity::PrefabLink& link = entity->GetPrefabLink(); !link.prefab.empty()) {
			if (entity->IsPrefabRoot()) {
				ImGui::TextDisabled("prefab: %s (saved as differences from the prefab)", link.prefab.c_str());
			} else {
				ImGui::TextDisabled("part of prefab %s as \"%s\" (saved in the root's \"children\")", link.prefab.c_str(), link.localName.c_str());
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
