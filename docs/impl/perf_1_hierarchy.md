# 弾が多いと重い ① Hierarchy の木を1回で作る・名前で探すのを索引に

（2026-12-06）弾が増えると重くなる件の直し A。**エンジンの C++** だけ（C# とデータは変えない）。

## 測った結果（直す前）
囲まれた試し場（`shooter_test`）で弾を跳ね続けさせて、1フレームの ms（16.7 = 60fps）。

| 条件 | 弾 50（物 260） | 弾 100（物 500） |
|---|---|---|
| Debug・エディタの普段の配置 | 55 | **178** |
| Debug・**Hierarchy パネルだけ閉じる** | 18 | 38 |

**Debug の重さの大半は Hierarchy パネル**だった。弾 1 発は物 5 個以上（本体・光・槍・尾・火花）になるので、弾 100 発で物 500 個になる。
Development / Release は ImGui のエディタが無いので、この重さは無い（残りの重さは火花と当たり判定。別の手順書）。

---

## 何を・なぜ（設計の要点）

### 1. 何が物の数の2乗になっていたか
Hierarchy パネルは毎フレーム、次の2つをしていた。

1. **根を探す**（`SceneEditor::DrawHierarchy`）: 物ごとに `world.FindByName(親の名前)`。`FindByName` は全部を頭から比べるので、1回が物の数に比例する → 全部で **n × n**。
2. **子を探す**（`SceneEditor::DrawHierarchyNode`）: ノードを1つ描くたびに `Hierarchy::ChildrenOf` が全部を回して「親の名前が自分の名前の物」を集める → これも **n × n**。

物 500 個なら1フレームに約 50 万回、文字列を比べる。Debug は最適化が無いので、これだけで 100ms を超えた。

### 2. 直し方: 2つ
- **(a) 木は毎フレーム1回だけ作る**（`Hierarchy::BuildTree`）。全部を1回回って「親 → 直接の子」の表と根の並びを作り、描くときはその表を引く。1回回るだけなので **n**。
- **(b) 名前で探すのを索引にする**（`World` に `名前 → 物` の表 `byName_`）。`FindByName` は表を引くだけになる。(a) の中で親を探すのにも使う。

(b) はパネルの外にも効く:
- プレハブを出すときの名前の付け直し（`Prefab::UniqueName`）。`Shot#2`・`Shot#3`… と空いている名前を順に `FindByName` で確かめている。弾が 50 発あると1発出すたびに約 50 回で、それが全部を頭から比べていた。
- C# の `World.Find`（`HpGauge`・`FollowLabel` が毎フレーム呼ぶ）。
- Transform の親を名前で探し直すとき。

### 3. 索引を正しく保つ決まり
索引は「名前が変わる・物が増える・物が消える」の3つで直す。**名前を変える道を `World` に1本にする**のが要点。

| いつ | 索引をどうする |
|---|---|
| 作る（`Create` / `CreateWithId`） | その名前の並びの最後に足す |
| 消す（`FlushDestroyed`。予約した物を実際に消すとき） | その名前の並びから外す |
| 全部消す（`Clear`） | 表を空に |
| 名前を変える（**新しく `World::Rename`**） | 古い名前と新しい名前の並びを、World の中の順で作り直す |

- `Entity::SetName` を **private** にして、`World` だけが呼べるようにする（`friend class World`）。外から直接変えると索引とずれ、`FindByName` が見つけられなくなる。今 `SetName` を呼んでいるのは2か所（`Hierarchy::Rename`・`EditorHistory::Apply`）だけで、どちらも `world.Rename` に替える。private にしたので、呼び忘れはコンパイルで止まる。
- **同じ名前が2つあってもよい**（今もそう）。`FindByName` は「World に入っている順で最初の物」を返す決まりなので、索引は名前ごとに**並び**で持ち、先頭を返す。
  - 作るときは最後に足すだけで、この順は保たれる（World の並びも最後に足すため）。
  - 名前を変えたときは、変えた物が並びのどこに入るかが分からないので、その名前の物を World の中から集め直す（名前を変えるのはエディタの操作だけで、めったに無い）。
