#include "SceneEditor.h"

#include <algorithm>
#include <array>
#include <optional>

#include "Base/Logger.h"
#include "Scripting/ScriptFiles.h"
#include "Scripting/ScriptHost.h"
#include "Components.h"
#include "CameraRig.h"
#include "Hierarchy.h"
#include "UI/UIComponents.h"
#include "UI/UIStates.h"
#include "Prefab.h"
#include "Registry.h"
#include "Collision/ColliderGizmo.h"
#include "Effects/EffectEditor.h"
#include "EditorLabels.h"
#include "InspectContext.h"
#include "EditorView.h"
#include "Base/WinApp.h"
#include "Debug/CommandPalette.h"
#include "Debug/EditorPanels.h"

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#include "externals/imgui/imgui_internal.h"
#endif

using MyMath::Vector3;

namespace EwanEngine {

	//=============================================================================
	// 内部の道具（パネルの置き場所・置く場所）
	//=============================================================================


	namespace {
#ifdef USE_IMGUI
		// ===== 初めて出すパネルを Engine パネルに重ねる =====
		/// <summary>
		/// 初めて出すパネル（imgui.ini に配置が無い）を、"Engine" パネルと同じ場所にタブで重ねる。
		/// 保存された配置があれば何もしない（ユーザーが並べた配置を崩さない）
		/// </summary>
		void DockWithEngineOnFirstUse(const char* name) {
			if (ImGui::FindWindowByName(name) || ImGui::FindWindowSettingsByID(ImHashStr(name))) { return; }
			ImGuiWindow* engine = ImGui::FindWindowByName("Engine");
			if (engine && engine->DockId != 0) { ImGui::SetNextWindowDockID(engine->DockId, ImGuiCond_Always); }
		}

		const ImVec4 kPrefabColor = { 0.55f, 0.8f, 1.0f, 1.0f }; // プレハブから出た物の文字の色
#endif

		// ===== カメラが見ている地面の点 =====
		/// <summary>active なカメラが見ている地面（y = 0）の点。地面を見ていなければ 10 先の真下。カメラが無ければ原点</summary>
		Vector3 LookPoint(World& world) {
			Vector3 point = { 0.0f, 0.0f, 0.0f };
			if (const CameraComponent* used = CameraRig::Used(world)) {
				const CameraComponent& camera = *used;
				const MyMath::Matrix4x4 cameraWorld = MyMath::Inverse(camera.runtime.view);
				const auto& m = cameraWorld.m;
				const Vector3 forward = MyMath::Normalize(Vector3{ m[2][0], m[2][1], m[2][2] }); // ローカルの +Z（行ベクトルの流儀で3行目）
				const Vector3 eye = camera.runtime.position;
				const float distance = forward.y < -0.05f ? (std::min)(-eye.y / forward.y, 50.0f) : 10.0f;
				point = eye + forward * distance;
				point.y = 0.0f;
			}
			return point;
		}
	}

	//=============================================================================
	// 更新の頭
	//=============================================================================


	// ===== 予約した変更を当てる =====
	void SceneEditor::ApplyPending(World& world) {
		// --- 予約した変更 ---
		for (auto& action : pending_) {
			action(world);
		}
		pending_.clear();

		// --- 待っていたスクリプトを付ける ---
		// 新しいスクリプトが部品になったら付ける（ビルドと入れ替えは更新の頭で済んでいる）
		if (waitingScript_.empty()) { return; }
		const ComponentRegistry::Info* info = ComponentRegistry::FindByName(waitingScript_);
		if (!info) { return; }
		if (Entity* entity = world.FindByName(waitingEntity_)) {
			if (!entity->GetRaw(info->id)) {
				auto before = std::vector{ EditorHistory::Capture(*entity) };
				entity->AddRaw(info->id, info->create());
				history_.RecordModify("Add " + waitingScript_ + " to " + entity->GetName(), std::move(before), world);
			}
			// 入れ替えで番号が変わって選択が外れているので、選び直す
			selected_ = entity->GetId();
		} else {
			Log("[Script] " + waitingScript_ + " is ready, but entity " + waitingEntity_ + " is gone\n");
		}
		waitingScript_.clear();
		waitingEntity_.clear();
	}

