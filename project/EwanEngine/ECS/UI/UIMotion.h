#pragma once
#include <array>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "ECS/IComponent.h"
#include "ECS/Entity.h"
#include "UIComponents.h"
#include "UIStates.h"

/// UI の動き（出入りの演出など。キーフレームの並び）。docs/design/ui_editor.md の「③」。
///
/// - 動きは `resources/ui/motions/<名前>.uimotion.json` に置き、名前で流す（エフェクト・アニメ・音と同じ）。
/// - **トラックの値は保存してある値からのずれ**（位置・大きさは足す、拡大・不透明度・色は掛ける）。だから同じ動きを色々な UI に使い回せる。
/// - 保存してある値は書き換えない。重ねた値は UIRect の runtime.shown（`UIMotions::Compose`）。
/// - 既定は本当の時間で進む（一時停止のメニューも動く）。`"gameTime": true` でゲームの時間に従う。
/// - イベントは音だけ。終わったかを C# から読めない（アニメーションと同じ決まり）。

namespace EwanEngine {

	class World;

	//=============================================================================
	// 動きのデータ（UIMotionAsset）
	//=============================================================================


	/// <summary>読んだ動き1つ</summary>
	struct UIMotionAsset {
		enum class Mode { Add, Multiply, Set };
		struct Value {
			std::array<float, 4> v = { 0.0f, 0.0f, 0.0f, 0.0f };
			std::string text;
			bool flag = false;
		};
		struct Key {
			float seconds = 0.0f;
			Value value;
			/// <summary>このキーから次のキーまでの緩急（UIEase の名前）</summary>
			std::string ease = "linear";
		};
		struct Track {
			/// <summary>流した物から見た子の名前（"Panel/Title"）。空なら流した物</summary>
			std::string target;
			UIChannel::Id channel = UIChannel::Id::Position;
			Mode mode = Mode::Add;
			/// <summary>時刻の順</summary>
			std::vector<Key> keys;
		};
		struct Sound {
			float seconds = 0.0f;
			std::string sound;
			float volume = 1.0f;
		};

		std::string name;
		float lengthSeconds = 0.0f;
		bool loop = false;
		bool gameTime = false;
		/// <summary>流し終えたら最後の値のまま残す</summary>
		bool hold = false;
		std::vector<Track> tracks;
		std::vector<Sound> sounds;

		// --- 重ね方 ---
		/// <summary>チャンネルの既定の重ね方（位置・大きさ・基準点は足す、拡大・不透明度・色は掛ける、ほかはその値にする）</summary>
		static Mode DefaultMode(UIChannel::Id channel);
		static const char* ModeName(Mode mode);

		// --- 保存・読み込み ---
		/// <summary>JSON から読む。おかしな所は problems へ（読めた所だけで動く）</summary>
		static std::shared_ptr<UIMotionAsset> Parse(const nlohmann::json& json, const std::string& name, std::vector<std::string>& problems);
		/// <summary>JSON へ書く（エディタの保存）。時間は秒で書く</summary>
		nlohmann::json ToJson() const;

		// --- 値の計算 ---
		/// <summary>トラックの t 秒の値</summary>
		static Value Evaluate(const Track& track, float seconds);
		/// <summary>値をチャンネルの重ね方で見た目の値へ重ねる</summary>
		static void ApplyTo(UIShown& shown, UIChannel::Id channel, Mode mode, const Value& value);
		/// <summary>見た目の値のチャンネルを、保存してある値からのずれに直す（録画: 欲しい見た目 → キーの値）</summary>
		static Value Relative(UIChannel::Id channel, Mode mode, const UIShown& wanted, const UIShown& authored);
		static Value FromJson(UIChannel::Id channel, const nlohmann::json& json, bool& ok);
		static nlohmann::json ToJson(UIChannel::Id channel, const Value& value);
		/// <summary>この重ね方で「何もしない」値（足すなら 0、掛けるなら 1、その値にするなら保存してある値）</summary>
		static Value Identity(UIChannel::Id channel, Mode mode, const UIShown& authored);
	};

	//=============================================================================
	// 動きの表（UIMotionLibrary）
	//=============================================================================


	/// <summary>動きを名前で引く表（`resources/ui/motions/` の `名前.uimotion.json`）。書き換わったら読み直す</summary>
	namespace UIMotionLibrary {
		inline constexpr const char* kFolder = "resources/ui/motions";
		inline constexpr const char* kExtension = ".uimotion.json";
		/// <summary>フォルダの中の名前（名前の順）</summary>
		std::vector<std::string> List();
		/// <summary>名前のファイルのパス（無ければ新しく作るときのパス）</summary>
		std::string PathOf(const std::string& name);
		/// <summary>名前で引く。無い・読めなければ nullptr（1回だけ問題として報告）</summary>
		std::shared_ptr<const UIMotionAsset> Get(const std::string& name);
		/// <summary>書き換えを見る（半秒に1回）。読み直した物があれば true</summary>
		bool Poll();
		/// <summary>その名前を忘れる（エディタで保存した後。次の Get で読み直す）</summary>
		void Forget(const std::string& name);
	}

	//=============================================================================
	// UIMotion 部品
	//=============================================================================


	/// <summary>
	/// 決まった時に動きを流す。`"show"`: 出たとき（シーンの始めに見えている物も）・`"hide"`: C# の HideUI で消すとき（流し終えてから消す）・
	/// `"states"`: その状態（UIStates と同じ名前）に入ったとき。流すのは再生中だけ
	/// </summary>
	class UIMotionComponent : public IComponent {
	public:
		std::string show;
		std::string hide;
		std::map<std::string, std::string> states;

		struct Runtime {
			/// <summary>見えているかを知っているか（再生を始めた最初の刻みで、見えている物に show を流すため false から）</summary>
			bool known = false;
			bool wasVisible = false;
			std::string lastState;
		} runtime;

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
		void Inspect() override;
	};

	//=============================================================================
	// 流す（UIMotions）
	//=============================================================================


	namespace UIMotions {
		/// <summary>流す。restart なら同じ動きを頭から（false なら流れていれば何もしない）。無い動きなら false</summary>
		bool Play(World& world, Entity& entity, const std::string& name, bool restart = true, bool hide = false);
		/// <summary>やめる（保存してある値に戻る）。流れていなければ false</summary>
		bool Stop(Entity& entity, const std::string& name);
		/// <summary>visible を true にする（流れている hide の動きはやめる）。show の動きは「出た」ので流れる</summary>
		void Show(Entity& entity);
		/// <summary>UIMotion の hide があれば流し終えてから、無ければすぐ visible を false にする</summary>
		void Hide(World& world, Entity& entity);

		/// <summary>決まった時に流す・進める・音（dt は本当の時間）</summary>
		void Update(World& world, float dt);
		/// <summary>保存してある値に、状態と動きを重ねて UIRect の runtime.shown を作る（Update の後）</summary>
		void Compose(World& world);

		/// <summary>流した物から見た子の名前（"Panel/Title"。プレハブの付け直しの "Title#2" も "Title" で）で探す</summary>
		Entity* FindTarget(World& world, Entity& root, const std::string& path);

		/// <summary>エディタのタイムライン: root に asset を seconds 秒の所で止めて重ねる（流れている物の上に）</summary>
		struct Preview {
			bool active = false;
			EntityId root = kInvalidEntity;
			std::shared_ptr<const UIMotionAsset> asset;
			float seconds = 0.0f;
		};
		inline Preview preview;
	}
}