- **消す予約をしただけの物は、まだ見つかる**（今の決まり「同じ更新の中ではまだ見つかります」のまま）。索引から外すのは、実際に消す `FlushDestroyed` のとき。

### 4. 木を作るときの親の決め方（前と少し変わる所）
- 親は `FindByName(親の名前)`。つまり**同じ名前の親が2つあれば、先に入った方の子**になる。Transform が実際に親にする物（`TransformSystem` も `FindByName`）と同じ。前は同じ名前の物の全部の下に、子が重ねて出ていた。
- **自分の名前を親にしている物は根に出す**。前は根にも子にもならず、木から消えていた。
- 輪（A の親が B、B の親が A）は前と同じで出ない。輪はエディタの操作では作れない（`SetParent` が断る）。

### 5. 変えない物
- `Hierarchy::ChildrenOf` / `CollectTree` は残す。物を消す・プレハブに書き出す・C# の `FindChild` など、たまにしか呼ばない所が使っている。
- ImGui が1行ずつ描く手間（物の数に比例）は残る。今の数なら問題にならなかった（Hierarchy を閉じたときとの差を、直した後に測る）。

---

## 変えるファイルと書くコード

### 1. `project/EwanEngine/ECS/Entity.h` — `SetName` を World だけに

**置き換える**（`// --- 番号と名前 ---` の下）:
```cpp
		const std::string& GetName() const { return name_; }
		void SetName(std::string name) { name_ = std::move(name); }
```
↓
```cpp
		const std::string& GetName() const { return name_; }
		// 名前を変えるのは World::Rename（名前の索引も直す）。子の parent も直すなら Hierarchy::Rename
```

**足す**（いちばん下の `private:` の直後、`EntityId id_;` の前）:
```cpp
	private:
		friend class World; // 名前を変えられるのは World だけ（名前の索引とずれないように）
		void SetName(std::string name) { name_ = std::move(name); }

		EntityId id_;
```

### 2. `project/EwanEngine/ECS/World.h` — 名前の索引と `Rename`

**置き換える**（`FindByName` の宣言とコメント）:
```cpp
		/// <summary>名前で最初に見つかったもの。シーンの JSON で親を名前で指すのに使います</summary>
		Entity* FindByName(const std::string& name) const;
```
↓
```cpp
		/// <summary>
		/// 名前で最初に見つかったもの（World に入っている順で最初）。シーンの JSON で親を名前で指すのに使います。
		/// 索引を引くだけなので、物が多くても速い
		/// </summary>
		Entity* FindByName(const std::string& name) const;

		/// <summary>
		/// 名前を変える（名前の索引も直す）。**名前を変えるのはここだけ**。
		/// 子の `parent` は書き換えない（それもするなら `Hierarchy::Rename`）
		/// </summary>
		void Rename(Entity& entity, std::string name);
```

**足す**（`private:` の `byId_` の下）:
```cpp
		std::unordered_map<EntityId, Entity*> byId_;
		/// <summary>名前 → その名前の物（World に入っている順）。同じ名前が2つあることもあるので並びで持つ</summary>
		std::unordered_map<std::string, std::vector<Entity*>> byName_;
```

**足す**（`private:` の変数の下、`};` の前）:
```cpp

		// --- 名前の索引 ---
		/// <summary>`entity` を、今の名前の並びから外す</summary>
		void UnindexName(const Entity& entity);
		/// <summary>`name` の並びを、World の中の順で作り直す（名前を変えたとき）</summary>
		void RebuildNameIndex(const std::string& name);
```

### 3. `project/EwanEngine/ECS/World.cpp`

