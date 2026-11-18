#pragma once
#include <map>
#include <string>
#include <vector>

#include "ECS/IComponent.h"
#include "ECS/Entity.h"
#include "UIComponents.h"
#include "Math/MyMath.h"

/// 状態ごとの見た目（hover / pressed などで Normal と違う値だけを書き、切り替えをなめらかにつなぐ）。docs/design/ui_editor.md の「③」。
///
/// **保存してある値（UIRect・Image・Label の値）は書き換えない。** 状態を重ねた値は「見た目の値」（`UIShown`。保存しない）に持ち、
/// 四角を解くとき（UILayout の shown）と描くとき（UISystem::DrawTo）にだけ使う。C# の GetComponent や窓口の entity.get が読むのは保存してある値。

namespace EwanEngine {

	class World;

	//=============================================================================
	// 編集の入れ替えの共通の形（UIEditRedirect）
	//=============================================================================


	/// <summary>
	/// エディタの「いつもの編集を、保存してある値ではない所へ入れる」入れ替えの共通の形（状態を直す EditScope・動きの録画 UIMotionEditor::RecordScope）。
	/// 作ると部品に別の値を入れ、End で変わった値を行き先へ写して部品を元に戻す
	/// </summary>
	class UIEditRedirect {
	public:
		virtual ~UIEditRedirect() = default;
		virtual void End() = 0;
	};

	//=============================================================================
	// チャンネル（UIChannel）
	//=============================================================================


	/// <summary>動かせる値（チャンネル）。名前は「部品.キー」（JSON のキーと同じ）</summary>
	namespace UIChannel {
		enum class Id { Position, Size, Pivot, Scale, Opacity, Visible, ImageColor, FillAmount, Texture, LabelColor, ShadowColor, FontSize, Text };
		enum class Kind { Float, Vector2, Color, Bool, String };
		struct Info {
			Id id;
			const char* name;
			/// <summary>持っている部品（"UIRect" / "Image" / "Label"）</summary>
			const char* component;
			Kind kind;
			/// <summary>なめらかにつなぐか（false は切り替わる時に替わる）</summary>
			bool interpolate;
			/// <summary>エディタに出す日本語</summary>
			const char* label;
		};
		const std::vector<Info>& All();
		const Info* Find(const std::string& name);
		const Info& Get(Id id);
		/// <summary>この物が持っている部品の値か（Image の無い物に Image.color は無い）</summary>
		bool Applies(const Entity& entity, Id id);

		/// <summary>JSON の値を見た目の値へ。型が違えば false（何もしない）</summary>
		bool Apply(UIShown& shown, Id id, const nlohmann::json& value);
		nlohmann::json Read(const UIShown& shown, Id id);
		/// <summary>見た目の値の1つを、部品（保存する値）へ書く。部品が無ければ何もしない。エディタの「状態を直す」が使う</summary>
		void Store(Entity& entity, Id id, const UIShown& shown);
		/// <summary>同じ値か（数は 1/1000 まで同じとみなす。動かした計算の丸めで、変えていない値を変えたことにしない）</summary>
		bool Same(const nlohmann::json& a, const nlohmann::json& b);
		/// <summary>a → b を t（0〜1）で混ぜる。つながない値は b</summary>
		UIShown Lerp(const UIShown& a, const UIShown& b, float t);
	}

	//=============================================================================
	// 緩急（UIEase）
	//=============================================================================


	/// <summary>緩急の名前（linear / in / out / inOut / outBack / outElastic / outBounce / step）</summary>
	namespace UIEase {
		bool IsKnown(const std::string& name);
		/// <summary>t（0〜1）→ 進み具合。outBack などは 1 を少し超える</summary>
		float Evaluate(const std::string& name, float t);
		const std::vector<const char*>& Names();
	}

	//=============================================================================
	// UIStates 部品
	//=============================================================================


