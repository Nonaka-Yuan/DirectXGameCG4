#pragma once
#include "World.h"
#include "externals/nlohmann/json.hpp"
#include <string>
#include <vector>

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
		/// <summary>エンティティ1つの写し（名前・部品の値・登録されていない部品・プレハブの印）</summary>
		struct Snapshot {
			EntityId id = kInvalidEntity;
			std::string name;
			/// <summary>{ "部品の名前": 値, ... }（付けた順）</summary>
			nlohmann::ordered_json components;
			Entity::PrefabLink prefab;
			bool operator==(const Snapshot& other) const;
		};

		static Snapshot Capture(const Entity& entity);
		/// <summary>`root` と子・孫と、同じプレハブから出た部品の写し（World に入っている順）</summary>
		static std::vector<Snapshot> CaptureTree(const World& world, Entity& root);

		/// <summary>値を変えた。`before` は変える前の写し。後の写しは今の World から取る。何も変わっていなければ残さない</summary>
		void RecordModify(const std::string& label, std::vector<Snapshot> before, const World& world);
		/// <summary>作った（作った後で呼ぶ）。`ids` は作ったもの全部（プレハブなら部品も）</summary>
		void RecordCreate(const std::string& label, const World& world, const std::vector<EntityId>& ids);
		/// <summary>消す（消す前に呼ぶ）。写しは CaptureTree で取ったもの</summary>
		void RecordDelete(const std::string& label, std::vector<Snapshot> before);

		bool CanUndo() const { return cursor_ > 0; }
		bool CanRedo() const { return cursor_ < actions_.size(); }
		/// <summary>次に戻す手順の名前（無ければ空）</summary>
		std::string UndoLabel() const;
		std::string RedoLabel() const;
		/// <summary>戻す。戻せたら true（更新の頭で呼ぶ）</summary>
		bool Undo(World& world);
		bool Redo(World& world);
		void Clear();
		/// <summary>手順の名前を古い順に（窓口の editor.history）</summary>
		std::vector<std::string> Labels() const;
		size_t GetCursor() const { return cursor_; }

	private:
		enum class Kind { Modify, Create, Delete };
		struct Action {
			Kind kind;
			std::string label;
			std::vector<Snapshot> before;
			std::vector<Snapshot> after;
		};

		void Push(Action action);
		/// <summary>写しを今いるエンティティに当てる（名前・部品の付け外しと値）</summary>
		static void Apply(Entity& entity, const Snapshot& snapshot);
		/// <summary>写しから作り直し、番号を付け替える</summary>
		void Recreate(World& world, const std::vector<Snapshot>& snapshots);
		static void DestroyAll(World& world, const std::vector<Snapshot>& snapshots);
		void Remap(EntityId from, EntityId to);

		std::vector<Action> actions_;
		/// <summary>ここより前が戻せる手順、ここから後がやり直せる手順</summary>
		size_t cursor_ = 0;
		static constexpr size_t kMaxActions = 200;
	};
}
