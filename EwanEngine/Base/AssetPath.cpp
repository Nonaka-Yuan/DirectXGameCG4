#include "AssetPath.h"
#include <Windows.h>

namespace EwanEngine {

	namespace {
		std::filesystem::path g_engineRoot;
		std::filesystem::path g_gameRoot;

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

		std::string ToUtf8(const std::filesystem::path& path) {
			const std::u8string u8 = path.generic_u8string();
			return std::string(u8.begin(), u8.end());
		}
	}

	bool InitializeAssetPaths() {
		const std::filesystem::path found = FindUpward(ExecutableDirectory(), [](const std::filesystem::path& dir) {
			std::error_code ec;
			return std::filesystem::is_directory(dir / L"EwanEngine" / L"shaders", ec);
		});

		if (found.empty()) {
			OutputDebugStringW(L"[AssetPath] EwanEngine/shaders が見つかりません。作業ディレクトリ直下を仮に使います\n");
			std::error_code ec;
			g_engineRoot = std::filesystem::current_path(ec) / L"EwanEngine";
			return false;
		}

		g_engineRoot = found / L"EwanEngine";
		return true;
	}

	bool SetGameRoot(const std::wstring& folderName) {
		const std::filesystem::path found = FindUpward(ExecutableDirectory(), [&](const std::filesystem::path& dir) {
			std::error_code ec;
			return std::filesystem::is_directory(dir / folderName / L"resources", ec);
		});

		if (found.empty()) {
			OutputDebugStringW((L"[AssetPath] " + folderName + L"/resources が見つかりません\n").c_str());
			return false;
		}

		g_gameRoot = found / folderName;
		std::error_code ec;
		std::filesystem::current_path(g_gameRoot, ec);
		return !ec;
	}

	const std::filesystem::path& GetEngineRoot() {
		return g_engineRoot;
	}

	const std::filesystem::path& GetGameRoot() {
		return g_gameRoot;
	}

	std::string EngineAsset(const std::string& relativePath) {
		return ToUtf8(RelativeToCurrent(g_engineRoot) / std::filesystem::path(relativePath));
	}

	std::wstring EngineAssetW(const std::wstring& relativePath) {
		return (RelativeToCurrent(g_engineRoot) / relativePath).wstring();
	}

	bool IsEngineAsset(const std::string& path) {
		const std::string prefix = EngineAsset("");
		return path.compare(0, prefix.size(), prefix) == 0;
	}
}
