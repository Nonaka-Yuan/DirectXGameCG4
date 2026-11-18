#pragma once
#include <string>
#include <vector>

#include "EditorDragDrop.h"

/// 外のファイルをゲームの resources/ へ取り込む（コピーする）。エディタの Assets へのドラッグと、窓口の asset.import の中身。
/// ImGui にも World にも依存しない（ファイルを写すだけ）。
///
/// 置き場所は拡張子で決める（データの置き方の決まりそのまま）:
/// モデル = resources/名前/名前.(glb|gltf|obj)、音 = resources/sounds/、絵 = resources/textures/、フォント = resources/fonts/。
/// .gltf と .obj が参照しているファイル（.bin・絵・.mtl）は、同じフォルダからの相対の場所のまま一緒に写す。

namespace EwanEngine::AssetImport {

	/// <summary>同じ名前の物があるとき</summary>
	enum class Conflict { Skip, Overwrite, Rename };

	//=============================================================================
	// 取り込みの予定
	//=============================================================================


	/// <summary>取り込み1つぶんの予定（まだ写していない）</summary>
	struct Plan {
		/// <summary>元のファイル（UTF-8）</summary>
		std::string source;
		EditorDragDrop::AssetKind kind = EditorDragDrop::AssetKind::Texture;
		/// <summary>写す先（ゲームのフォルダからの相対・UTF-8）</summary>
		std::string destination;
		/// <summary>一緒に写す、参照されているファイル（元 → 先）</summary>
		std::vector<std::pair<std::string, std::string>> companions;
		/// <summary>写す先にもう物がある</summary>
		bool exists = false;
		/// <summary>取り込めない理由（空なら取り込める）</summary>
		std::string error;
	};

	//=============================================================================
	// 取り込みの結果
	//=============================================================================


	/// <summary>取り込み1つぶんの結果</summary>
	struct Result {
		std::string source;
		/// <summary>"imported" / "overwritten" / "renamed" / "skipped" / "error"</summary>
		std::string status;
		std::string destination;
		/// <summary>JSON の欄に書く値（モデルなら名前、音なら名前、絵とフォントならパス）</summary>
		std::string reference;
		/// <summary>写したファイル全部（ゲームのフォルダからの相対）</summary>
		std::vector<std::string> files;
		std::string error;
	};

	//=============================================================================
	// 取り込む
	//=============================================================================


	/// <summary>取り込みの予定を立てる（まだ写さない）</summary>
	/// <param name="resourcesRoot">resources の役のフォルダ（ふつうは "resources"。台本は logs/ の下で試す）</param>
	Plan MakePlan(const std::string& source, const std::string& resourcesRoot = "resources");

	/// <summary>
	/// 写す。`exists` のときは `conflict` に従う（Rename は 名前_2・名前_3 … の空いている名前に）。
	/// 失敗しても例外は出さず、Result の error に理由を入れる。
	/// </summary>
	Result Import(const Plan& plan, Conflict conflict, const std::string& resourcesRoot = "resources");
}