**足す**（`Create` と `CreateWithId` の両方。`byId_[ref.GetId()] = &ref;` の次の行）:
```cpp
		byId_[ref.GetId()] = &ref;
		byName_[ref.GetName()].push_back(&ref); // 最後に足すので、名前の並びも World の順のまま
```

**置き換える**（`FlushDestroyed` の中の、番号の表から外すループ）:
```cpp
		for (EntityId id : pendingDestroy_) {
			byId_.erase(id);
		}
```
↓
```cpp
		for (EntityId id : pendingDestroy_) {
			auto it = byId_.find(id);
			if (it == byId_.end()) { continue; } // 同じ物を2回予約したとき
			UnindexName(*it->second);
			byId_.erase(it);
		}
```

**足す**（`Clear` の中。`byId_.clear();` の次）:
```cpp
		byId_.clear();
		byName_.clear();
```

**置き換える**（`FindByName` の中身）:
```cpp
	Entity* World::FindByName(const std::string& name) const {
		for (const auto& entity : entities_) {
			if (entity->GetName() == name) { return entity.get(); }
		}
		return nullptr;
	}
```
↓
```cpp
	Entity* World::FindByName(const std::string& name) const {
		auto it = byName_.find(name);
		return it == byName_.end() || it->second.empty() ? nullptr : it->second.front();
	}
```

**足す**（ファイルの最後、`namespace` を閉じる `}` の前。大見出しごと）:
```cpp

	//=============================================================================
	// 名前を変える・名前の索引
	//=============================================================================


	// ===== 名前を変える =====
	void World::Rename(Entity& entity, std::string name) {
		if (entity.GetName() == name) { return; }
		const std::string old = entity.GetName();
		entity.SetName(std::move(name));
		// 変えた物が並びのどこに入るかは分からないので、両方の名前を World の順で集め直す（名前を変えるのはエディタの操作だけ）
		RebuildNameIndex(old);
		RebuildNameIndex(entity.GetName());
	}

	// ===== 索引から外す =====
	void World::UnindexName(const Entity& entity) {
		auto it = byName_.find(entity.GetName());
		if (it == byName_.end()) { return; }
		std::erase_if(it->second, [&](const Entity* e) { return e == &entity; });
		if (it->second.empty()) { byName_.erase(it); }
	}

	// ===== 1つの名前の並びを作り直す =====
	void World::RebuildNameIndex(const std::string& name) {
		std::vector<Entity*> found;
		for (const auto& entity : entities_) {
			if (entity->GetName() == name) { found.push_back(entity.get()); }
		}
		if (found.empty()) {
			byName_.erase(name);
		} else {
			byName_[name] = std::move(found);
		}
	}
```

### 4. `project/EwanEngine/ECS/EditorHistory.h` / `.cpp` — 名前を戻すのも `World` で

`.h`（`// --- 内部の道具 ---` の下）を**置き換える**:
```cpp
		static void Apply(Entity& entity, const Snapshot& snapshot);
```
↓
```cpp
		static void Apply(World& world, Entity& entity, const Snapshot& snapshot);
```

`.cpp` の `EditorHistory::Apply` の頭を**置き換える**:
```cpp
	void EditorHistory::Apply(Entity& entity, const Snapshot& snapshot) {
		entity.SetName(snapshot.name);
```
↓
```cpp
	void EditorHistory::Apply(World& world, Entity& entity, const Snapshot& snapshot) {
		// 子の parent は、子の写しの方で戻るので、名前だけ（Hierarchy::Rename ではない）
		world.Rename(entity, snapshot.name);
```

`.cpp` の `Undo` と `Redo` の中の2か所を**置き換える**:
```cpp
				if (Entity* entity = world.Find(s.id)) { Apply(*entity, s); }
```
↓
```cpp
				if (Entity* entity = world.Find(s.id)) { Apply(world, *entity, s); }
```

### 5. `project/EwanEngine/ECS/Hierarchy.h` / `.cpp` — 木をまとめて作る

