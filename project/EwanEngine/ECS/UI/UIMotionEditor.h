#pragma once
#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include "UIMotion.h"

/// UI パネルの下のタイムラインの中身（ImGui に依存しない。パネルと窓口の uimotion.* が同じ関数を呼ぶ）。docs/design/ui_editor.md の ③c。
///
/// - 開いた動きのファイルを手元に写して直し、**保存したときだけファイルへ書く**（エフェクトエディタと同じ。書いたら UIMotionLibrary が読み直し、
///   流れている同じ動きも変わる）。元に戻す / やり直すはファイルの中身の写しで持つ（シーンの履歴とは別）。
/// - 見せ方: 「対象」の UI に、今の時刻で止めて重ねる（UIMotions::preview）。保存してある値は変わらない。
/// - 録画: 入れている間、パネルと Inspector で変えた値が今の時刻のキーになる（RecordScope。状態を直す UIStates::EditScope と同じ形）。

namespace EwanEngine {

	class World;

	class UIMotionEditor {
	public:
		// --- 開く・閉じる・保存 ---
		/// <summary>名前の動きを開く（ファイルが無ければ新しい空の動き）。root はトラックの対象の基準（流す物）</summary>
		void Open(const std::string& name, EntityId root);
		void Close();
		bool IsOpen() const { return asset_ != nullptr; }
		const std::string& Name() const { return name_; }
		std::shared_ptr<UIMotionAsset> Asset() const { return asset_; }
		EntityId Root() const { return root_; }
		void SetRoot(EntityId root) { root_ = root; }
		bool IsDirty() const { return dirty_; }
		/// <summary>ファイルへ書く（resources/ui/motions/名前.uimotion.json）。書けなければ false と理由</summary>
		bool Save(std::string* error = nullptr);

		// --- 時刻・流す・録画・見せ方 ---
		float Time() const { return time_; }
		void SetTime(float seconds);
		bool IsPlaying() const { return playing_; }
		void SetPlaying(bool playing) { playing_ = playing; }
		/// <summary>止めて頭（0 秒）へ（Game ビューの停止と同じく、始めの見た目に戻す）</summary>
		void Stop() { playing_ = false; SetTime(0.0f); }
		/// <summary>流している間、時刻を進める（ループなら頭へ、でなければ終わりで止まる）</summary>
		void Tick(float dt);

		bool IsRecording() const { return recording_; }
		void SetRecording(bool on) { recording_ = on; }

		/// <summary>今の対象と時刻で UIMotions::preview を決める（開いていなければ見せない）</summary>
		void ApplyPreview() const;

		// --- 直す（どれも元に戻せる） ---
		void SetLength(float seconds);
		void SetLoop(bool loop);
		void SetHold(bool hold);
		void SetGameTime(bool gameTime);
		/// <summary>キーの時刻を変える（並べ直す）。新しい番号を返す（無ければ -1）</summary>
		int MoveKey(int track, int key, float seconds);
		bool SetEase(int track, int key, const std::string& ease);
		bool RemoveKey(int track, int key);
		bool RemoveTrack(int track);
		/// <summary>キーを打つ（同じ時刻にあれば書き換える）。トラックの番号を返す</summary>
		int SetKey(const std::string& target, UIChannel::Id channel, float seconds, const UIMotionAsset::Value& value);
		/// <summary>キーの値を変える</summary>
		bool SetKeyValue(int track, int key, const UIMotionAsset::Value& value);
		/// <summary>カーブで点をつかんで動かす: 時刻と値を一緒に（ドラッグの間は元に戻すを1つにまとめる）。新しい番号を返す（無ければ -1）</summary>
		int DragKey(int track, int key, float seconds, const UIMotionAsset::Value& value);
		/// <summary>トラックのその時刻にキーを足す（値は今のカーブの値。形を変えない）。キーの番号を返す</summary>
		int AddKey(int track, float seconds);

		// --- 元に戻す・やり直す ---
		bool CanUndo() const { return !undo_.empty(); }
		bool CanRedo() const { return !redo_.empty(); }
		void Undo();
		void Redo();
		/// <summary>直す前に呼ぶ（写しを積む）。kind が同じで 0.4 秒以内なら、まとめて1つ（ドラッグの途中で積み過ぎない）</summary>
		void PushUndo(const char* kind);

		// --- 録画 ---
		/// <summary>root から entity への子の名前の並び（"Panel/Title"。root なら ""）。root の子孫でなければ false</summary>
		bool PathFrom(World& world, const Entity& entity, std::string& out) const;
		/// <summary>録画できるか（開いていて、録画中で、entity が対象かその子孫）</summary>
		bool CanRecord(World& world, const Entity& entity) const;

		/// <summary>
		/// 録画の入れ替え: 作ると部品に「今の時刻の見た目」を入れ、いつもの編集を通す。End で変わった値をキーにして（保存してある値からのずれに直す）、部品を戻す。
		/// 新しいトラックを今の時刻（0 でない）で作ったときは、頭（0 秒）に「何もしない」キーも打つ（そこから動くように）
		/// </summary>
		class RecordScope : public UIEditRedirect {
		public:
			RecordScope(UIMotionEditor& editor, Entity& entity, std::string path);
			~RecordScope() override;
			void End() override;
		private:
			UIMotionEditor* editor_;
			Entity* entity_;
			std::string path_;
			UIShown authored_;
			UIShown wanted_;
			bool ended_ = false;
		};
		/// <summary>録画できなければ nullptr</summary>
		std::unique_ptr<UIEditRedirect> BeginRecord(World& world, Entity& entity);

		/// <summary>この時刻に、この対象とチャンネルを重ねた見た目（保存してある値 ＋ 開いている動き）</summary>
		UIShown ShownAt(const Entity& entity, const std::string& path, float seconds) const;

	private:
		void Changed();

		std::string name_;
		std::shared_ptr<UIMotionAsset> asset_;
		EntityId root_ = kInvalidEntity;
		float time_ = 0.0f;
		bool playing_ = false;
		bool recording_ = false;
		bool dirty_ = false;
		std::vector<nlohmann::json> undo_;
		std::vector<nlohmann::json> redo_;
		std::string lastUndoKind_;
		std::chrono::steady_clock::time_point lastUndoTime_{};
	};
}
