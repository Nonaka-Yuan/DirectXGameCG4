#pragma once
#include <string>
#include <vector>

#include "externals/nlohmann/json.hpp"

#include "World.h"

namespace EwanEngine {

	/// <summary>
	/// エディタの「元に戻す / やり直す」（Ctrl+Z / Ctrl+Y）。ImGui に依存しない（窓口からも使う）。
	/// </summary>
	/// <remarks>
	/// **変える前と後のエンティティを、保存と同じ形（部品の JSON）で写しておく**方式。手順は3種類:
	/// - 値を変えた（ギズモ・Inspector・名前・親・部品の付け外し・プレハブとして書き出し）: 前の写しを当て直す／後の写しを当て直す。
	/// - 作った（+ Entity・置く・プレハブを出す）: 消す／写しから作り直す。
	/// - 消した（子ごと）: 写しから作り直す／消す。
	/// 作り直すとエンティティの番号が変わるので、残りの手順の中の古い番号を新しい番号に付け替える。
	/// **構造を変える（部品を外す・消す・作る）ので、Undo / Redo は更新の頭で呼ぶこと**（SceneEditor は予約して ApplyPending で呼ぶ）。
	/// ゲームの更新で変わった値（動いた位置など）は手順に入らない。戻すと、その手順の前の値に戻る。
	/// シーンを読み直したら空にする（番号が全部変わるため）。
	/// </remarks>
	class EditorHistory {
	public:
		// --- 写し ---
		/// <summary>エンティティ1つの写し（名前・部品の値・登録されていない部品・プレハブの印）</summary>
		struct Snapshot {
			EntityId id = kInvalidEntity;
			std::string name;
			/// <summary>{ "部品の名前": 値, ... }（付けた順）</summary>
			nlohmann::ordered_json components;
			Entity::PrefabLink prefab;
			bool operator==(const Snapshot& other) const;
		};

		/// <summary>エンティティ1つの写しを取る</summary>
		static Snapshot Capture(const Entity& entity);
		/// <summary>写しから、写しと同じ番号で作る（再生を止めて写しへ戻すとき。その番号は空いていること）</summary>
		static Entity& Restore(World& world, const Snapshot& snapshot);
		/// <summary>`root` と子・孫と、同じプレハブから出た部品の写し（World に入っている順）</summary>
		static std::vector<Snapshot> CaptureTree(const World& world, Entity& root);

		// --- 記録する ---
		/// <summary>値を変えた。`before` は変える前の写し。後の写しは今の World から取る。何も変わっていなければ残さない</summary>
		void RecordModify(const std::string& label, std::vector<Snapshot> before, const World& world);
		/// <summary>作った（作った後で呼ぶ）。`ids` は作ったもの全部（プレハブなら部品も）</summary>
		void RecordCreate(const std::string& label, const World& world, const std::vector<EntityId>& ids);
		/// <summary>消す（消す前に呼ぶ）。写しは CaptureTree で取ったもの</summary>
		void RecordDelete(const std::string& label, std::vector<Snapshot> before);

		// --- 元に戻す・やり直す ---
		bool CanUndo() const { return cursor_ > 0; }
		bool CanRedo() const { return cursor_ < actions_.size(); }
		/// <summary>次に戻す手順の名前（無ければ空）</summary>
		std::string UndoLabel() const;
		std::string RedoLabel() const;
		/// <summary>戻す。戻せたら true（更新の頭で呼ぶ）</summary>
		bool Undo(World& world);
		bool Redo(World& world);
		/// <summary>手順を全部捨てる（保存してから変えたことは覚えておく）</summary>
		void Clear();

		// --- 再生中の印・手順の様子 ---
		/// <summary>
		/// 再生を始めた所の印。止めたら `EndPlayMark` で、再生中に積んだ手順を外して印の所へ戻す
		/// （再生を止めると World は再生する前の写しに戻るので、再生中の手順は消えた状態への変更になる）
		/// </summary>
		void BeginPlayMark();
		/// <summary>
		/// 印の所へ戻す。再生中に戻す・やり直すをした（番号の付け替えや、印より前の手順を書き換えた）ときは
		/// つじつまが合わないので全部捨てる
		/// </summary>
		void EndPlayMark();
		/// <summary>手順の名前を古い順に（窓口の editor.history）</summary>
		std::vector<std::string> Labels() const;
		size_t GetCursor() const { return cursor_; }
		/// <summary>今いる手順の番号（最初なら 0）。手順が増えた・戻した・やり直したら変わる</summary>
		uint64_t CurrentSerial() const;

		// --- 保存したか ---
		/// <summary>
		/// 最後に保存（か読み直し）してから変えたか。**今いる手順が、保存したときの手順と違えば変えた**とみなす
		/// （戻して保存した所に着けば、変えていない）。手順を捨てても（Clear）変えたことは覚えている
		/// </summary>
		bool IsDirty() const;
		/// <summary>保存した・ファイルから読み直した</summary>
		void MarkSaved();
		/// <summary>手順に残らない変更をした（別名で保存する前の新しいシーンなど）</summary>
		void MarkDirty() { forcedDirty_ = true; }

	private:
		// --- 手順 ---
		enum class Kind { Modify, Create, Delete };
		struct Action {
			Kind kind;
			std::string label;
			std::vector<Snapshot> before;
			std::vector<Snapshot> after;
			/// <summary>手順ごとに違う番号（保存した所に居るかを比べる）</summary>
			uint64_t serial = 0;
		};

		uint64_t nextSerial_ = 0;
		uint64_t savedSerial_ = 0;
		bool forcedDirty_ = false;

		// --- 内部の道具 ---
		/// <summary>手順を1つ積む（やり直しの分は捨てる。多すぎたら古い物を押し出す）</summary>
		void Push(Action action);
		/// <summary>写しを今いるエンティティに当てる（名前・部品の付け外しと値）</summary>
		static void Apply(World& world, Entity& entity, const Snapshot& snapshot);
		/// <summary>写しから作り直し、番号を付け替える</summary>
		void Recreate(World& world, const std::vector<Snapshot>& snapshots);
		static void DestroyAll(World& world, const std::vector<Snapshot>& snapshots);
		void Remap(EntityId from, EntityId to);

		// --- 持っている値 ---
		std::vector<Action> actions_;
		/// <summary>ここより前が戻せる手順、ここから後がやり直せる手順</summary>
		size_t cursor_ = 0;
		/// <summary>再生を始めたときの手順の数と位置。再生中だけ使う</summary>
		bool inPlay_ = false;
		size_t playMarkSize_ = 0;
		size_t playMarkCursor_ = 0;
		/// <summary>再生中に、印より前の手順に触った（印の所へ戻せない）</summary>
		bool playMarkBroken_ = false;
		static constexpr size_t kMaxActions = 200;
	};
}