`.h` の include に**足す**:
```cpp
#include <string>
#include <unordered_map>
#include <vector>
```

`.h` の `ChildrenOf` の宣言の下に**足す**:
```cpp

	/// <summary>親子の木（根と、親 → 直接の子）。全部を1回だけ回って作る（Hierarchy パネルが毎フレーム使う）</summary>
	struct Tree {
		/// <summary>根: 親が無いか、親の名前が見つからない物（World に入っている順）</summary>
		std::vector<Entity*> roots;
		/// <summary>親 → 直接の子（World に入っている順）</summary>
		std::unordered_map<const Entity*, std::vector<Entity*>> children;

		/// <summary>`entity` の直接の子。無ければ空</summary>
		const std::vector<Entity*>& ChildrenOf(const Entity& entity) const;
	};

	/// <summary>
	/// 今の World の木を作る。親は `FindByName`（同じ名前が2つあれば先に入った方。Transform が親にする物と同じ）。
	/// 自分の名前を親にしている物は根にする。木を作った後に親子を変えても、この木は変わらない（次に作るときに効く）
	/// </summary>
	Tree BuildTree(const World& world);
```

`.cpp` の `CollectTree` の後（`// ===== 自分か祖先か =====` の前）に**足す**:
```cpp
	// ===== 木をまとめて作る =====
	Tree BuildTree(const World& world) {
		Tree tree;
		for (const auto& e : world.GetEntities()) {
			const std::string& parentName = ParentName(*e);
			Entity* parent = parentName.empty() ? nullptr : world.FindByName(parentName);
			// 親が無い・見つからない・自分自身なら根（自分を親にしている物も、木から消えないように）
			if (!parent || parent == e.get()) {
				tree.roots.push_back(e.get());
				continue;
			}
			tree.children[parent].push_back(e.get());
		}
		return tree;
	}

	// ===== 木の直接の子 =====
	const std::vector<Entity*>& Tree::ChildrenOf(const Entity& entity) const {
		static const std::vector<Entity*> kNone;
		auto it = children.find(&entity);
		return it == children.end() ? kNone : it->second;
	}
```

`.cpp` の `Rename` の最後の行を**置き換える**:
```cpp
		entity.SetName(name);
```
↓
```cpp
		world.Rename(entity, name);
```

### 6. `project/EwanEngine/ECS/SceneEditor.h` / `.cpp` — 木を1回作って配る

`.h`: `Hierarchy.h` は include していないので、先に名前だけ知らせる。`namespace EwanEngine {` の直後の前方宣言の並びに**足す**:
```cpp
	class RenderSystem;
	class UISystem;
	namespace Hierarchy { struct Tree; }
```

`.h` の `DrawHierarchyNode` の宣言を**置き換える**:
```cpp
		void DrawHierarchyNode(World& world, Entity& entity);
```
↓
```cpp
		void DrawHierarchyNode(World& world, Entity& entity, const Hierarchy::Tree& tree);
```

`.cpp` の `DrawHierarchy` の中、`// --- 親子の木 ---` から `for (Entity* root : roots) ...` までを**置き換える**:
```cpp
		// --- 親子の木 ---
		// 根: 親が無いか、親の名前が見つからないもの。木は名前で親を辿って作る
		std::vector<Entity*> roots;
		for (const auto& entity : world.GetEntities()) {
			const std::string& parent = Hierarchy::ParentName(*entity);
			if (parent.empty() || !world.FindByName(parent)) { roots.push_back(entity.get()); }
		}
		for (Entity* root : roots) { DrawHierarchyNode(world, *root); }
```
↓
```cpp
		// --- 親子の木 ---
		// 木は毎フレーム1回だけ作る（ノードごとに全部を回して子を探すと、物の数の2乗になる。弾が多いと Debug で 100ms を超えた）
		const Hierarchy::Tree tree = Hierarchy::BuildTree(world);
		for (Entity* root : tree.roots) { DrawHierarchyNode(world, *root, tree); }
```

