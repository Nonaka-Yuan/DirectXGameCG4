#include "AssetBrowser.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <optional>

#include "Systems.h"
#include "Base/AssetPath.h"
#include "Base/Logger.h"
#include "Base/WinApp.h"
#include "Audio/GameAudio.h"
#include "Scripting/ScriptFiles.h"
#include "Effects/EffectAsset.h"
#include "Effects/EffectEditor.h"

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#include "externals/imgui/imgui_internal.h"
#endif

namespace fs = std::filesystem;

namespace EwanEngine {

	//=============================================================================
	// ドラッグ＆ドロップ
	//=============================================================================


	namespace EditorDragDrop {
		// ===== 素材の種類の名前 =====
		const char* ToString(AssetKind kind) {
			switch (kind) {
			case AssetKind::Prefab: return "Prefab";
			case AssetKind::Model: return "Model";
			case AssetKind::Texture: return "Texture";
			case AssetKind::Font: return "Font";
			case AssetKind::Scene: return "Scene";
			case AssetKind::Effect: return "Effect";
			case AssetKind::Sound: return "Sound";
			case AssetKind::Script: return "Script";
			}
			return "?";
		}

#ifdef USE_IMGUI
		// ===== 直前の欄に落とされた素材を受ける =====
		bool AcceptAssetInto(std::string& value) {
			if (!ImGui::BeginDragDropTarget()) { return false; }
			bool changed = false;
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAsset)) {
				value = static_cast<const AssetPayload*>(payload->Data)->reference.data();
				changed = true;
			}
			ImGui::EndDragDropTarget();
			return changed;
		}