	/// <summary>
	/// 状態ごとの見た目。状態の名前をキーに、Normal と違う値だけを書く。状態が変わると、その値へ seconds 秒でなめらかに移る。
	/// </summary>
	/// <remarks>
	/// ```json
	/// "UIStates": { "seconds": 0.08, "ease": "out",
	///   "hover": { "UIRect.scale": [1.05, 1.05] },
	///   "pressed": { "UIRect.scale": [0.95, 0.95], "seconds": 0.04 } }
	/// ```
	/// - 今の状態は、自分から親へ辿って最初に見つかった「C# の SetUIState で決めた状態」か「Button の状態」（normal / hover / pressed / disabled）。
	///   だからボタンの中の文字にも UIStates を付ければ、ボタンに乗ったときに文字も変わる。
	/// - 書いていない状態は normal と同じ（何も上書きしない）。`seconds` / `ease` / `state` は状態の名前に使えない。
	/// - 状態の中の `seconds` / `ease` は、その状態へ移るときに使う。
	/// - Button の色（normalColor など）は、UIStates の付いた物には掛けない（二重になるため）。
	/// </remarks>
	class UIStatesComponent : public IComponent {
	public:
		struct State {
			/// <summary>「部品.キー」→ 値</summary>
			nlohmann::json values = nlohmann::json::object();
			/// <summary>この状態へ移る秒。負なら部品の seconds</summary>
			float seconds = -1.0f;
			/// <summary>この状態へ移る緩急。空なら部品の ease</summary>
			std::string ease;
		};
		float seconds = 0.08f;
		std::string ease = "out";
		std::map<std::string, State> states;

		struct Runtime {
			/// <summary>C# の SetUIState で決めた状態（空なら Button から）。保存しない</summary>
			std::string forced;
			/// <summary>今の状態</summary>
			std::string current = "normal";
			bool started = false;
			/// <summary>移り始めたときの見た目と、今の見た目</summary>
			UIShown from;
			UIShown shown;
			float elapsed = 0.0f;
			float duration = 0.0f;
			std::string easeName = "out";
			/// <summary>読んだときに見つけたおかしな所（UISystem が1回だけ問題として報告する）</summary>
			std::vector<std::string> problems;
			bool reported = false;
		} runtime;

		/// <summary>組み込みの状態の名前（エディタの一覧の頭に出す）</summary>
		static const std::vector<const char*>& BuiltinStates();
		/// <summary>状態の名前に使えない（部品の設定の）キーか</summary>
		static bool IsReservedKey(const std::string& key);

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
		void Inspect() override;
	};

	//=============================================================================
	// 状態を決めて進める（UIStates）
	//=============================================================================


	/// <summary>状態を決めて、見た目の値を進める（UISystem::Update が呼ぶ）</summary>
	namespace UIStates {
		/// <summary>エディタの UI パネルで「この物（と子）をこの状態で見せる」。active でなければ何もしない</summary>
		struct Preview {
			bool active = false;
			EntityId entity = kInvalidEntity;
			std::string state;
		};
		/// <summary>UI パネルが毎フレーム決める（シーンを読み直しても残るよう static）</summary>
		inline Preview preview;

		/// <summary>全部の UIStates を1刻み進める（dt は本当の時間。スロー・ヒットストップ・一時停止に従わない）</summary>
		void Update(World& world, float dt);
		/// <summary>見た目の値（状態と動きを重ねた値。どちらも無ければ nullptr = 保存してある値のまま）</summary>
		const UIShown* ShownOf(const Entity& entity);
		/// <summary>その状態にしたときの見た目（保存してある値 ＋ その状態の上書き。つなぎの途中ではなく、行き着く値）</summary>
		UIShown Target(const Entity& entity, const std::string& state);
		/// <summary>今の状態の名前を決める（自分から親へ辿って、プレビュー → C# の SetUIState → Button）</summary>
		std::string StateOf(World& world, const Entity& entity);

		/// <summary>
		/// エディタで「その状態の見た目を直す」間の入れ替え。作ると部品（保存する値）にその状態の値を入れ、いつもの編集（Inspector・UI パネル）を通す。
		/// 壊すときに、変わった値をその状態の上書きへ写し（保存してある値と同じになったら上書きを消す）、部品を元の値に戻す。
		/// 状態の録画（③c）も同じ形で作る。
		/// </summary>
		class EditScope : public UIEditRedirect {
		public:
			EditScope(Entity& entity, std::string state);
			~EditScope() override;
			EditScope(const EditScope&) = delete;
			EditScope& operator=(const EditScope&) = delete;
			/// <summary>途中で終える（壊すときと同じ。2回目は何もしない）</summary>
			void End() override;
		private:
			Entity* entity_;
			std::string state_;
			UIShown authored_;
			UIShown target_;
			bool ended_ = false;
		};
	}
}
