#include "EditorHistory.h"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

#include "Hierarchy.h"
#include "Registry.h"
#include "SceneSerializer.h"

using nlohmann::json;
using nlohmann::ordered_json;

namespace EwanEngine {

	//=============================================================================
	// 写しを取る
	//=============================================================================


	// ===== 写しが同じか比べる =====
	bool EditorHistory::Snapshot::operator==(const Snapshot& other) const {
		return id == other.id && name == other.name && components == other.components
			&& prefab.prefab == other.prefab.prefab && prefab.localName == other.prefab.localName && prefab.root == other.prefab.root;
	}

	// ===== エンティティ1つの写しを取る =====
	EditorHistory::Snapshot EditorHistory::Capture(const Entity& entity) {
		Snapshot snapshot;
		snapshot.id = entity.GetId();
		snapshot.name = entity.GetName();
		snapshot.components = ordered_json::object();
		for (ComponentTypeId type : entity.GetComponentTypes()) {
			if (const ComponentRegistry::Info* info = ComponentRegistry::FindById(type)) {
				json saved = entity.GetRaw(type)->Save();
				// 保存と同じ丸め（比べたときに、浮動小数点の端数だけの違いを「変えた」と見なさない）
				SceneSerializer::RoundFloats(saved);
				snapshot.components[info->name] = ordered_json::parse(saved.dump());
			}
		}
		for (const auto& [name, data] : entity.GetUnregistered()) {
			if (!snapshot.components.contains(name)) { snapshot.components[name] = ordered_json::parse(data.dump()); }
		}
		snapshot.prefab = entity.GetPrefabLink();
		return snapshot;
	}

	// ===== 子とプレハブの部品も合わせて写しを取る =====
	std::vector<EditorHistory::Snapshot> EditorHistory::CaptureTree(const World& world, Entity& root) {
		// 親子で辿れるものに、同じプレハブの部品（親子でつながっていなくても一緒に消える物）を足す
		std::vector<Entity*> members = Hierarchy::CollectTree(world, root);
		std::unordered_set<const Entity*> taken(members.begin(), members.end());
		for (const auto& entity : world.GetEntities()) {
			if (!taken.contains(entity.get()) && entity->IsPrefabChild() && entity->GetPrefabLink().root == root.GetId()) {
				members.push_back(entity.get());
				taken.insert(entity.get());
			}
		}
		// World に入っている順（作り直したときに、親が子より先に来るように）
		std::vector<Snapshot> snapshots;
		for (const auto& entity : world.GetEntities()) {
			if (taken.contains(entity.get())) { snapshots.push_back(Capture(*entity)); }
		}
		return snapshots;
	}

	//=============================================================================
	// 記録する
	//=============================================================================


	// ===== 手順を1つ積む =====
	void EditorHistory::Push(Action action) {
		// 再生中に、印より前を捨てる（戻した後に新しく変えた）・古い手順を押し出す と、印の所へ戻せない
		if (inPlay_ && (cursor_ < playMarkSize_ || actions_.size() + 1 > kMaxActions)) { playMarkBroken_ = true; }
		// 戻した後に新しく変えたら、やり直しの分は捨てる
		actions_.erase(actions_.begin() + static_cast<std::ptrdiff_t>(cursor_), actions_.end());
		action.serial = ++nextSerial_;
		actions_.push_back(std::move(action));
		if (actions_.size() > kMaxActions) { actions_.erase(actions_.begin()); }
		cursor_ = actions_.size();
	}

	// ===== 値を変えたことを残す =====
	void EditorHistory::RecordModify(const std::string& label, std::vector<Snapshot> before, const World& world) {
		std::vector<Snapshot> after;
		bool changed = false;
		for (const Snapshot& b : before) {
			const Entity* entity = world.Find(b.id);
			if (!entity) { continue; }
			after.push_back(Capture(*entity));
			changed |= !(after.back() == b);
		}
		if (!changed) { return; }
		Push({ Kind::Modify, label, std::move(before), std::move(after) });
	}

