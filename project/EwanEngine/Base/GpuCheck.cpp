#include "GpuCheck.h"

#include <cstdio>
#include <format>
#include <string>

#include <dxgi.h>

#include "DirectXCommon.h"
#include "Logger.h"

namespace EwanEngine {

	namespace {
		//=============================================================================
		// 内部の道具
		//=============================================================================


		// ===== デバイスが落ちたことを示す HRESULT か =====
		bool IsDeviceLost(HRESULT hr) {
			return hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET || hr == DXGI_ERROR_DEVICE_HUNG;
		}
	}

	//=============================================================================
	// HRESULT の確認
	//=============================================================================


	// ===== 失敗ならログに書いて止める =====
	void CheckHResult(HRESULT hr, const char* expression, const char* file, int line) {
		if (SUCCEEDED(hr)) { return; }

		const std::string message = std::format("[GPU] failed (HRESULT 0x{:08X}): {}\n  at {}({})\n",
			static_cast<unsigned>(hr), expression, file, line);
		ReportProblem(message);

		// デバイスが落ちたときは、直前に何をしていたかを残す（後から一番知りたいのはここ）
		if (IsDeviceLost(hr) || hr == E_FAIL) {
			if (DirectXCommon* dx = DirectXCommon::GetInstance()) {
				dx->ReportDeviceRemoved();
			}
		}

		if (IsDebuggerPresent()) {
			__debugbreak();
		} else {
			MessageBoxA(nullptr, message.c_str(), "EwanEngine: GPU error", MB_OK | MB_ICONERROR);
		}
		ExitProcess(1);
	}
}
