#pragma once
#include <filesystem>
#include <string>

namespace EwanEngine {

	/// <summary>
	/// exe の場所から上へ辿って、エンジンのフォルダ（`EwanEngine/shaders` を持つ所）を探します。
	/// </summary>
	/// <remarks>
	/// **作業ディレクトリには頼りません。** Visual Studio から起動しても、exe をダブルクリックしても同じ場所が見つかります。
	/// 配布するときは exe の横に `EwanEngine/`（shaders と resources）を置けば同じ規則で見つかります。
	/// </remarks>
	bool InitializeAssetPaths();

	/// <summary>
	/// ゲームのフォルダ（`<folderName>/resources` を持つ所）を探し、**作業ディレクトリをそこにします。**
	/// </summary>
	/// <remarks>
	/// ゲームのコードは今までどおり `"resources/..."` と書けば自分の素材が読めます。
	/// ImGui の保存（レイアウトのJSONなど）も、コピーではなくリポジトリの本物へ書き戻されます。
	/// </remarks>
	bool SetGameRoot(const std::wstring& folderName);

	/// <summary>
	/// ゲームのフォルダを並べた `Games/`（exe の場所から上へ辿って最初に見つかった物）。無ければ空。
	/// 中の `Games/<名前>/game.json` が1本のゲーム（GameCatalog）
	/// </summary>
	std::filesystem::path FindGamesFolder();
	/// <summary>exe のあるフォルダ</summary>
	std::filesystem::path GetExecutableDirectory();

	const std::filesystem::path& GetEngineRoot();
	const std::filesystem::path& GetGameRoot();

	/// <summary>
	/// エンジン自身の素材（シェーダ・既定の白テクスチャなど）のパス。UTF-8。
	/// </summary>
	/// <remarks>
	/// **作業ディレクトリ（＝ゲームのフォルダ）からの相対パスで返します**（例: `../EwanEngine/resources/white1x1.png`）。
	/// 絶対パスにすると、リポジトリの場所に日本語が入っていたときに `std::ifstream` などで読めなくなるためです。
	/// </remarks>
	std::string EngineAsset(const std::string& relativePath);
	std::wstring EngineAssetW(const std::wstring& relativePath);

	/// <summary>パスがエンジンの素材を指しているか。ゲームを片付けるときに残すものの判定に使います</summary>
	bool IsEngineAsset(const std::string& path);
}
