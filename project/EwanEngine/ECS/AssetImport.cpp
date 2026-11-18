#include "AssetImport.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "externals/nlohmann/json.hpp"

namespace fs = std::filesystem;

namespace EwanEngine::AssetImport {

	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		using Kind = EditorDragDrop::AssetKind;

		// ===== UTF-8 の文字からパスを作る =====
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

		// ===== 拡張子から素材の種類を決める =====
		bool KindOf(const std::string& ext, Kind& kind) {
			if (ext == ".glb" || ext == ".gltf" || ext == ".obj") { kind = Kind::Model; return true; }
			if (ext == ".wav" || ext == ".mp3" || ext == ".m4a") { kind = Kind::Sound; return true; }
			if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".dds" || ext == ".bmp" || ext == ".tga") { kind = Kind::Texture; return true; }
			if (ext == ".ttf" || ext == ".otf") { kind = Kind::Font; return true; }
			return false;
		}

		// ===== 一緒に写す参照を足す =====
		/// <summary>モデルの元のファイルと同じ場所からの相対で書かれた参照（埋め込みの data: や、外を指す物は除く）</summary>
		void AddReference(std::vector<std::string>& out, const std::string& uri) {
			if (uri.empty() || uri.starts_with("data:") || uri.find("://") != std::string::npos) { return; }
			const fs::path p = ToPath(uri);
			if (p.is_absolute() || ToUtf8(p).starts_with("..")) { return; }
			if (std::find(out.begin(), out.end(), uri) == out.end()) { out.push_back(uri); }
		}

		// ===== .gltf が参照しているファイル =====
		/// <summary>.gltf の buffers と images の uri</summary>
		std::vector<std::string> GltfReferences(const fs::path& file) {
			std::vector<std::string> refs;
			std::ifstream in(file);
			const nlohmann::json root = nlohmann::json::parse(in, nullptr, false);
			if (!root.is_object()) { return refs; }
			for (const char* key : { "buffers", "images" }) {
				if (!root.contains(key) || !root[key].is_array()) { continue; }
				for (const nlohmann::json& item : root[key]) {
					if (item.is_object() && item.contains("uri") && item["uri"].is_string()) { AddReference(refs, item["uri"].get<std::string>()); }
				}
			}
			return refs;
		}

		// ===== .obj が参照しているファイル =====
		/// <summary>.obj の mtllib と、.mtl の map_ で始まる行の絵（最後の言葉をファイルの名前とみなす）</summary>
		std::vector<std::string> ObjReferences(const fs::path& file) {
			std::vector<std::string> refs;
			auto lastWord = [](const std::string& line) {
				std::istringstream words(line);
				std::string word;
				std::string last;
				while (words >> word) { last = word; }
				return last;
			};
			std::ifstream obj(file);
			std::string line;
			while (std::getline(obj, line)) {
				if (!line.starts_with("mtllib ")) { continue; }
				const std::string mtl = lastWord(line);
				AddReference(refs, mtl);
				std::ifstream material(file.parent_path() / ToPath(mtl));
				std::string mline;
				while (std::getline(material, mline)) {
					const size_t start = mline.find_first_not_of(" \t");
					if (start != std::string::npos && Lower(mline.substr(start, 4)) == "map_") { AddReference(refs, lastWord(mline)); }
				}
			}
			return refs;
		}

		// ===== 写す先を決める =====
		/// <summary>写す先。モデルは 名前/名前.拡張子、ほかは種類ごとのフォルダ</summary>
		fs::path DestinationFor(Kind kind, const fs::path& root, const std::string& stem, const std::string& ext) {
			switch (kind) {
			case Kind::Model: return root / ToPath(stem) / ToPath(stem + ext);
			case Kind::Sound: return root / "sounds" / ToPath(stem + ext);
			case Kind::Font: return root / "fonts" / ToPath(stem + ext);
			default: return root / "textures" / ToPath(stem + ext);
			}
		}

		// ===== 写す先にもう物があるか =====
		/// <summary>モデルはフォルダが同じ名前、ほかはファイルがあれば「ある」</summary>
		bool Exists(Kind kind, const fs::path& destination) {
			std::error_code ec;
			return kind == Kind::Model ? fs::exists(destination.parent_path(), ec) : fs::exists(destination, ec);
		}

		// ===== JSON の欄に書く値 =====
		std::string ReferenceFor(Kind kind, const fs::path& destination, const std::string& stem) {
			return kind == Kind::Model || kind == Kind::Sound ? stem : ToUtf8(destination);
		}
	}

	//=============================================================================
	// 取り込む
	//=============================================================================


	// ===== 取り込みの予定を立てる =====
	Plan MakePlan(const std::string& source, const std::string& resourcesRoot) {
		// --- 取り込める物か確かめる ---
		Plan plan;
		plan.source = source;
		const fs::path file = ToPath(source);
		std::error_code ec;
		if (!fs::is_regular_file(file, ec)) {
			plan.error = "not a file (folders cannot be imported)";
			return plan;
		}
		const std::string ext = Lower(ToUtf8(file.extension()));
		if (!KindOf(ext, plan.kind)) {
			plan.error = "unsupported file type \"" + ext + "\" (models .glb .gltf .obj / sounds .wav .mp3 .m4a / pictures .png .jpg .dds / fonts .ttf .otf)";
			return plan;
		}
		// --- 写す先 ---
		const std::string stem = ToUtf8(file.stem());
		const fs::path destination = DestinationFor(plan.kind, ToPath(resourcesRoot), stem, ext);
		// すでにその場所にある物を落としても、何もしない（自分に上書きしない）
		if (fs::exists(destination, ec) && fs::equivalent(file, destination, ec)) {
			plan.error = "already in place: " + ToUtf8(destination);
			return plan;
		}
		plan.destination = ToUtf8(destination);
		plan.exists = Exists(plan.kind, destination);

		// --- 一緒に写すファイル ---
		std::vector<std::string> refs;
		if (ext == ".gltf") { refs = GltfReferences(file); }
		if (ext == ".obj") { refs = ObjReferences(file); }
		for (const std::string& ref : refs) {
			const fs::path from = file.parent_path() / ToPath(ref);
			if (fs::is_regular_file(from, ec)) { plan.companions.push_back({ ToUtf8(from), ref }); }
		}
		return plan;
	}

	// ===== 予定どおりに写す =====
	Result Import(const Plan& plan, Conflict conflict, const std::string& resourcesRoot) {
		// --- 写さない場合 ---
		Result result;
		result.source = plan.source;
		if (!plan.error.empty()) {
			result.status = "error";
			result.error = plan.error;
			return result;
		}
		if (plan.exists && conflict == Conflict::Skip) {
			result.status = "skipped";
			result.destination = plan.destination;
			return result;
		}

		// --- 写す先の名前（別の名前なら空いている名前を探す） ---
		const fs::path source = ToPath(plan.source);
		const std::string ext = Lower(ToUtf8(source.extension()));
		std::string stem = ToUtf8(source.stem());
		fs::path destination = ToPath(plan.destination);
		if (plan.exists && conflict == Conflict::Rename) {
			// 名前_2・名前_3 … の空いている名前（プレハブの書き出しと同じ付け方）
			for (int n = 2;; ++n) {
				const std::string candidate = stem + "_" + std::to_string(n);
				const fs::path path = DestinationFor(plan.kind, ToPath(resourcesRoot), candidate, ext);
				if (!Exists(plan.kind, path)) {
					stem = candidate;
					destination = path;
					break;
				}
			}
		}

		// --- 写す ---
		std::error_code ec;
		fs::create_directories(destination.parent_path(), ec);
		if (!fs::copy_file(source, destination, fs::copy_options::overwrite_existing, ec)) {
			result.status = "error";
			result.error = "cannot copy to " + ToUtf8(destination) + ": " + ec.message();
			return result;
		}
		result.files.push_back(ToUtf8(destination));
		// 参照されているファイルは、モデルのファイルからの相対の場所のまま写す（名前を変えても参照は変わらない）
		for (const auto& [from, relative] : plan.companions) {
			const fs::path to = destination.parent_path() / ToPath(relative);
			fs::create_directories(to.parent_path(), ec);
			if (fs::copy_file(ToPath(from), to, fs::copy_options::overwrite_existing, ec)) { result.files.push_back(ToUtf8(to)); }
		}

		// --- 結果 ---
		result.destination = ToUtf8(destination);
		result.reference = ReferenceFor(plan.kind, destination, stem);
		result.status = !plan.exists ? "imported" : (conflict == Conflict::Overwrite ? "overwritten" : "renamed");
		return result;
	}
}
