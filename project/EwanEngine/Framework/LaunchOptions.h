#pragma once
#include <string>

namespace EwanEngine {

	/// <summary>
	/// 起動の引数。exe に付けて渡します（例: Sandbox.exe -smoke -frames 300 -screenshot logs/smoke.png）。
	/// </summary>
	/// <remarks>
	/// - `-smoke`        起動テスト。決めたフレーム数だけ回して終わる。終了コードは「問題」が 0 なら 0、あれば 1。
	///                   結果は logs/smoke.json にも書く
	/// - `-frames N`     起動テストで回す描画のフレーム数（既定 300）
	/// - `-screenshot P` 最後のフレームの絵を PNG で P に書く（起動テストのとき）
	/// - `-game NAME`    開くゲーム（Games/<NAME>/。GameCatalog）
	/// - `-scene P`      最初に開くシーンの JSON を差し替える（DataDrivenGame）
	/// - `-pipe NAME`    外からの操作の窓口のパイプ名（既定 ewanengine。同時に2つ動かすとき用）
	/// - `-test P`       操作の流れの自動テスト。P は台本の JSON かフォルダ。全部流して終わる。
	///                   終了コードは全部通れば 0、落ちたら 1。結果は logs/test.json（Debug / Development だけ）
	/// </remarks>
	struct LaunchOptions {
		/// <summary>-warp: ソフトウェアの GPU で描く（GPU の無い CI 用）。速さのため画面は縦横半分</summary>
		bool warp = false;
		/// <summary>-gpuvalidation: D3D12 の GPU 側の検査も入れる（Debug だけ。とても重い）</summary>
		bool gpuValidation = false;
		std::string test;
		bool smoke = false;
		int smokeFrames = 300;
		std::wstring screenshot;
		std::string scene;
		/// <summary>-game NAME: 開くゲーム（Games/<NAME>/）。無ければ前回のゲーム、それも無ければ最初の1つ（GameCatalog）</summary>
		std::string game;
		std::wstring pipeName = L"ewanengine";
	};

	/// <summary>exe の引数を読みます（最初に1回）</summary>
	void ParseLaunchOptions();
	const LaunchOptions& GetLaunchOptions();
}
