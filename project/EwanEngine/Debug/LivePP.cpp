#include "LivePP.h"

#ifdef ENGINE_USE_LIVEPP

#include <Windows.h>
#include "EwanEngine/Base/AssetPath.h"
#include <filesystem>
#include <string>

// SDK のヘッダは警告を出すことがある（Debug は警告をエラー扱いのため）。こちらでは直せないので止める
#pragma warning(push, 0)
#include "LPP_API_x64_CPP.h"
#pragma warning(pop)

namespace EwanEngine::LivePP {

	namespace {
		lpp::LppSynchronizedAgent g_agent = {};
		bool g_active = false;

		/// <summary>リポジトリ直下（EwanEngine と同じ階層）の externals/LivePP。AssetPath が見つけたエンジンの場所を基準にする</summary>
		std::wstring FindLivePPRoot() {
			std::error_code ec;
			const std::filesystem::path candidate = std::filesystem::absolute(GetEngineRoot().parent_path() / "externals" / "LivePP", ec);
			if (!ec && std::filesystem::exists(candidate / "API", ec)) {
				return candidate.lexically_normal().wstring();
			}
			return {};
		}
	}

	void Start() {
		const std::wstring root = FindLivePPRoot();
		if (root.empty()) {
			return;
		}

		// 第1引数は設定（既定でよいので nullptr）、第2引数は LivePP フォルダ（末尾にスラッシュを付けない）
		g_agent = lpp::LppCreateSynchronizedAgent(nullptr, root.c_str());
		if (!lpp::LppIsValidSynchronizedAgent(&g_agent)) {
			return;
		}

		// exe 自身と、読み込んでいる DLL を対象にする。EwanEngine は静的ライブラリなので、exe に入っている分はこれで一緒に差し替わる
		g_agent.EnableModule(lpp::LppGetCurrentModulePath(), lpp::LPP_MODULES_OPTION_ALL_IMPORT_MODULES, nullptr, nullptr);
		g_active = true;
	}

	void Update() {
		if (!g_active) {
			return;
		}
		// コンパイルは裏で進み、差し替えの直前になったらここに入る。差し替えが終わるまで待つ
		// 前のフレームの GPU の仕事は PostDraw で待ち終わっているので、ここで関数を差し替えても安全
		if (g_agent.WantsReload(lpp::LPP_RELOAD_OPTION_SYNCHRONIZE_WITH_RELOAD)) {
			g_agent.Reload(lpp::LPP_RELOAD_BEHAVIOUR_WAIT_UNTIL_CHANGES_ARE_APPLIED);
		}
		if (g_agent.WantsRestart()) {
			g_agent.Restart(lpp::LPP_RESTART_BEHAVIOUR_DEFAULT_EXIT, 0, nullptr);
		}
	}

	void Stop() {
		if (!g_active) {
			return;
		}
		lpp::LppDestroySynchronizedAgent(&g_agent);
		g_active = false;
	}

	bool IsActive() {
		return g_active;
	}
}

#else

namespace EwanEngine::LivePP {
	void Start() {}
	void Update() {}
	void Stop() {}
	bool IsActive() { return false; }
}

#endif
