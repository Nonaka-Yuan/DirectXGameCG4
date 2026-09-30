#pragma once

namespace EwanEngine {

	/// <summary>
	/// シーンを切り替えるときの演出（暗転・扉など）。シーンとは別の部品です。
	/// </summary>
	/// <remarks>
	/// 流れは「Out で画面を覆う → 覆い切った瞬間に古いシーンを外して新しいシーンを入れる → In で明ける」。
	/// **遷移のあいだもシーンの更新は止まりません**（明けるあいだに戦場を動かしておくため）。
	/// 入力を受けたくないシーンは `SceneManager::IsTransitioning` を見てください。
	/// </remarks>
	class ISceneTransition {
	public:
		enum class Stage {
			/// <summary>覆っていく</summary>
			Out,
			/// <summary>明けていく</summary>
			In,
		};

		virtual ~ISceneTransition() = default;

		/// <summary>段階の長さ（フレーム）。0なら、その段階ごと飛ばします</summary>
		virtual int GetFrames(Stage stage) const = 0;

		/// <summary>
		/// 更新1回ぶん。frame はその段階に入ってからの数です。
		/// </summary>
		/// <remarks>Out は 1〜長さ、In は 1〜長さ。</remarks>
		virtual void Update(Stage stage, int frame) { (void)stage; (void)frame; }

		/// <summary>覆い切った瞬間。古いシーンを外す直前に呼ばれます</summary>
		virtual void OnCovered() {}

		/// <summary>
		/// シーンの上に重ねて描きます。
		/// </summary>
		/// <remarks>In の frame は 0 から始まります（切り替えた直後の描画で、まだ覆ったままの絵を出すため）。</remarks>
		virtual void Draw(Stage stage, int frame) = 0;
	};
}
