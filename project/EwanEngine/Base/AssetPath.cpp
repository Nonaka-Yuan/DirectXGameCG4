#include "AssetPath.h"

#include <Windows.h>

namespace EwanEngine {

	namespace {
		std::filesystem::path g_engineRoot; // エンジンのフォルダ（EwanEngine/）
		std::filesystem::path g_gameRoot;   // ゲームのフォルダ（Games/<名前>/）

		//=============================================================================
		// 内部の道具
		//=============================================================================


		// ===== exe のあるフォルダ =====
		std::filesystem::path ExecutableDirectory() {
			std::wstring buffer(MAX_PATH, L'\0');
			for (;;) {
				const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
				if (length == 0) {
					std::error_code ec;
					return std::filesystem::current_path(ec);
				}
				if (length < buffer.size()) {
					buffer.resize(length);
					break;
				}
				buffer.resize(buffer.size() * 2);
			}
			return std::filesystem::path(buffer).parent_path();
		}

		// ===== 親へ辿って探す =====
		/// <summary>start から親へ辿り、条件に合った最初のフォルダを返します。無ければ空</summary>
		template <class Predicate>
		std::filesystem::path FindUpward(const std::filesystem::path& start, Predicate matches) {
			for (std::filesystem::path dir = start; !dir.empty(); dir = dir.parent_path()) {
				if (matches(dir)) {
					return dir;
				}
				if (dir == dir.parent_path()) {
					break;
				}
			}
			return {};
		}

		// ===== 置き場所のフォルダを探す =====
		/// <summary>
		/// dir 直下、dir/Games（ゲームのフォルダ）、dir/project の下に「name/sub」があれば、name を置いているフォルダを返します。無ければ空
		/// </summary>
		/// <remarks>ビルド生成物が project の外（generated）に出るので、exe から辿るとリポジトリ直下に着きます</remarks>
		std::filesystem::path FindContainer(const std::filesystem::path& dir, const std::wstring& name, const wchar_t* sub) {
			std::error_code ec;
			for (const std::filesystem::path& base : { dir, dir / L"Games", dir / L"project" }) {
				if (std::filesystem::is_directory(base / name / sub, ec)) {
					return base;
				}
			}
			return {};
		}

		// ===== 作業ディレクトリからの相対パスにする =====
		std::filesystem::path RelativeToCurrent(const std::filesystem::path& target) {
			std::error_code ec;
			const std::filesystem::path current = std::filesystem::current_path(ec);
			if (ec) {
				return target;
			}
			std::filesystem::path relative = std::filesystem::relative(target, current, ec);
			// ドライブが違うなど、相対にできないときは絶対パスのまま
			return (ec || relative.empty()) ? target : relative;
		}

		// ===== UTF-8 の文字列にする =====
		std::string ToUtf8(const std::filesystem::path& path) {
			const std::u8string u8 = path.generic_u8string();
			return std::string(u8.begin(), u8.end());
		}
	}

	//=============================================================================
	// フォルダを探す・決める
	//=============================================================================


	// ===== エンジンのフォルダを探す =====
	bool InitializeAssetPaths() {
		const std::filesystem::path found = FindContainer(FindUpward(ExecutableDirectory(), [](const std::filesystem::path& dir) {
			return !FindContainer(dir, L"EwanEngine", L"shaders").empty();
		}), L"EwanEngine", L"shaders");

		if (found.empty()) {
			OutputDebugStringW(L"[AssetPath] EwanEngine/shaders が見つかりません。作業ディレクトリ直下を仮に使います\n");
			std::error_code ec;
			g_engineRoot = std::filesystem::current_path(ec) / L"EwanEngine";
			return false;
		}

		g_engineRoot = found / L"EwanEngine";
		return true;
	}

	// ===== ゲームのフォルダを決める =====
	bool SetGameRoot(const std::wstring& folderName) {
		const std::filesystem::path found = FindContainer(FindUpward(ExecutableDirectory(), [&](const std::filesystem::path& dir) {
			return !FindContainer(dir, folderName, L"resources").empty();
		}), folderName, L"resources");

		if (found.empty()) {
			OutputDebugStringW((L"[AssetPath] " + folderName + L"/resources が見つかりません\n").c_str());
			return false;
		}

		g_gameRoot = found / folderName;
		std::error_code ec;
		std::filesystem::current_path(g_gameRoot, ec);
		return !ec;
	}

	// ===== Games フォルダを探す =====
	std::filesystem::path FindGamesFolder() {
		std::error_code ec;
		// Windows ではフォルダの名前の大文字小文字を見分けないので、game.json を持つフォルダが中にある Games だけを数える
		const std::filesystem::path root = FindUpward(ExecutableDirectory(), [&](const std::filesystem::path& dir) {
			if (!std::filesystem::is_directory(dir / L"Games", ec)) { return false; }
			for (const auto& game : std::filesystem::directory_iterator(dir / L"Games", ec)) {
				if (std::filesystem::is_regular_file(game.path() / L"game.json", ec)) { return true; }
			}
			return false;
		});
		return root.empty() ? std::filesystem::path() : root / L"Games";
	}

	//=============================================================================
	// パスを返す
	//=============================================================================


	// ===== exe のあるフォルダを返す =====
	std::filesystem::path GetExecutableDirectory() {
		return ExecutableDirectory();
	}

	// ===== エンジンのフォルダを返す =====
	const std::filesystem::path& GetEngineRoot() {
		return g_engineRoot;
	}

	// ===== ゲームのフォルダを返す =====
	const std::filesystem::path& GetGameRoot() {
		return g_gameRoot;
	}

	// ===== エンジンの素材のパス（UTF-8） =====
	std::string EngineAsset(const std::string& relativePath) {
		return ToUtf8(RelativeToCurrent(g_engineRoot) / std::filesystem::path(relativePath));
	}

	// ===== エンジンの素材のパス（ワイド文字） =====
	std::wstring EngineAssetW(const std::wstring& relativePath) {
		return (RelativeToCurrent(g_engineRoot) / relativePath).wstring();
	}

	// ===== エンジンの素材かどうか =====
	bool IsEngineAsset(const std::string& path) {
		const std::string prefix = EngineAsset("");
		return path.compare(0, prefix.size(), prefix) == 0;
	}
}
