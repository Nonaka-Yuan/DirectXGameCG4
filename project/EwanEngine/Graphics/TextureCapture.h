#pragma once
#include <string>

#include "Graphics/GpuResource.h"

namespace EwanEngine {

	/// <summary>
	/// 描き終えた絵（kDisplayFormat）を PNG に書きます。終わったとき、絵は呼ぶ前と同じ状態に戻っています。
	/// </summary>
	/// <remarks>
	/// GPU の完了を待つので、そのフレームは少し止まります。コマンドリストも開き直すので、
	/// **呼んだ後に続けて描くなら、描画先・ビューポート・ディスクリプタヒープを設定し直してください。**
	/// </remarks>
	/// <returns>書けたか。失敗の理由は error へ</returns>
	bool SaveTextureToPng(GpuResource& texture, const std::wstring& path, std::string& error);
}