	// ===== 新しいスクリプトを作り、できたら付ける =====
	bool SceneEditor::RequestNewScript(const std::string& entityName, const std::string& script, bool open, std::string* error) {
		if (!ScriptFiles::Create(script, error)) { return false; }
		waitingScript_ = script;
		waitingEntity_ = entityName;
		if (open) { ScriptFiles::Open(script); }
		return true;
	}

	//=============================================================================
	// 内部の道具（履歴に残す写し）
	//=============================================================================


	namespace {
		// ===== 木の全部の番号 =====
		/// <summary>親と子・孫・プレハブの部品の番号（作ったものを履歴に残すとき）</summary>
		std::vector<EntityId> TreeIds(const World& world, Entity& root) {
			std::vector<EntityId> ids;
			for (const EditorHistory::Snapshot& s : EditorHistory::CaptureTree(world, root)) { ids.push_back(s.id); }
			return ids;
		}

		// ===== 選んだ物と直接の子を写す =====
		/// <summary>選んだ物と、その直接の子（名前を変えると子の parent も変わるので、一緒に写す）</summary>
		std::vector<EditorHistory::Snapshot> CaptureWithChildren(const World& world, const Entity& entity) {
			std::vector<EditorHistory::Snapshot> snapshots = { EditorHistory::Capture(entity) };
			for (Entity* child : Hierarchy::ChildrenOf(world, entity)) { snapshots.push_back(EditorHistory::Capture(*child)); }
			return snapshots;
		}
	}

	//=============================================================================
	// 消す・置く
	//=============================================================================


	// ===== 消す予約（履歴に残してから） =====
	void SceneEditor::RequestDelete(World& world, EntityId id) {
		(void)world;
		pending_.push_back([this, id](World& w) {
			Entity* entity = w.Find(id);
			if (!entity) { return; }
			history_.RecordDelete("Delete " + entity->GetName(), EditorHistory::CaptureTree(w, *entity));
			Prefab::DestroyTree(w, id);
		});
	}

	// ===== アセットをカメラが見ている地面に置く =====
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

	//=============================================================================
	// エディタ（ImGui）
	//=============================================================================


