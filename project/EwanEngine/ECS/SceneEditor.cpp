#include "SceneEditor.h"
#include "Components.h"
#include "Hierarchy.h"
#include "Prefab.h"
#include "Registry.h"
#include "Collision/ColliderGizmo.h"
#include "Effects/EffectEditor.h"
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

	namespace {
		/// <summary>親と子・孫・プレハブの部品の番号（作ったものを履歴に残すとき）</summary>
		std::vector<EntityId> TreeIds(const World& world, Entity& root) {
			std::vector<EntityId> ids;
			for (const EditorHistory::Snapshot& s : EditorHistory::CaptureTree(world, root)) { ids.push_back(s.id); }
			return ids;
		}

		/// <summary>選んだ物と、その直接の子（名前を変えると子の parent も変わるので、一緒に写す）</summary>
		std::vector<EditorHistory::Snapshot> CaptureWithChildren(const World& world, const Entity& entity) {
			std::vector<EditorHistory::Snapshot> snapshots = { EditorHistory::Capture(entity) };
			for (Entity* child : Hierarchy::ChildrenOf(world, entity)) { snapshots.push_back(EditorHistory::Capture(*child)); }
			return snapshots;
		}
	}

	void SceneEditor::RequestDelete(World& world, EntityId id) {
		(void)world;
		pending_.push_back([this, id](World& w) {
			Entity* entity = w.Find(id);
			if (!entity) { return; }
			history_.RecordDelete("Delete " + entity->GetName(), EditorHistory::CaptureTree(w, *entity));
			Prefab::DestroyTree(w, id);
		});
	}

	Entity* SceneEditor::Place(World& world, const AssetBrowser::Asset& asset, bool record) {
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
		if (placed) {
			selected_ = placed->GetId();
			if (record) { history_.RecordCreate("Place " + placed->GetName(), world, TreeIds(world, *placed)); }
		}
		return placed;
	}

	void SceneEditor::DrawImGui(World& world, const char* scenePath, const std::vector<std::string>& systemNames, const Callbacks& callbacks) {
#ifdef USE_IMGUI
		// ImGui のフォントは日本語を持っていないので、表示は ASCII で

		// Ctrl+Z / Ctrl+Y（Ctrl+Shift+Z）: 元に戻す / やり直す。文字を打っている間は ImGui の文字の取り消しに任せる
		// 部品を外す・消す・作るがあるので、実際に戻すのは次の更新の頭（ApplyPending）
		// エフェクトエディタの窓に触っている間は、エフェクトの元に戻すが効く
		if (!ImGui::GetIO().WantTextInput && !EffectEditor::HasFocus()) {
			if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z)) { RequestUndo(); }
			if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y) || ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z)) { RequestRedo(); }
			// 再生・停止（Unity と同じキー）。持ち帰りは Ctrl+K（K だけだと、再生中のゲームのキーとぶつかる）
			if (playMode_) {
				if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_P)) {
					if (playMode_->InPlay()) { playMode_->RequestStop(); } else { playMode_->RequestPlay(); }
				}
				if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_P)) {
					if (playMode_->IsPaused()) { playMode_->RequestPlay(); } else { playMode_->Pause(); }
				}
				if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_P)) { playMode_->Step(); }
				if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_K)) { playMode_->KeepTransforms(world, { selected_ }); }
			}
		}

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
			.saveAsPrefab = [this, &world](EntityId id) {
				if (Entity* entity = world.Find(id)) {
					// 戻すと「プレハブにつながる前」に戻る（書いたファイルは残る）
					auto before = EditorHistory::CaptureTree(world, *entity);
					Prefab::SaveAsPrefab(world, *entity);
					history_.RecordModify("Save prefab " + entity->GetName(), std::move(before), world);
				}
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
		// 再生中は保存しない（走った後の位置・出た物が焼かれる）
		ImGui::BeginDisabled(playMode_ && playMode_->InPlay());
		if (ImGui::Button("Save") && callbacks.save) { callbacks.save(); }
		ImGui::EndDisabled();
		if (playMode_ && playMode_->InPlay()) { ImGui::SetItemTooltip("Stop Play before saving"); }
		ImGui::SameLine();
		if (ImGui::Button("Reload") && callbacks.reload) { callbacks.reload(); }
		ImGui::SetItemTooltip("Discard unsaved changes and read the file again");
		ImGui::SameLine();
		if (ImGui::Button("+ Entity")) {
			// 作るのはすぐでよい（GPU の物はまだ何も持っていない）
			Entity& entity = world.Create(Prefab::UniqueName(world, "Entity"));
			entity.Add<TransformComponent>();
			selected_ = entity.GetId();
			history_.RecordCreate("Create " + entity.GetName(), world, { entity.GetId() });
		}
		ImGui::SameLine();
		ImGui::Checkbox("Colliders", &ColliderGizmoSystem::visible);
		ImGui::SetItemTooltip("Draw Collider shapes as lines (needs \"ColliderGizmo\" in systems)\nred = touching, green = solid, cyan = trigger");
		// 元に戻す / やり直す（次に戻す手順の名前を出す）
		ImGui::BeginDisabled(!history_.CanUndo());
		if (ImGui::Button("Undo")) { RequestUndo(); }
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("Ctrl+Z  %s", history_.UndoLabel().c_str());
		ImGui::SameLine();
		ImGui::BeginDisabled(!history_.CanRedo());
		if (ImGui::Button("Redo")) { RequestRedo(); }
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("Ctrl+Y / Ctrl+Shift+Z  %s", history_.RedoLabel().c_str());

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
				if (Entity* dragged = world.Find(*static_cast<const EntityId*>(payload->Data))) {
					auto before = std::vector{ EditorHistory::Capture(*dragged) };
					Hierarchy::SetParent(world, *dragged, nullptr);
					history_.RecordModify("Unparent " + dragged->GetName(), std::move(before), world);
				}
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
				if (dragged && !Hierarchy::IsSelfOrAncestor(world, *dragged, entity)) {
					auto before = std::vector{ EditorHistory::Capture(*dragged) };
					Hierarchy::SetParent(world, *dragged, &entity);
					history_.RecordModify("Parent " + dragged->GetName() + " to " + entity.GetName(), std::move(before), world);
				}
			}
			// アセット: 置いてから、この子にする（履歴は「子にした後」をまとめて1つの「作った」に）
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(EditorDragDrop::kAsset)) {
				const auto* asset = static_cast<const EditorDragDrop::AssetPayload*>(payload->Data);
				if (Entity* placed = Place(world, { asset->kind, asset->reference, asset->reference }, false)) {
					Hierarchy::SetParent(world, *placed, &entity);
					history_.RecordCreate("Place " + placed->GetName(), world, TreeIds(world, *placed));
				}
			}
			ImGui::EndDragDropTarget();
		}

		if (ImGui::BeginPopupContextItem()) {
			selected_ = id;
			if (ImGui::MenuItem("Create child")) {
				Entity& child = world.Create(Prefab::UniqueName(world, "Entity"));
				child.Add<TransformComponent>().parent = entity.GetName();
				selected_ = child.GetId();
				history_.RecordCreate("Create " + child.GetName(), world, { child.GetId() });
			}
			const TransformComponent* t = entity.Get<TransformComponent>();
			if (ImGui::MenuItem("Unparent", nullptr, false, t && !t->parent.empty())) {
				auto before = std::vector{ EditorHistory::Capture(entity) };
				Hierarchy::SetParent(world, entity, nullptr);
				history_.RecordModify("Unparent " + entity.GetName(), std::move(before), world);
			}
			if (ImGui::MenuItem("Save as prefab")) {
				auto before = EditorHistory::CaptureTree(world, entity);
				Prefab::SaveAsPrefab(world, entity);
				history_.RecordModify("Save prefab " + entity.GetName(), std::move(before), world);
				assets_.Refresh();
			}
			ImGui::Separator();
			if (ImGui::MenuItem("Delete")) { RequestDelete(world, id); }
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
			inspectorEditing_ = false;
			return;
		}
		// 元に戻すための写し。いじり始めた瞬間には値がもう変わっているので、いじっていない間は「描く前」の写しを毎回取っておく
		// （選んだ物と直接の子。名前を変えると子の parent も変わるため）
		if (inspectorEditing_ && (inspectorBefore_.empty() || inspectorBefore_[0].id != entity->GetId())) { inspectorEditing_ = false; }
		const std::vector<EditorHistory::Snapshot> frameBefore = inspectorEditing_ ? std::vector<EditorHistory::Snapshot>{} : CaptureWithChildren(world, *entity);
		// 消す・部品を外すボタンを押したフレーム（それ自体は予約した側で履歴に残すので、ここでは残さない）
		bool structuralClick = false;

		char name[128] = {};
		entity->GetName().copy(name, sizeof(name) - 1);
		if (ImGui::InputText("Name", name, sizeof(name))) {
			// 子は親を名前で指しているので、子の parent も一緒に書き換える
			Hierarchy::Rename(world, *entity, name);
		}
		ImGui::SameLine();
		if (ImGui::Button("Delete")) {
			// 子・孫とプレハブの部品もまとめて
			RequestDelete(world, entity->GetId());
			structuralClick = true;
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
				structuralClick = true;
				const EntityId id = entity->GetId();
				const std::string typeName = label;
				pending_.push_back([this, id, type, typeName](World& w) {
					if (Entity* e = w.Find(id)) {
						auto before = std::vector{ EditorHistory::Capture(*e) };
						e->RemoveRaw(type);
						history_.RecordModify("Remove " + typeName + " from " + e->GetName(), std::move(before), w);
					}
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
				structuralClick = true;
				const EntityId id = entity->GetId();
				const std::string typeName = unregistered[i].first;
				pending_.push_back([this, id, typeName](World& w) {
					if (Entity* e = w.Find(id)) {
						auto before = std::vector{ EditorHistory::Capture(*e) };
						std::erase_if(e->GetUnregistered(), [&](const auto& p) { return p.first == typeName; });
						history_.RecordModify("Remove " + typeName + " from " + e->GetName(), std::move(before), w);
					}
				});
			}
			ImGui::PopID();
		}

		if (ImGui::BeginCombo("##add", "+ Component")) {
			for (const ComponentRegistry::Info& info : ComponentRegistry::GetAll()) {
				if (entity->GetRaw(info.id)) { continue; }
				if (ImGui::Selectable(info.name.c_str())) {
					// 足すのもすぐでよい。GPU の物は次の更新でシステムが作る（履歴は下の「描く前と後を比べる」が拾う）
					entity->AddRaw(info.id, info.create());
				}
			}
			ImGui::EndCombo();
		}

		// ---- 元に戻すための履歴 ----
		// Inspector の欄をいじっている間（ドラッグ・文字を打つ）は1つの手順にまとめ、離したときに残す。
		// 1フレームで終わる変更（チェック・一覧から選ぶ・部品を足す）は、描く前と後を比べて、変わっていればすぐ残す
		ImGuiContext& g = *ImGui::GetCurrentContext();
		const bool activeHere = !structuralClick && g.ActiveId != 0 && g.ActiveIdWindow && g.ActiveIdWindow->RootWindow == ImGui::GetCurrentWindow()->RootWindow;
		if (activeHere && !inspectorEditing_) {
			inspectorEditing_ = true;
			inspectorBefore_ = frameBefore;
		} else if (!activeHere && inspectorEditing_) {
			inspectorEditing_ = false;
			history_.RecordModify("Edit " + entity->GetName(), std::move(inspectorBefore_), world);
			inspectorBefore_.clear();
		} else if (!activeHere && !structuralClick && !frameBefore.empty()) {
			history_.RecordModify("Edit " + entity->GetName(), frameBefore, world);
		}
#else
		(void)world;
#endif
	}
}
