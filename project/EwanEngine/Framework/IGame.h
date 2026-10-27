#pragma once
#include <functional>
#include <memory>

namespace EwanEngine {

	/// <summary>
	/// エンジンに差し込むゲーム1本。**メインループはエンジンが持ち、ゲームはこれを実装するだけ**です。
	/// </summary>
	/// <remarks>
	/// 入力・音・フレームの歩調・ImGui の開始と終了・描画先の用意はエンジンがやります。
	/// `Update` の前には `Input` と `Audio` が進んでいます。
	///
	/// コンストラクタではエンジンに触らないでください（まだ起動していません）。準備は `Initialize` で。
	/// </remarks>
	class IGame {
	public:
		virtual ~IGame() = default;

		/// <summary>ウィンドウのタイトル</summary>
		virtual const wchar_t* GetTitle() const = 0;

		/// <summary>
		/// 素材のフォルダ名。`<これ>/resources` を持つフォルダが作業ディレクトリになります。
		/// </summary>
		/// <remarks>ゲームのコードからは今までどおり `"resources/..."` で読めます。</remarks>
		virtual const wchar_t* GetAssetFolder() const = 0;

		virtual void Initialize() = 0;

		/// <summary>
		/// 片付け。**GPUの完了を待った後に呼ばれます。** 読んだ表やキャッシュもここで空にしてください。
		/// </summary>
		/// <remarks>テクスチャ・モデル・アニメーションのキャッシュはこの後エンジンが空にします。</remarks>
		virtual void Finalize() = 0;

		/// <summary>60Hz固定の更新1回ぶん</summary>
		virtual void Update() = 0;

		/// <summary>描画1回ぶん（描画先はエンジンが用意済み）</summary>
		virtual void Draw() = 0;

		virtual void DrawImGui() {}

		/// <summary>true を返すとアプリが終わります</summary>
		virtual bool WantsQuit() const { return false; }

		/// <summary>
		/// 起動したときに枠なしのフルスクリーンで始めるか。
		/// </summary>
		/// <remarks>始まった後は F11 でウィンドウと切り替えられます（ゲームを作り直しても今の状態のまま）。</remarks>
		virtual bool StartsFullscreen() const { return false; }
	};

	using GameFactory = std::function<std::unique_ptr<IGame>()>;
}