	// ===== エディタのパネルを全部描く =====
	void SceneEditor::DrawImGui(World& world, const char* scenePath, const std::vector<std::string>& systemNames, const Callbacks& callbacks) {
#ifdef USE_IMGUI
		// 操作の言葉は日本語、データの名前（部品・キー）とパネルの名前は英語（docs/design/editor.md）

		// --- キーの操作 ---
		// Ctrl+Z / Ctrl+Y（Ctrl+Shift+Z）: 元に戻す / やり直す。文字を打っている間は ImGui の文字の取り消しに任せる
		// 部品を外す・消す・作るがあるので、実際に戻すのは次の更新の頭（ApplyPending）
		// エフェクトエディタの窓に触っている間は、エフェクトの元に戻すが効く
		// P だけでコマンドパレット（Ctrl+Shift+P はどこでも Application が見る）。
		// 文字を打っている間と、再生中（ゲームが P を使うかもしれない）は開かない。止めている間・一時停止中なら開く
		if (!ImGui::GetIO().WantTextInput && !CommandPalette::IsOpen() && ImGui::IsKeyChordPressed(ImGuiKey_P)) {
			// Debug ビューでもゲームはキーを読むので、ビューによらない
			const bool gameHasKeys = playMode_ && playMode_->InPlay() && !playMode_->IsPaused();
			if (!gameHasKeys) { CommandPalette::Open(); }
		}

		if (!ImGui::GetIO().WantTextInput && !EffectEditor::HasFocus()) {
			if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z)) { RequestUndo(); }
			if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y) || ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z)) { RequestRedo(); }
			// 再生・停止（Unity と同じキー）。持ち帰りは Ctrl+K（K だけだと、再生中のゲームのキーとぶつかる）
			if (playMode_) {
				if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_P)) {
					if (playMode_->InPlay()) { playMode_->RequestStop(); } else { playMode_->RequestPlay(); }
				}
				// 一時停止は Ctrl+Shift+Space（Ctrl+Shift+P はコマンドパレット。TomoEngine と同じ）
				if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Space)) {
					if (playMode_->IsPaused()) { playMode_->RequestPlay(); } else { playMode_->Pause(); }
				}
				if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_P)) { playMode_->Step(); }
				if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_K)) { playMode_->KeepTransforms(world, { selected_ }); }
			}
		}

		// 選んでいる物の当たり判定は、「当たり判定」のチェックが無くても線で出す
		ColliderGizmoSystem::selected = world.Find(selected_) ? selected_ : kInvalidEntity;

		// --- パネル ---
		DockWithEngineOnFirstUse("Hierarchy");
		if (EditorPanels::Begin("Hierarchy")) {
			DrawHierarchy(world, scenePath, systemNames, callbacks);
			ImGui::End();
		}

		DockWithEngineOnFirstUse("Inspector");
		if (EditorPanels::Begin("Inspector")) {
			DrawInspector(world);
			ImGui::End();
		}

		DockWithEngineOnFirstUse("Assets");
		if (EditorPanels::Begin("Assets")) {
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
		} else {
			// 閉じている間に落とされたファイルは取り込まない（開いたときに古い落とし物を取り込まないよう、ここで捨てる）
			if (!WinApp::GetInstance()->TakeDroppedFiles().empty()) { Log("[Assets] the Assets panel is closed; dropped files were not imported\n"); }
		}

		// UI パネル（UI だけの絵の上で選ぶ・動かす。SceneEditorUI.cpp）
		DockWithEngineOnFirstUse("UI");
		DrawUIPanel(world);

		if (!focusRequest_.empty()) {
			// 閉じていれば開いて前に出す（窓口の editor.focus）
			EditorPanels::Open(focusRequest_);
			focusRequest_.clear();
		}
#else
		(void)world; (void)scenePath; (void)systemNames; (void)callbacks;
