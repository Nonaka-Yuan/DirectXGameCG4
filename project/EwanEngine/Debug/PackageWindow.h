#pragma once

namespace EwanEngine::PackageWindow {

	/// <summary>
	/// 配布物を作る窓（エディタのメニューの File →「配布物を作る...」）。中身は `project/tools/package/package.mjs` を呼ぶだけ。
	/// </summary>
	/// <remarks>
	/// - 作る仕組みは package.mjs の1か所に置き、この窓は「選ぶ・押す・流れを見る・できた物を開く」だけ（同じ物を C++ に2つ書かない）。
	///   ゲーム・構成・pdb・project/・起動テスト・先にビルド を選び、node を裏で走らせて出力を窓に流す。
	/// - 出力は `generated/package/<ゲーム>_<構成>/`（package.mjs の既定）。
	/// - node は子のプロセスごとジョブに入れる。やめる・エディタを閉じると、ビルドや起動テストの子まで止まる。
	/// - リポジトリの中の exe（package.mjs と node がある PC）でだけ使える。配った exe では「使えない」と出す。
	/// - 窓口の命令 `package.show` / `package.run` / `package.status` / `package.cancel`（ImGui が無くても動く）。
	/// 設計は docs/design/games.md の「配る」。
	/// </remarks>

	/// <summary>窓口の命令とコマンドパレットの命令を足す（Application が起動時に1回）</summary>
	void Initialize();
	/// <summary>窓を出す</summary>
	void Open();
	/// <summary>毎フレーム（Debug だけ描く）。走っている node の出力もここで受け取る</summary>
	void Draw();
}