`.cpp` の `DrawHierarchyNode` を3か所直す:
```cpp
	void SceneEditor::DrawHierarchyNode(World& world, Entity& entity) {
#ifdef USE_IMGUI
		// --- ノード ---
		const std::vector<Entity*> children = Hierarchy::ChildrenOf(world, entity);
```
↓
```cpp
	void SceneEditor::DrawHierarchyNode(World& world, Entity& entity, const Hierarchy::Tree& tree) {
#ifdef USE_IMGUI
		// --- ノード ---
		const std::vector<Entity*>& children = tree.ChildrenOf(entity);
```

```cpp
			for (Entity* child : children) { DrawHierarchyNode(world, *child); }
```
↓
```cpp
			for (Entity* child : children) { DrawHierarchyNode(world, *child, tree); }
```

```cpp
#else
		(void)world; (void)entity;
#endif
```
↓
```cpp
#else
		(void)world; (void)entity; (void)tree;
#endif
```

> 木は描き始める前に作るので、描いている途中（ドラッグで親を変える・右クリックで子を作る）の変化は次のフレームから木に出る。物を消すのは予約なので、木が持っているポインタは描き終わるまで生きている。

### 7. 自動テストを1本足す `Games/Sandbox/resources/tests/world_names.json`
名前の索引が「作る・名前を変える・同じ名前が2つ・消す」でずれないことを見る。名前を変えて戻すのは `editor_undo`（元に戻すで名前が戻る）でも見ている。
```json
{
  "description": "名前で探す（World の名前の索引）: 同じ名前が2つあれば先に作った方・名前を変えたら新しい名前で見つかり古い名前では次の物・名前を戻したら World の順で先の物・消したら次の物・全部消したら見つからない",
  "scene": "main",
  "steps": [
    { "do": "entity.create", "args": { "name": "NameTest", "components": { "Transform": { "position": [ 1, 0, 0 ] } } } },
    { "do": "entity.create", "args": { "name": "NameTest", "components": { "Transform": { "position": [ 2, 0, 0 ] } } } },

    { "log": "two with the same name: the first one made is found" },
    { "expect": "entity.get", "args": { "name": "NameTest" }, "at": "components.Transform.position.0", "near": 1, "tolerance": 0.001 },

    { "log": "rename the first: the new name finds it, the old name finds the second" },
    { "do": "entity.rename", "args": { "name": "NameTest", "to": "NameTestA" } },
    { "expect": "entity.get", "args": { "name": "NameTestA" }, "at": "components.Transform.position.0", "near": 1, "tolerance": 0.001 },
    { "expect": "entity.get", "args": { "name": "NameTest" }, "at": "components.Transform.position.0", "near": 2, "tolerance": 0.001 },

    { "log": "rename it back: the one made first is found again (World order, not rename order)" },
    { "do": "entity.rename", "args": { "name": "NameTestA", "to": "NameTest" } },
    { "expect": "entity.get", "args": { "name": "NameTestA" }, "error": "not found" },
    { "expect": "entity.get", "args": { "name": "NameTest" }, "at": "components.Transform.position.0", "near": 1, "tolerance": 0.001 },

    { "log": "destroy the first: the second is found; destroy it too: none" },
    { "do": "entity.destroy", "args": { "name": "NameTest" } },
    { "wait": 0.05 },
    { "expect": "entity.get", "args": { "name": "NameTest" }, "at": "components.Transform.position.0", "near": 2, "tolerance": 0.001 },
    { "do": "entity.destroy", "args": { "name": "NameTest" } },
    { "wait": 0.05 },
    { "expect": "entity.get", "args": { "name": "NameTest" }, "error": "not found" }
  ]
}
```

