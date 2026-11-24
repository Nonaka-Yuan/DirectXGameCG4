#pragma once
#include <memory>
#include <string>
#include <vector>

#include "ECS/IComponent.h"
#include "InputMap.h"
#include "Math/MyMath.h"

namespace EwanEngine {

	//=============================================================================
	// InputActionState（操作1つぶんの状態）
	//=============================================================================


	/// <summary>
	/// 操作1つぶんの、このフレームの状態。
	/// </summary>
	/// <remarks>
	/// **入力元（人間・AI）が書くのは `source` だけ。** 残りは `InputCommandSystem` が `source` から作ります。
	/// 使う側（動かすシステム）は `down` から下だけを読んでください。
	/// </remarks>
	struct InputActionState {
		/// <summary>入力元が毎フレーム書く生の値。判定のあと空に戻るので、書かなかったフレームは「何も押していない」</summary>
		struct Source {
			bool down = false;
			MyMath::Vector2 axis = { 0.0f, 0.0f };
		} source;

		// --- ここから下は InputCommandSystem が作る ---
		/// <summary>押している（2軸は半分より倒している）</summary>
		bool down = false;
		/// <summary>2軸の値（長さ1まで）。ボタンは押していれば (0, 1)</summary>
		MyMath::Vector2 axis = { 0.0f, 0.0f };
		/// <summary>押した瞬間（2軸は別の方向へ入れ直した瞬間も）</summary>
		bool pressed = false;
		bool released = false;
		/// <summary>猶予の秒数内の2回目（2軸は同じ方向の2回目）</summary>
		bool doubleTap = false;
		/// <summary>1回目のあと2回目が来ないまま猶予が過ぎた。押した瞬間より `doubleTapSeconds` 秒遅れて立つ</summary>
		bool singleTap = false;
		/// <summary>doubleTap / singleTap の方向（2軸のみ。8方向に丸めた単位ベクトル）</summary>
		MyMath::Vector2 tapDirection = { 0.0f, 0.0f };

		/// <summary>判定のための前フレームまでの記憶</summary>
		struct Memory {
			bool down = false;
			int direction = -1;
			int tapDirection = -1;
			/// <summary>2回目を待つ残りの秒</summary>
			float secondsLeft = 0.0f;
		} memory;

		/// <summary>インスペクタで1フレームだけの判定を見るための回数（ゲームの挙動には使わない）</summary>
		struct Counts {
			int pressed = 0;
			int doubleTap = 0;
			int singleTap = 0;
		} counts;
	};

	//=============================================================================
	// InputCommand 部品
	//=============================================================================


	/// <summary>
	/// そのフレームの操作（AIも人間もここにだけ書く）。どの操作があるかは `map` の JSON が決めます。
	/// </summary>
	class InputCommandComponent : public IComponent {
	public:
		std::string map = "resources/input/default.json";

		struct Runtime {
			/// <summary>InputMapLibrary が配る表（同じファイルを使う物で共有。保存・書き換えで差し替わる。書き換えない）</summary>
			std::shared_ptr<InputMap> map;
			std::string loadedPath;
			/// <summary>map の actions と同じ並び</summary>
			std::vector<InputActionState> actions;
			bool reloadRequested = false;

			/// <summary>
			/// 外から入れた入力（窓口の input.press）。OS のキーを通さず source に足すので、人の操作と混ざらず、
			/// 何回の更新のあいだ押すかも決まる（同じ命令なら毎回同じ結果）
			/// </summary>
			struct Injection {
				int action = -1;
				bool down = false;
				MyMath::Vector2 axis = { 0.0f, 0.0f };
				/// <summary>押しておく残りの更新の回数（秒から直したもの）</summary>
				int updatesLeft = 0;
			};
			std::vector<Injection> injections;
			/// <summary>C# の SetInput で打ち間違えた名前（問題として1回だけ報告するため）</summary>
			std::vector<std::string> reportedUnknown;
		} runtime;

		// --- 保存と Inspector ---
		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
		void Inspect() override;

		// --- 名前で引く ---
		/// <summary>名前で引きます。無い名前なら nullptr（JSON の書き間違いでも落ちない）</summary>
		const InputActionState* Find(const std::string& name) const;
		InputActionState* Find(const std::string& name);

		// --- 使う側が読む ---
		/// <summary>無い名前なら既定値（押していない）</summary>
		bool Down(const std::string& name) const;
		bool Pressed(const std::string& name) const;
		MyMath::Vector2 Axis(const std::string& name) const;

		// --- 入力元が書く ---
		/// <summary>入力元が使う。無い名前は無視</summary>
		void WriteDown(const std::string& name, bool down);
		void WriteAxis(const std::string& name, const MyMath::Vector2& axis);
	};

	//=============================================================================
	// PlayerInput 部品
	//=============================================================================


	/// <summary>キーボードとパッドから同じエンティティの InputCommand に書く（人間の入力元）</summary>
	class PlayerInputComponent : public IComponent {
	public:
		/// <summary>XInput のパッド番号（0〜3）。キーボードはどの番号でも読みます</summary>
		int pad = 0;
		bool enabled = true;

		struct Runtime {
			/// <summary>
			/// 狙い（Mouse.Aim のある2軸）に、最後に触ったのがマウスか。マウスを動かすと true、
			/// 同じ操作のほかの割り当て（スティック・キー）に値が入ると false。保存しない
			/// </summary>
			bool usingMouse = false;
		}runtime;

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
		void Inspect() override;
	};

	//=============================================================================
	// CommandMove 部品
	//=============================================================================


	/// <summary>
	/// InputCommand の2軸で地面の上を動く。CharacterBody があれば、それに速さを頼む（壁で止まる・坂を上る）。
	/// </summary>
	class CommandMoveComponent : public IComponent {
	public:
		/// <summary>読む操作の名前（InputCommand の map にあるもの）</summary>
		std::string action = "Move";
		/// <summary>1秒に進む距離（× DeltaTime で進める）</summary>
		float speed = 6.0f;
		/// <summary>true: 前は画面の奥（active なカメラから見た向き）。false: 前は常に +Z</summary>
		bool cameraRelative = true;
		/// <summary>進む向きへ体を向ける（Y 軸回り）</summary>
		bool faceMove = true;
		/// <summary>false の間は動かない（攻撃の間など）</summary>
		bool enabled = true;

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
		void Inspect() override;
	};
}
