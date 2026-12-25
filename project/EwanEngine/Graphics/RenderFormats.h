#pragma once
#include <dxgiformat.h>

namespace EwanEngine {

	//=============================================================================
	// 描画先の形式の決まり
	//=============================================================================


	/// <summary>
	/// ゲームの絵の色の形式。1 を超える明るさを持てる HDR（16bit の小数）。
	/// 最後に HdrPostProcess がトーンマップして kDisplayFormat の絵にする
	/// </summary>
	inline constexpr DXGI_FORMAT kSceneColorFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;

	/// <summary>画面に出す絵（仕上げた絵・スワップチェーン・エディタのプレビュー）の色の形式</summary>
	inline constexpr DXGI_FORMAT kDisplayFormat = DXGI_FORMAT_R8G8B8A8_UNORM;

	/// <summary>深度の形式。深度を使う PSO は全部この形式で作る（描画先の深度もこれに合わせる）</summary>
	inline constexpr DXGI_FORMAT kDepthFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
}
