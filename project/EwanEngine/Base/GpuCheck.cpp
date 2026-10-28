#include "GpuCheck.h"
#include "DirectXCommon.h"
#include "Logger.h"
#include <cstdio>
#include <dxgi.h>
#include <string>

namespace EwanEngine {

	namespace {
		bool IsDeviceLost(HRESULT hr) {
			return hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET || hr == DXGI_ERROR_DEVICE_HUNG;
		}
	}

	void CheckHResult(HRESULT hr, const char* expression, const char* file, int line) {
		if (SUCCEEDED(hr)) { return; }

		char message[1024];
		std::snprintf(message, sizeof(message), "[GPU] failed (HRESULT 0x%08X): %s\n  at %s(%d)\n",
			static_cast<unsigned>(hr), expression, file, line);
		Log(message);
		OutputDebugStringA(message);

		// デバイスが落ちたときは、直前に何をしていたかを残す（後から一番知りたいのはここ）
		if (IsDeviceLost(hr) || hr == E_FAIL) {
			if (DirectXCommon* dx = DirectXCommon::GetInstance()) {
				dx->ReportDeviceRemoved();
			}
		}

		if (IsDebuggerPresent()) {
			__debugbreak();
		} else {
			MessageBoxA(nullptr, message, "EwanEngine: GPU error", MB_OK | MB_ICONERROR);
		}
		ExitProcess(1);
	}
}