### 8. 文書
- `docs/design/editor.md` の「## Hierarchy の木」の1行目の後に足す:
  `- 木は毎フレーム1回だけ作る（`Hierarchy::BuildTree`。全部を1回回って「親 → 子」の表を作る）。ノードごとに全部を回して子を探すと物の数の2乗になり、弾が 100 発（物 500 個）で Debug が 1 フレーム 178ms になった（2026-12-06）。親は `FindByName` なので、同じ名前の親が2つあれば先の方の子。自分を親にしている物は根に出す。`
- `project/EwanEngine/ECS/CLAUDE.md` の「エディタ」の「親子の操作は…」の行を置き換える:
  `- 親子の操作は `Hierarchy::`（`SetParent` は位置そのまま、`Rename` は子の parent も書き換える）。**名前を変えるのは `World::Rename` だけ**（名前の索引も直す。`Entity::SetName` は World しか呼べない）。子の parent も直すなら `Hierarchy::Rename`。`
- `project/EwanEngine/ECS/CLAUDE.md` の「エンティティ・部品・システム」に1行足す:
  `- 名前で探すのは `World::FindByName`（名前の索引を引く。同じ名前なら World に入っている順で先の物）。**毎フレーム全部を回して名前や親を探さない**（物の数の2乗になる。木がほしければ `Hierarchy::BuildTree` を1回）。`
- `docs/design/tests.md` の表に1行足す（`editor_undo` の下）:
  `| `world_names` | 名前で探す（World の名前の索引）: 同じ名前なら先に作った方・名前を変える・戻す・消すでずれない |`
- `docs/history.md` の最後に1行:
  `- 2026-12-06: 弾が多いと Debug が重い件の直し ①（エンジン）。Hierarchy パネルの木を毎フレーム1回だけ作る（`Hierarchy::BuildTree`）・`World` に名前の索引（`FindByName` が表を引くだけに。名前を変えるのは `World::Rename` だけ）。弾 100 発で Debug が 178ms だったうち、約 140ms が Hierarchy だった。`

手引き（`docs/guide/`）は変えない（ゲームを作る人から見た使い方は変わらない）。

---

## 軽い解説
- **「探す」を「表を引く」にする**のが、物が増えても重くならない基本の形。`byId_`（番号 → 物）はもともとあって、名前の方だけが毎回頭から探していた。
- 表を足すと、**表と本物がずれる**危険が増える。だから「名前を変える道を1本にして、外からは変えられないようにする」（`SetName` を private に）。ずれる道をコンパイラに塞がせるのがコツ。
- 親子は部品の値（Transform / UIRect の `parent`）にあって、C# の `SetComponentJson` などで自由に書き換わる。なので**親子の表は World に持たせず**、パネルが毎フレーム作り直す（1回回るだけなら安い）。名前は `World` を通らないと変わらないので、表を持ち続けられる。この違いが、2つの直し方を分けた理由。

---

## 確かめ方
1. **ビルド**: Debug・Development・Release の3つ（CI と同じくソリューション全体）。`SetName` を private にしたので、呼んでいる所が残っていればここで止まる。
2. **自動テスト**: `EwanEditor.exe -game Sandbox -test resources/tests`（Debug と Development）。全部通ること（`world_names` が増えて 58 本）。とくに `editor_undo`（名前を戻す）・`reparent_keeps_position`（改名で子の parent も）・`shooter_*`（プレハブの名前の付け直し）。
3. **起動テスト**: `-smoke -frames 120 -screenshot logs/smoke.png`。
4. **Hierarchy の見た目**（Debug。窓口で）: `main` シーンを開いて `editor.focus {"panel":"Hierarchy"}` → `screenshot {"editor": true}`。BoxNose が Box の下にあるなど、前と同じ木であること。
5. **速さ**: 書き終えたら Claude に「測って」と言えば、直す前と同じ測り方（`shooter_test` に弾を出して跳ね続けさせる）で比べる。目安は Debug の弾 100 発で、Hierarchy を開いたままでも閉じたとき（約 38ms）に近づくこと。
