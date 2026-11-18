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

		// --- ゲームの名前とフォルダ ---
		/// <summary>ウィンドウのタイトル</summary>
		virtual const wchar_t* GetTitle() const = 0;

		/// <summary>
		/// 素材のフォルダ名。`<これ>/resources` を持つフォルダが作業ディレクトリになります。
		/// </summary>
		/// <remarks>ゲームのコードからは今までどおり `"resources/..."` で読めます。</remarks>
		virtual const wchar_t* GetAssetFolder() const = 0;

		// --- 初期化・終了 ---
		virtual void Initialize() = 0;

		/// <summary>
		/// 片付け。**GPUの完了を待った後に呼ばれます。** 読んだ表やキャッシュもここで空にしてください。
		/// </summary>
		/// <remarks>テクスチャ・モデル・アニメーションのキャッシュはこの後エンジンが空にします。</remarks>
		virtual void Finalize() = 0;

		// --- 更新・描画 ---
		/// <summary>固定の刻み（kFixedDeltaTime 秒）の更新1回ぶん</summary>
		virtual void Update() = 0;

		/// <summary>描画1回ぶん（描画先はエンジンが用意済み）。ゲームの絵（HDR）に描く</summary>
		virtual void Draw() = 0;

		/// <summary>画面の 2D（UI・場面の切り替えの絵）。`Draw` の絵をトーンマップした後の、画面の絵に描く</summary>
		virtual void DrawUI() {}

		// --- エディタ（ImGui。Debug だけ） ---
		virtual void DrawImGui() {}

		/// <summary>
		/// 画面の上のメニューバーの中身（`ImGui::BeginMenu` を並べる）。Debug だけ、エンジンがメニューバーを開いてから、どのパネルよりも先に呼ぶ
		/// </summary>
		virtual void DrawMainMenu() {}

		/// <summary>
		/// エディタの「Game」パネルの絵の上に重ねて描く（ギズモ・道具の切り替え）。Debug だけ、絵を置いた直後に呼ばれる。
		/// 絵の左上と大きさ（画面のピクセル）。ImGui の今の窓は「Game」パネル
		/// </summary>
		virtual void DrawGameViewOverlay(float left, float top, float width, float height) { (void)left; (void)top; (void)width; (void)height; }

		/// <summary>
		/// エディタの「Game」パネルの、絵の上の1行（再生・停止のボタンなど）。Debug だけ、絵を置く前に呼ばれる。
		/// ここで置いた分だけ絵の場所が下がる（絵に重ならない）。ImGui の今の窓は「Game」パネル
		/// </summary>
		virtual void DrawGameViewToolbar() {}

		/// <summary>
		/// 前のフレームで、絵の上に重ねた物（ギズモ）がマウスを使っていたか。true の間、エンジンは絵の上のクリックを
		/// 自分で受け止めない（受け止めると ImGuizmo が「ほかの物の上」と見なして掴めない）
		/// </summary>
		virtual bool GameViewOverlayWantsMouse() const { return false; }

		// --- 終わる・フルスクリーン ---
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