#endif
	}

	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		using Kind = EditorDragDrop::AssetKind;

		// ===== UTF-8 の文字からパスを作る =====
		/// <summary>UTF-8 の文字列 ⇔ パス（日本語のフォルダでも壊れないように char8_t を通す）</summary>
		fs::path ToPath(const std::string& utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); }

		// ===== パスを UTF-8 の文字にする =====
		std::string ToUtf8(const fs::path& path) {
			const std::u8string s = path.generic_u8string();
			return std::string(s.begin(), s.end());
		}

		// ===== 小文字にする =====
		std::string Lower(std::string s) {
			std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return s;
		}

		// ===== 絵の拡張子か =====
		bool IsTexture(const std::string& ext) { return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".dds" || ext == ".bmp" || ext == ".tga"; }

		// ===== フォントの拡張子か =====
		bool IsFont(const std::string& ext) { return ext == ".ttf" || ext == ".otf"; }

		// ===== resources/ の中の素材を集める =====
		/// <summary>resources/ の中を見て足す。参照の頭はゲームなら "resources/"、`engine` なら "engine:"</summary>
		void ScanRoot(const fs::path& root, bool engine, std::vector<AssetBrowser::Asset>& out) {
			std::error_code ec;
			if (!fs::is_directory(root, ec)) { return; }
			auto reference = [&](const fs::path& file) {
				const std::string relative = ToUtf8(fs::relative(file, root, ec));
				return engine ? "engine:" + relative : "resources/" + relative;
			};

			// --- モデル（resources/名前/名前.(glb|gltf|obj)） ---
			for (const auto& dir : fs::directory_iterator(root, ec)) {
				if (!dir.is_directory()) { continue; }
				const std::string name = ToUtf8(dir.path().filename());
				for (const char* ext : { ".glb", ".gltf", ".obj" }) {
					if (fs::exists(dir.path() / ToPath(name + ext), ec)) {
						out.push_back({ Kind::Model, engine ? "engine:" + name : name, engine ? "engine:" + name : name });
						break;
					}
				}
			}
			// --- プレハブとシーン（ゲームだけ） ---
			if (!engine) {
				for (const auto& [folder, kind] : { std::pair{ "prefabs", Kind::Prefab }, std::pair{ "scenes", Kind::Scene } }) {
					for (const auto& file : fs::directory_iterator(root / folder, ec)) {
						if (Lower(file.path().extension().string()) != ".json") { continue; }
						const std::string stem = ToUtf8(file.path().stem());
						out.push_back({ kind, kind == Kind::Prefab ? stem : reference(file.path()), stem });
					}
				}
				// エフェクト（resources/effects/ の中の 名前.effect.json。名前で呼ぶ）
				for (const EffectLibrary::Entry& e : EffectLibrary::List()) { out.push_back({ Kind::Effect, e.name, e.name }); }
				// 音（resources/sounds/ の中。ファイルの名前で呼ぶ）
				for (const std::string& name : GameAudio::ListSounds()) { out.push_back({ Kind::Sound, name, name }); }
				// C# のスクリプト（scripts/ の .cs。ファイルの名前で）
				for (const std::string& name : ScriptFiles::List()) { out.push_back({ Kind::Script, name, name }); }
			}
			// --- 絵とフォント（中のフォルダも全部） ---
			for (const auto& file : fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec)) {
				if (!file.is_regular_file()) { continue; }
				const std::string ext = Lower(file.path().extension().string());
				if (IsTexture(ext)) {
					const std::string ref = reference(file.path());
					out.push_back({ Kind::Texture, ref, ref });
				} else if (IsFont(ext)) {
					if (engine) {
						// エンジンのフォントは "engine:NotoSansJP"（-VF と拡張子は UISystem が探す）
						std::string stem = ToUtf8(file.path().stem());
						if (stem.ends_with("-VF")) { stem.resize(stem.size() - 3); }
						out.push_back({ Kind::Font, "engine:" + stem, "engine:" + stem });
					} else {
						const std::string ref = reference(file.path());
						out.push_back({ Kind::Font, ref, ref });
					}
				}
			}
		}
	}

	//=============================================================================
	// 一覧と取り込み
	//=============================================================================


	// ===== 一覧を読み直す =====
	void AssetBrowser::Scan() {
		assets_.clear();
		ScanRoot(ToPath("resources"), false, assets_);
		ScanRoot(ToPath(EngineAsset("resources")), true, assets_);
		std::stable_sort(assets_.begin(), assets_.end(), [](const Asset& a, const Asset& b) {
			return a.kind != b.kind ? a.kind < b.kind : a.label < b.label;
		});
		scanned_ = true;
	}

	// ===== 外のファイルを今すぐ取り込む =====
	std::vector<AssetImport::Result> AssetBrowser::ImportNow(const std::vector<std::string>& paths, AssetImport::Conflict conflict,
		const std::string& resourcesRoot) {
		std::vector<AssetImport::Result> results;
		for (const std::string& path : paths) {
			results.push_back(AssetImport::Import(AssetImport::MakePlan(path, resourcesRoot), conflict, resourcesRoot));
			AfterImport(results.back(), resourcesRoot);
		}
		return results;
	}

	// ===== 落とされたファイルを取り込む =====
	void AssetBrowser::ImportDropped(const std::vector<std::string>& paths) {
		for (const std::string& path : paths) {
			AssetImport::Plan plan = AssetImport::MakePlan(path);
			if (plan.exists && plan.error.empty()) {
				conflicts_.push_back(std::move(plan));
				continue;
			}
			AfterImport(AssetImport::Import(plan, AssetImport::Conflict::Skip), "resources");
		}
	}

	// ===== 取り込んだ後の後始末 =====
	void AssetBrowser::AfterImport(const AssetImport::Result& result, const std::string& resourcesRoot) {
		if (result.status == "error") {
			Log("[Assets] cannot import " + result.source + ": " + result.error + "\n");
			return;
		}
		if (result.status == "skipped") {
			Log("[Assets] skipped " + result.source + " (" + result.destination + " already exists)\n");
			return;
		}
		Log("[Assets] " + result.status + " " + result.source + " -> " + result.destination + "\n");

		// --- 一覧と、上書きした物を読み直す ---
		if (resourcesRoot != "resources") { return; }
		Scan();
		if (result.status != "overwritten") { return; }
		const fs::path destination = ToPath(result.destination);
		const std::string ext = Lower(destination.extension().string());
		if (ext == ".glb" || ext == ".gltf" || ext == ".obj") {
			// 置いてある物も、次の更新で新しいファイルから読み直す
			InvalidateEcsModel(result.reference);
		} else if (IsTexture(ext) || IsFont(ext)) {
			// 絵とフォントは一度読むと覚えたまま（TextureManager・UISystem）。ゲームを開き直すと新しい物になる
			Log("[Assets] " + result.destination + " was overwritten; reopen the game to see the new picture/font\n");
		}
	}

	//=============================================================================
	// エディタ（ImGui）
	//=============================================================================


	// ===== 同じ名前の素材があるときの確認の窓 =====
	void AssetBrowser::DrawConflictPopup() {
#ifdef USE_IMGUI
		constexpr const char* kPopup = "同じ名前の素材があります##AssetImport";
		if (conflicts_.empty()) { return; }
		if (!ImGui::IsPopupOpen(kPopup)) { ImGui::OpenPopup(kPopup); }
		if (!ImGui::BeginPopupModal(kPopup, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) { return; }
		const AssetImport::Plan& plan = conflicts_.front();
		ImGui::Text("%s", plan.source.c_str());
		ImGui::Text("を取り込む先に、同じ名前の物があります:");
		ImGui::Text("  %s", plan.destination.c_str());
		if (conflicts_.size() > 1) { ImGui::TextDisabled("ほかに %d 個、同じように聞きます", static_cast<int>(conflicts_.size() - 1)); }
		ImGui::Spacing();

		// --- どうするかのボタン ---
		std::optional<AssetImport::Conflict> choice;
		if (ImGui::Button("上書き", { 120.0f, 0.0f })) { choice = AssetImport::Conflict::Overwrite; }
		ImGui::SetItemTooltip("今の物を置き換える。置いてあるモデルはその場で読み直す");
		ImGui::SameLine();
		if (ImGui::Button("別の名前で", { 120.0f, 0.0f })) { choice = AssetImport::Conflict::Rename; }
		ImGui::SetItemTooltip("名前_2 のような空いている名前で取り込む");
		ImGui::SameLine();
		if (ImGui::Button("やめる", { 120.0f, 0.0f })) { choice = AssetImport::Conflict::Skip; }
		if (choice) {
			AfterImport(AssetImport::Import(plan, *choice), "resources");
			conflicts_.erase(conflicts_.begin());
			if (conflicts_.empty()) { ImGui::CloseCurrentPopup(); }
		}
		ImGui::EndPopup();
#endif
	}

	// ===== Assets パネル =====
	void AssetBrowser::Draw(const Actions& actions) {
#ifdef USE_IMGUI
		// --- 一覧を読み直す ---
		if (!scanned_ || scriptGeneration_ != ScriptFiles::Generation()) {
			Scan();
			scriptGeneration_ = ScriptFiles::Generation();
		}

		// --- エクスプローラーから落とされたファイル ---
		// 前のフレームのこのパネルの上なら取り込む
		for (const WinApp::DroppedFiles& drop : WinApp::GetInstance()->TakeDroppedFiles()) {
			// 落とした場所はクライアント領域の座標。ImGui の座標（複数の窓を使うときは画面の座標）に直す
			const ImVec2 origin = ImGui::GetMainViewport()->Pos;
			const float x = origin.x + static_cast<float>(drop.x);
			const float y = origin.y + static_cast<float>(drop.y);
			if (panelVisible_ && x >= panelMinX_ && x < panelMaxX_ && y >= panelMinY_ && y < panelMaxY_) {
				ImportDropped(drop.paths);
			} else {
				Log("[Assets] drop files on the Assets panel to import them\n");
			}
		}
		ImGuiWindow* panel = ImGui::GetCurrentWindow();
		panelVisible_ = !panel->SkipItems;
		panelMinX_ = panel->Pos.x;
		panelMinY_ = panel->Pos.y;
		panelMaxX_ = panel->Pos.x + panel->Size.x;
		panelMaxY_ = panel->Pos.y + panel->Size.y;
		DrawConflictPopup();

		// --- 読み直す・絞り込む ---
		if (ImGui::Button("読み直す")) { Scan(); }
		ImGui::SameLine();
		ImGui::SetNextItemWidth(-1.0f);
		ImGui::InputTextWithHint("##filter", "絞り込む", filter_.data(), filter_.size());
		ImGui::TextDisabled("ダブルクリック: 置く・開く。ドラッグ: Hierarchy か Inspector の欄へ");
		ImGui::TextDisabled("Hierarchy のエンティティをここへ落とすと、プレハブとして書き出します");
		ImGui::TextDisabled("エクスプローラーのファイル（モデル・音・絵・フォント）をここへ落とすと、resources/ へ取り込みます");

		// --- 種類ごとの一覧 ---
		const std::string filter = Lower(filter_.data());
		for (Kind kind : { Kind::Prefab, Kind::Model, Kind::Script, Kind::Effect, Kind::Sound, Kind::Texture, Kind::Font, Kind::Scene }) {
			const bool open = ImGui::CollapsingHeader(EditorDragDrop::ToString(kind),
				kind == Kind::Prefab || kind == Kind::Model ? ImGuiTreeNodeFlags_DefaultOpen : 0);
			if (!open) { continue; }
			ImGui::PushID(static_cast<int>(kind));
			for (const Asset& asset : assets_) {
				if (asset.kind != kind) { continue; }
				if (!filter.empty() && Lower(asset.label).find(filter) == std::string::npos) { continue; }
				ImGui::PushID(asset.reference.c_str());
				ImGui::Selectable(asset.label.c_str(), false, ImGuiSelectableFlags_AllowDoubleClick);
				// 音は選ぶと試しに鳴らす（Audio パネルで直せる）
				if (kind == Kind::Sound && ImGui::IsItemClicked()) { GameAudio::Preview(asset.reference); }
				if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
					if ((kind == Kind::Prefab || kind == Kind::Model) && actions.place) { actions.place(asset); }
					if (kind == Kind::Scene && actions.openScene) { actions.openScene(asset.reference); }
					// エフェクトはエフェクトエディタで開く（EffectEmitter の effect の欄へはドラッグで入れる）
					if (kind == Kind::Effect && EffectEditor::Active()) { EffectEditor::Active()->RequestOpen(asset.reference); }
					// スクリプトは .cs に関連付けられたアプリで開く（Inspector へドラッグすると部品として足す）
					if (kind == Kind::Script) { ScriptFiles::Open(asset.reference); }
				}
				ImGui::SetItemTooltip("%s", asset.reference.c_str());
				if (ImGui::BeginDragDropSource()) {
					EditorDragDrop::AssetPayload payload;
					payload.kind = kind;
					strncpy_s(payload.reference.data(), payload.reference.size(), asset.reference.c_str(), _TRUNCATE);
					ImGui::SetDragDropPayload(EditorDragDrop::kAsset, &payload, sizeof(payload));
					ImGui::Text("%s: %s", EditorDragDrop::ToString(kind), asset.label.c_str());
					ImGui::EndDragDropSource();
				}
				ImGui::PopID();
			}
			ImGui::PopID();
		}

		// --- エンティティを落とすとプレハブとして書き出す ---
		// パネルのどこにエンティティを落としても、プレハブとして書き出す
		ImGuiWindow* window = ImGui::GetCurrentWindow();
		if (ImGui::BeginDragDropTargetCustom(window->InnerRect, window->ID)) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(EditorDragDrop::kEntity)) {
				if (actions.saveAsPrefab) { actions.saveAsPrefab(*static_cast<const EntityId*>(payload->Data)); }
				Scan();
			}
			ImGui::EndDragDropTarget();
		}
#else
		(void)actions;
#endif
	}
}