#endif
	}

	// ===== Hierarchy パネル =====
	void SceneEditor::DrawHierarchy(World& world, const char* scenePath, const std::vector<std::string>& systemNames, const Callbacks& callbacks) {
#ifdef USE_IMGUI
		// --- 上のボタン ---
		ImGui::TextDisabled("%s", scenePath);
		// 再生中は保存しない（走った後の位置・出た物が焼かれる）
		ImGui::BeginDisabled(playMode_ && playMode_->InPlay());
		if (ImGui::Button("保存") && callbacks.save) { callbacks.save(); }
		ImGui::EndDisabled();
		if (playMode_ && playMode_->InPlay()) { ImGui::SetItemTooltip("保存するには再生を止めてください"); }
		ImGui::SameLine();
		if (ImGui::Button("読み直す") && callbacks.reload) { callbacks.reload(); }
		ImGui::SetItemTooltip("保存していない変更を捨てて、ファイルから読み直します");
		ImGui::SameLine();
		if (ImGui::Button("+ エンティティ")) {
			// 作るのはすぐでよい（GPU の物はまだ何も持っていない）
			Entity& entity = world.Create(Prefab::UniqueName(world, "Entity"));
			entity.Add<TransformComponent>();
			selected_ = entity.GetId();
			history_.RecordCreate("Create " + entity.GetName(), world, { entity.GetId() });
		}
		ImGui::SameLine();
		// UI のひな形。選んでいる物が UI ならその子に、そうでなければ画面の真ん中に作る
		ImGui::SetNextItemWidth(70.0f);
		if (ImGui::BeginCombo("##AddUI", "+ UI", ImGuiComboFlags_NoArrowButton)) {
			static const std::array<std::pair<const char*, UIEdit::Template>, 5> kTemplates = { {
				{ "パネル", UIEdit::Template::Panel }, { "絵", UIEdit::Template::Image }, { "文字", UIEdit::Template::Text },
				{ "ボタン", UIEdit::Template::Button }, { "ゲージ", UIEdit::Template::Gauge },
			} };
			for (const auto& [label, kind] : kTemplates) {
				if (ImGui::Selectable(label)) {
					std::vector<Entity*> created = UIEdit::Create(world, kind, world.Find(selected_));
					if (!created.empty()) {
						selected_ = created.front()->GetId();
						std::vector<EntityId> ids;
						for (Entity* e : created) { ids.push_back(e->GetId()); }
						history_.RecordCreate("Create " + created.front()->GetName(), world, ids);
						EditorPanels::Open("UI");
					}
				}
			}
			ImGui::EndCombo();
		}
		ImGui::SetItemTooltip("UI のひな形を作る（選んでいる物が UI なら、その子に）。UI パネルで動かせる");
		ImGui::SameLine();
		ImGui::Checkbox("当たり判定", &ColliderGizmoSystem::visible);
		ImGui::SetItemTooltip("Collider の形を線で見せる（systems に \"ColliderGizmo\" が要る）\n赤 = 触れている、緑 = 押し離す、水色 = 当たりだけ");
		// 元に戻す / やり直す（次に戻す手順の名前を出す）
		ImGui::BeginDisabled(!history_.CanUndo());
		if (ImGui::Button("元に戻す")) { RequestUndo(); }
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("Ctrl+Z  %s", history_.UndoLabel().c_str());
		ImGui::SameLine();
		ImGui::BeginDisabled(!history_.CanRedo());
		if (ImGui::Button("やり直す")) { RequestRedo(); }
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("Ctrl+Y / Ctrl+Shift+Z  %s", history_.RedoLabel().c_str());

		// --- システムの一覧 ---
		if (ImGui::CollapsingHeader("システム（更新の順）")) {
			for (size_t i = 0; i < systemNames.size(); ++i) {
				if (SystemRegistry::FindByName(systemNames[i])) {
					ImGui::BulletText("%zu. %s", i + 1, systemNames[i].c_str());
				} else {
					// 登録されていない名前。動かないが、保存では消さない
					ImGui::BulletText("%zu. %s（登録されていない）", i + 1, systemNames[i].c_str());
				}
			}
		}
		ImGui::Separator();

		// --- 親子の木 ---
		// 根: 親が無いか、親の名前が見つからないもの。木は名前で親を辿って作る
		std::vector<Entity*> roots;
		for (const auto& entity : world.GetEntities()) {
			const std::string& parent = Hierarchy::ParentName(*entity);
			if (parent.empty() || !world.FindByName(parent)) { roots.push_back(entity.get()); }
		}
		for (Entity* root : roots) { DrawHierarchyNode(world, *root); }

		// --- 木の下の空いた所 ---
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
				Place(world, { asset->kind, asset->reference.data(), asset->reference.data() });
			}
			ImGui::EndDragDropTarget();
		}
#else
		(void)world; (void)scenePath; (void)systemNames; (void)callbacks;
