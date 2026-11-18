#pragma once
#include <array>
#include <functional>
#include <string>
#include <vector>

#include "AssetImport.h"
#include "EditorDragDrop.h"
#include "Entity.h"

namespace EwanEngine {

	/// <summary>
	/// エディタの "Assets" パネル。ゲームの resources/ とエンジンの resources/ にある物を、種類ごとに並べます。
	/// </summary>
	/// <remarks>
	/// - 種類の見分け方（データの置き方の決まりに合わせる）:
	///   プレハブ = resources/prefabs/*.json、シーン = resources/scenes/*.json、
	///   モデル = resources/名前/名前.(glb|gltf|obj)（MeshRenderer の "model": "名前" と同じ決まり）、
	///   絵 = .png / .jpg / .dds など、フォント = .ttf / .otf。エンジンの物は "engine:" を付けた名前。
	/// - 一覧はパネルを初めて出したときと Refresh で読み直す（毎フレームはファイルを見に行かない）。
	/// - 何が起きるか（置く・シーンを開く・プレハブとして書き出す）は SceneEditor が `Actions` で渡す。このクラスは World を触らない。
	/// </remarks>
	class AssetBrowser {
	public:
		// --- 型 ---
		struct Asset {
			EditorDragDrop::AssetKind kind;
			/// <summary>JSON の欄に書く値</summary>
			std::string reference;
			/// <summary>一覧に出す名前</summary>
			std::string label;
		};

		struct Actions {
			/// <summary>プレハブ・モデルをダブルクリックした（置く）</summary>
			std::function<void(const Asset&)> place;
			/// <summary>シーンをダブルクリックした</summary>
			std::function<void(const std::string& scenePath)> openScene;
			/// <summary>Hierarchy のエンティティが落とされた（プレハブとして書き出す）</summary>
			std::function<void(EntityId)> saveAsPrefab;
		};

		// --- パネル ---
		void Draw(const Actions& actions);

		// --- 一覧 ---
		/// <summary>次に描くときに一覧を読み直す</summary>
		void Refresh() { scanned_ = false; }
		/// <summary>今すぐ読み直す（ImGui を使わない。窓口の asset.list から）</summary>
		void Scan();

		const std::vector<Asset>& GetAssets() const { return assets_; }

		// --- 取り込み ---
		/// <summary>
		/// 外のファイルを取り込む（ImGui を使わない。窓口の asset.import から）。同じ名前の物があれば `conflict` に従う。
		/// `resourcesRoot` が "resources" なら、取り込んだ後に一覧を読み直し、上書きしたモデルを読み直させる
		/// </summary>
		std::vector<AssetImport::Result> ImportNow(const std::vector<std::string>& paths, AssetImport::Conflict conflict,
			const std::string& resourcesRoot = "resources");

	private:
		// --- 内部の道具 ---
		/// <summary>ウィンドウに落とされたファイルを取り込む。同じ名前の物があるものは確認の窓に回す</summary>
		void ImportDropped(const std::vector<std::string>& paths);
		/// <summary>取り込んだ後（ログ・上書きしたモデルの読み直し）</summary>
		void AfterImport(const AssetImport::Result& result, const std::string& resourcesRoot);
		void DrawConflictPopup();

		// --- 持っている値 ---
		std::vector<Asset> assets_;
		bool scanned_ = false;
		/// <summary>同じ名前の物があって、どうするか聞いている取り込み（前から順に聞く）</summary>
		std::vector<AssetImport::Plan> conflicts_;
		/// <summary>前のフレームの Assets パネルの場所（画面の座標）。落とされた場所がこの中なら取り込む</summary>
		float panelMinX_ = 0.0f, panelMinY_ = 0.0f, panelMaxX_ = 0.0f, panelMaxY_ = 0.0f;
		bool panelVisible_ = false;
		/// <summary>読んだときの ScriptFiles::Generation（新しいスクリプトを作ったら読み直す）</summary>
		uint32_t scriptGeneration_ = 0;
		std::array<char, 64> filter_{}; // 絞り込みの欄の文字（ImGui の InputText に渡す）
	};
}
