#pragma once
#include <Windows.h>

namespace EwanEngine {

	/// <summary>
	/// HRESULT が失敗なら、どこで何が失敗したかをログに書いて止めます。**Release でも消えません**（assert と違う）。
	/// </summary>
	/// <remarks>
	/// デバイスが落ちた（DXGI_ERROR_DEVICE_REMOVED など）ときは、理由と DRED（GPU がどの命令まで進んでいたか）もログに出します。
	/// デバッガがつながっていればそこで止まり、つながっていなければメッセージを出して終了します。
	/// 失敗のあと続けても、どうせ別の所で分かりにくく落ちるので、ここで止めます。
	/// </remarks>
	void CheckHResult(HRESULT hr, const char* expression, const char* file, int line);
}

/// <summary>`EW_CHECK_HR(device->CreateXxx(...));` のように使う。失敗したら場所付きでログを書いて止める</summary>
#define EW_CHECK_HR(expression) ::EwanEngine::CheckHResult((expression), #expression, __FILE__, __LINE__)