#endif
	}

	// ===== Hierarchy の木の1つ（子も） =====
	void SceneEditor::DrawHierarchyNode(World& world, Entity& entity) {
#ifdef USE_IMGUI
		// --- ノード ---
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

		// --- ドラッグで親を変える・アセットを落とす ---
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
				if (Entity* placed = Place(world, { asset->kind, asset->reference.data(), asset->reference.data() }, false)) {
					Hierarchy::SetParent(world, *placed, &entity);
					history_.RecordCreate("Place " + placed->GetName(), world, TreeIds(world, *placed));
				}
			}
			ImGui::EndDragDropTarget();
		}

		// --- 右クリックのメニュー ---
		if (ImGui::BeginPopupContextItem()) {
			selected_ = id;
			if (ImGui::MenuItem("子を作る")) {
				Entity& child = world.Create(Prefab::UniqueName(world, "Entity"));
				// UI の子は UI（UIRect の parent）、3D の子は 3D（Transform の parent）
				if (entity.Has<UIRectComponent>()) { child.Add<UIRectComponent>().parent = entity.GetName(); } else { child.Add<TransformComponent>().parent = entity.GetName(); }
				selected_ = child.GetId();
				history_.RecordCreate("Create " + child.GetName(), world, { child.GetId() });
			}
			if (ImGui::MenuItem("親から外す", nullptr, false, !Hierarchy::ParentName(entity).empty())) {
				auto before = std::vector{ EditorHistory::Capture(entity) };
				Hierarchy::SetParent(world, entity, nullptr);
				history_.RecordModify("Unparent " + entity.GetName(), std::move(before), world);
			}
			if (ImGui::MenuItem("プレハブとして書き出す")) {
				auto before = EditorHistory::CaptureTree(world, entity);
				Prefab::SaveAsPrefab(world, entity);
				history_.RecordModify("Save prefab " + entity.GetName(), std::move(before), world);
				assets_.Refresh();
			}
			ImGui::Separator();
			if (ImGui::MenuItem("消す")) { RequestDelete(world, id); }
			ImGui::EndPopup();
		}

		// --- 子 ---
		if (open && !children.empty()) {
			for (Entity* child : children) { DrawHierarchyNode(world, *child); }
		}
		if (open) { ImGui::TreePop(); }
#else
		(void)world; (void)entity;
