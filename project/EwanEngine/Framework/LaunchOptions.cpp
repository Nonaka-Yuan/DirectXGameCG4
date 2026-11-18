#include "LaunchOptions.h"

#include <Windows.h>
#include <shellapi.h>

#include "Base/Logger.h"

#pragma comment(lib, "Shell32.lib")

namespace EwanEngine {

	namespace {
		LaunchOptions g_options; // 読んだ起動の引数
	}

	//=============================================================================
	// 起動の引数
	//=============================================================================


	// ===== exe の引数を読む =====
	void ParseLaunchOptions() {
		int argc = 0;
		LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
		if (!argv) { return; }
		for (int i = 1; i < argc; ++i) {
			const std::wstring arg = argv[i];
			const bool hasValue = i + 1 < argc;
			if (arg == L"-smoke") {
				g_options.smoke = true;
			} else if (arg == L"-frames" && hasValue) {
				g_options.smokeFrames = (std::max)(1, _wtoi(argv[++i]));
			} else if (arg == L"-screenshot" && hasValue) {
				g_options.screenshot = argv[++i];
			} else if (arg == L"-scene" && hasValue) {
				g_options.scene = ConvertString(std::wstring(argv[++i]));
			} else if (arg == L"-game" && hasValue) {
				g_options.game = ConvertString(std::wstring(argv[++i]));
			} else if (arg == L"-pipe" && hasValue) {
				g_options.pipeName = argv[++i];
			} else if (arg == L"-warp") {
				g_options.warp = true;
			} else if (arg == L"-gpuvalidation") {
				g_options.gpuValidation = true;
			} else if (arg == L"-test" && hasValue) {
				g_options.test = ConvertString(std::wstring(argv[++i]));
			}
		}
		LocalFree(argv);
	}

	// ===== 読んだ引数 =====
	const LaunchOptions& GetLaunchOptions() {
		return g_options;
	}
}