	// ===== 作ったことを残す =====
	void EditorHistory::RecordCreate(const std::string& label, const World& world, const std::vector<EntityId>& ids) {
		std::vector<Snapshot> after;
		for (EntityId id : ids) {
			if (const Entity* entity = world.Find(id)) { after.push_back(Capture(*entity)); }
		}
		if (after.empty()) { return; }
		Push({ Kind::Create, label, {}, std::move(after) });
	}

	// ===== 消したことを残す =====
	void EditorHistory::RecordDelete(const std::string& label, std::vector<Snapshot> before) {
		if (before.empty()) { return; }
		Push({ Kind::Delete, label, std::move(before), {} });
	}

	//=============================================================================
	// 履歴の様子
	//=============================================================================


	// ===== 次に戻す手順の名前 =====
	std::string EditorHistory::UndoLabel() const { return CanUndo() ? actions_[cursor_ - 1].label : std::string(); }

	// ===== 次にやり直す手順の名前 =====
	std::string EditorHistory::RedoLabel() const { return CanRedo() ? actions_[cursor_].label : std::string(); }

	// ===== 手順の名前の一覧 =====
	std::vector<std::string> EditorHistory::Labels() const {
		std::vector<std::string> labels;
		for (const Action& a : actions_) { labels.push_back(a.label); }
		return labels;
	}

	// ===== 手順を全部捨てる =====
	void EditorHistory::Clear() {
		// 手順は捨てても「保存してから変えた」ことは覚えておく（C# の入れ替え・再生中の手順を捨てたときも、World の中身は変わっていない）
		forcedDirty_ = IsDirty();
		savedSerial_ = 0;
		actions_.clear();
		cursor_ = 0;
		if (inPlay_) { playMarkBroken_ = true; }
	}

	// ===== 今の手順の番号 =====
	uint64_t EditorHistory::CurrentSerial() const {
		return cursor_ > 0 ? actions_[cursor_ - 1].serial : 0;
	}

	// ===== 保存してから変えたか =====
	bool EditorHistory::IsDirty() const {
		return forcedDirty_ || CurrentSerial() != savedSerial_;
	}

	// ===== 保存したことを覚える =====
	void EditorHistory::MarkSaved() {
		savedSerial_ = CurrentSerial();
		forcedDirty_ = false;
	}

	//=============================================================================
	// 再生中の印
	//=============================================================================


	// ===== 再生を始めた所に印を付ける =====
	void EditorHistory::BeginPlayMark() {
		inPlay_ = true;
		playMarkSize_ = actions_.size();
		playMarkCursor_ = cursor_;
		playMarkBroken_ = false;
	}

	// ===== 停止で印の所まで戻す =====
	void EditorHistory::EndPlayMark() {
		if (!inPlay_) { return; }
		inPlay_ = false;
		if (playMarkBroken_ || actions_.size() < playMarkSize_) {
			Clear();
			return;
		}
		actions_.resize(playMarkSize_);
		cursor_ = playMarkCursor_;
	}

	//=============================================================================
	// 写しを当てる
	//=============================================================================


	// ===== 写しから同じ番号で作り直す =====
	Entity& EditorHistory::Restore(World& world, const Snapshot& snapshot) {
		Entity& entity = world.CreateWithId(snapshot.id, snapshot.name);
		SceneSerializer::LoadComponents(entity, snapshot.components);
		entity.SetPrefabLink(snapshot.prefab);
		return entity;
	}

	// ===== 今あるエンティティを写しの中身にする =====
	void EditorHistory::Apply(World& world, Entity& entity, const Snapshot& snapshot) {
		// 子の parent は、子の写しの方で戻るので、名前だけ（Hierarchy::Rename ではない）
		world.Rename(entity, snapshot.name);

		// --- 写しに無い部品を外す ---
		// 写しに無い部品は外す（付けたのを戻す）
		const std::vector<ComponentTypeId> types = entity.GetComponentTypes();
		for (ComponentTypeId type : types) {
			const ComponentRegistry::Info* info = ComponentRegistry::FindById(type);
			if (info && !snapshot.components.contains(info->name)) { entity.RemoveRaw(type); }
		}
		auto& unregistered = entity.GetUnregistered();
		unregistered.clear();

		// --- 写しの部品を当てる ---
		// 写しの部品は、あれば値を読ませ、無ければ付ける
		for (const auto& [typeName, data] : snapshot.components.items()) {
			const ComponentRegistry::Info* info = ComponentRegistry::FindByName(typeName);
			const json value = json::parse(data.dump());
			if (!info) {
				unregistered.emplace_back(typeName, value);
				continue;
			}
			if (!entity.GetRaw(info->id)) { entity.AddRaw(info->id, info->create()); }
			entity.GetRaw(info->id)->Load(value.is_object() ? value : json::object());
		}
		entity.SetPrefabLink(snapshot.prefab);
	}