#endif
	}

	// ===== Inspector パネル =====
	void SceneEditor::DrawInspector(World& world) {
#ifdef USE_IMGUI
		Entity* entity = world.Find(selected_);
		if (!entity) {
			ImGui::TextDisabled("（Hierarchy でエンティティを選んでください）");
			inspectorEditing_ = false;
			return;
		}
		// 元に戻すための写し。いじり始めた瞬間には値がもう変わっているので、いじっていない間は「描く前」の写しを毎回取っておく
		// （選んだ物と直接の子。名前を変えると子の parent も変わるため）
		if (inspectorEditing_ && (inspectorBefore_.empty() || inspectorBefore_[0].id != entity->GetId())) { inspectorEditing_ = false; }
		const std::vector<EditorHistory::Snapshot> frameBefore = inspectorEditing_ ? std::vector<EditorHistory::Snapshot>{} : CaptureWithChildren(world, *entity);
		// 消す・部品を外すボタンを押したフレーム（それ自体は予約した側で履歴に残すので、ここでは残さない）
		bool structuralClick = false;

		// --- 名前・消す・プレハブ ---
		std::array<char, 128> name = {};
		entity->GetName().copy(name.data(), name.size() - 1);
		if (ImGui::InputText("名前", name.data(), name.size())) {
			// 子は親を名前で指しているので、子の parent も一緒に書き換える
			Hierarchy::Rename(world, *entity, name.data());
		}
		ImGui::SameLine();
		if (ImGui::Button("消す")) {
			// 子・孫とプレハブの部品もまとめて
			RequestDelete(world, entity->GetId());
			structuralClick = true;
		}
		if (const Entity::PrefabLink& link = entity->GetPrefabLink(); !link.prefab.empty()) {
			if (entity->IsPrefabRoot()) {
				ImGui::TextColored(kPrefabColor, "プレハブ: %s", link.prefab.c_str());
				ImGui::SetItemTooltip("シーンには resources/prefabs/%s.json と違う所だけを保存します", link.prefab.c_str());
			} else {
				ImGui::TextColored(kPrefabColor, "プレハブ %s の中の \"%s\"", link.prefab.c_str(), link.localName.c_str());
				ImGui::SetItemTooltip("これだけでは保存しません。違う所はプレハブの親の \"children\" に書きます");
			}
		}

		// --- 部品ごとの欄 ---
		// 並びをコピーして回す（Remove の予約はここでは配列を変えないが、念のため）
		if (const std::string redirect = UIEditTarget(world, *entity); !redirect.empty()) {
			ImGui::TextColored({ 1.0f, 0.67f, 0.24f, 1.0f }, "%s（UIRect・Image・Label の欄で変えた値はそこへ入る）", redirect.c_str());
		}
		const std::vector<ComponentTypeId> types = entity->GetComponentTypes();
		for (ComponentTypeId type : types) {
			const ComponentRegistry::Info* info = ComponentRegistry::FindById(type);
			const char* label = info ? info->name.c_str() : "(unregistered)";
			ImGui::PushID(label);
			const bool open = ImGui::CollapsingHeader(label, ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_AllowOverlap);
			// C# の部品は、スクリプトのファイルを開ける
			const std::vector<std::string>& scriptComponents = ScriptHost::GetComponentNames();
			if (std::find(scriptComponents.begin(), scriptComponents.end(), label) != scriptComponents.end()) {
				ImGui::SameLine(ImGui::GetContentRegionAvail().x - 95.0f);
				if (ImGui::SmallButton("開く")) { ScriptFiles::Open(label); }
				ImGui::SetItemTooltip("このスクリプトのファイルを開く（.cs に関連付けられたアプリで）");
			}
			ImGui::SameLine(ImGui::GetContentRegionAvail().x - 50.0f);
			if (ImGui::SmallButton("外す")) {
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
				// 欄の日本語の名前と説明は、この部品の表を引く（EditorLabels）
				EditorLabels::ComponentScope scope(label);
				// シーンのほかの物を見たい欄（レイヤーを選ぶなど）のために、World とエンティティを渡しておく
				InspectContext::Scope context(world, *entity);
				// UI パネルで状態を直している間は、欄にその状態の値を出し、変えた値を UIStates のその状態へ入れる
				// （frameBefore は入れ替える前に取ってあるので、履歴には UIStates の変化として残る）
				std::unique_ptr<UIEditRedirect> stateScope = BeginUIEdit(world, *entity);
				entity->GetRaw(type)->Inspect();
			}
			ImGui::PopID();
		}

		// --- 登録されていない部品 ---
		// 登録されていない部品。中身は読んだまま持っているだけ（保存で書き戻す）。いらなければ外せる
		auto& unregistered = entity->GetUnregistered();
		for (size_t i = 0; i < unregistered.size(); ++i) {
			ImGui::PushID(static_cast<int>(i) + 10000);
			ImGui::TextDisabled("%s（登録されていない）", unregistered[i].first.c_str());
			ImGui::SetItemTooltip("%s", unregistered[i].second.dump(2).c_str());
			ImGui::SameLine(ImGui::GetContentRegionAvail().x - 50.0f);
			if (ImGui::SmallButton("外す")) {
				structuralClick = true;
				const EntityId id = entity->GetId();
				const std::string typeName = unregistered[i].first;
				pending_.push_back([this, id, typeName](World& w) {
					if (Entity* e = w.Find(id)) {
						auto before = std::vector{ EditorHistory::Capture(*e) };
						// std::erase_if: 名前が合う部品を取り除く
						std::erase_if(e->GetUnregistered(), [&](const auto& p) { return p.first == typeName; });
						history_.RecordModify("Remove " + typeName + " from " + e->GetName(), std::move(before), w);
					}
				});
			}
			ImGui::PopID();
		}

		// --- 部品を足す ---
		if (ImGui::BeginCombo("##add", "+ 部品を足す")) {
			for (const ComponentRegistry::Info& info : ComponentRegistry::GetAll()) {
				if (entity->GetRaw(info.id)) { continue; }
				if (ImGui::Selectable(info.name.c_str())) {
					// 足すのもすぐでよい。GPU の物は次の更新でシステムが作る（履歴は下の「描く前と後を比べる」が拾う）
					// 人が付けたときだけの初めの値（Collider は押し離す、など）
					auto component = info.create();
					component->OnAddedInEditor(*entity);
					entity->AddRaw(info.id, std::move(component));
				}
			}
			ImGui::Separator();
			if (ImGui::Selectable("新しいスクリプト...")) {
				newScriptInput_[0] = '\0';
				newScriptError_.clear();
				openNewScriptPopup_ = true;
			}
			ImGui::SetItemTooltip("C# のスクリプトを作って開き、ビルドが終わったらこのエンティティに付ける");
			ImGui::EndCombo();
		}

		// ビルドを待っている間（失敗したら直して保存すると、また待つ）
		if (!waitingScript_.empty()) {
			ImGui::TextWrapped("%s をビルド中。終わったら %s に付きます", waitingScript_.c_str(), waitingEntity_.c_str());
			if (ImGui::SmallButton("付けない")) {
				waitingScript_.clear();
				waitingEntity_.clear();
			}
		}

		// --- 新しいスクリプトの小窓 ---
		constexpr const char* kNewScriptPopup = "新しいスクリプト##Inspector";
		if (openNewScriptPopup_) {
			ImGui::OpenPopup(kNewScriptPopup);
			openNewScriptPopup_ = false;
		}
		if (ImGui::BeginPopupModal(kNewScriptPopup, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
			structuralClick = true;
			if (ImGui::IsWindowAppearing()) { ImGui::SetKeyboardFocusHere(); }
			ImGui::Text("scripts/<名前>.cs を作って開きます。ビルドが終わったら %s に付きます。", entity->GetName().c_str());
			ImGui::SetNextItemWidth(320.0f);
			const bool enter = ImGui::InputTextWithHint("##InspectorScriptName", "名前（英字で始まる A-Z a-z 0-9 _）", newScriptInput_.data(), newScriptInput_.size(), ImGuiInputTextFlags_EnterReturnsTrue);
			const std::string problem = ScriptFiles::ValidateNewName(newScriptInput_.data());
			if (!problem.empty() && newScriptInput_[0] != '\0') { ImGui::TextColored({ 1.0f, 0.5f, 0.4f, 1.0f }, "%s", problem.c_str()); }
			if (!newScriptError_.empty()) { ImGui::TextColored({ 1.0f, 0.5f, 0.4f, 1.0f }, "%s", newScriptError_.c_str()); }
			ImGui::BeginDisabled(!problem.empty());
			if (ImGui::Button("作って開く", { 150.0f, 0.0f }) || (enter && problem.empty())) {
				if (RequestNewScript(entity->GetName(), newScriptInput_.data(), true, &newScriptError_)) { ImGui::CloseCurrentPopup(); }
			}
			ImGui::EndDisabled();
			ImGui::SameLine();
			if (ImGui::Button("やめる", { 150.0f, 0.0f }) || ImGui::IsKeyPressed(ImGuiKey_Escape)) { ImGui::CloseCurrentPopup(); }
			ImGui::EndPopup();
		}

		// --- スクリプトを落として足す ---
		// Assets のスクリプトを Inspector のどこかへ落とすと、部品として足す（履歴は下の「描く前と後を比べる」が拾う）
		ImGuiWindow* inspectorWindow = ImGui::GetCurrentWindow();
		if (ImGui::BeginDragDropTargetCustom(inspectorWindow->InnerRect, inspectorWindow->ID)) {
			const ImGuiPayload* peek = ImGui::AcceptDragDropPayload(EditorDragDrop::kAsset, ImGuiDragDropFlags_AcceptPeekOnly);
			if (peek && static_cast<const EditorDragDrop::AssetPayload*>(peek->Data)->kind == EditorDragDrop::AssetKind::Script) {
				if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(EditorDragDrop::kAsset)) {
					const std::string scriptName = static_cast<const EditorDragDrop::AssetPayload*>(payload->Data)->reference.data();
					const ComponentRegistry::Info* scriptInfo = ComponentRegistry::FindByName(scriptName);
					if (!scriptInfo) {
						// ビルドがまだ、失敗している、ファイルの名前とクラスの名前が違う
						Log("[Script] " + scriptName + " is not a component yet (still building? see the Scripts panel)\n");
					} else if (!entity->GetRaw(scriptInfo->id)) {
						entity->AddRaw(scriptInfo->id, scriptInfo->create());
					}
				}
			}
			ImGui::EndDragDropTarget();
		}

		// --- 元に戻すための履歴 ---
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