	// ===== 写しのエンティティを全部消す =====
	void EditorHistory::DestroyAll(World& world, const std::vector<Snapshot>& snapshots) {
		// 消すのは予約（この更新の終わり）。子・孫も写しに入っているので、ここでは1つずつ
		for (const Snapshot& s : snapshots) { world.Destroy(s.id); }
	}

	// ===== 写しから新しい番号で作り直す =====
	void EditorHistory::Recreate(World& world, const std::vector<Snapshot>& snapshots) {
		// 消した番号はもう使えないので新しい番号で作り、古い番号 → 新しい番号 を覚えて履歴の中も付け替える
		std::unordered_map<EntityId, EntityId> remap;
		std::vector<Entity*> created;
		for (const Snapshot& s : snapshots) {
			Entity& entity = world.Create(s.name);
			SceneSerializer::LoadComponents(entity, s.components);
			remap[s.id] = entity.GetId();
			created.push_back(&entity);
		}
		// プレハブの印の「親の番号」も新しい番号に
		for (size_t i = 0; i < snapshots.size(); ++i) {
			Entity::PrefabLink link = snapshots[i].prefab;
			if (auto it = remap.find(link.root); it != remap.end()) { link.root = it->second; }
			created[i]->SetPrefabLink(link);
		}
		for (const auto& [from, to] : remap) { Remap(from, to); }
	}

	// ===== 履歴の中の番号を付け替える =====
	void EditorHistory::Remap(EntityId from, EntityId to) {
		for (Action& action : actions_) {
			for (auto* list : { &action.before, &action.after }) {
				for (Snapshot& s : *list) {
					if (s.id == from) { s.id = to; }
					if (s.prefab.root == from) { s.prefab.root = to; }
				}
			}
		}
	}

	//=============================================================================
	// 元に戻す・やり直す
	//=============================================================================


	// ===== 元に戻す =====
	bool EditorHistory::Undo(World& world) {
		if (!CanUndo()) { return false; }
		// 再生中に戻すと、作り直しで番号が変わったり、印より前の手順を動かしたりする。止めたら履歴は捨てる
		if (inPlay_) { playMarkBroken_ = true; }
		Action& action = actions_[cursor_ - 1];
		// 変えた → 前の写しを当てる・作った → 消す・消した → 作り直す
		switch (action.kind) {
		case Kind::Modify:
			for (const Snapshot& s : action.before) {
				if (Entity* entity = world.Find(s.id)) { Apply(world, *entity, s); }
			}
			break;
		case Kind::Create:
			DestroyAll(world, action.after);
			break;
		case Kind::Delete:
			Recreate(world, action.before);
			break;
		}
		--cursor_;
		return true;
	}

	// ===== やり直す =====
	bool EditorHistory::Redo(World& world) {
		if (!CanRedo()) { return false; }
		if (inPlay_) { playMarkBroken_ = true; }
		Action& action = actions_[cursor_];
		// 変えた → 後の写しを当てる・作った → 作り直す・消した → 消す
		switch (action.kind) {
		case Kind::Modify:
			for (const Snapshot& s : action.after) {
				if (Entity* entity = world.Find(s.id)) { Apply(world, *entity, s); }
			}
			break;
		case Kind::Create:
			Recreate(world, action.after);
			break;
		case Kind::Delete:
			DestroyAll(world, action.before);
			break;
		}
		++cursor_;
		return true;
	}
}
