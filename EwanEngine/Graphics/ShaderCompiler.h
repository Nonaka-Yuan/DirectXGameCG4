#pragma once
#include <d3d12.h>
#include <dxcapi.h>
#include <wrl.h>
#include <string>

namespace EwanEngine {
	class ShaderCompiler {
	public:
		// シングルトンインスタンスの取得
		static ShaderCompiler* GetInstance();

		// 初期化処理（DXC関連のインスタンス生成）
		void Initialize();

		// シェーダーのコンパイル
		Microsoft::WRL::ComPtr<IDxcBlob> Compile(
			const std::wstring& filePath,
			const wchar_t* profile
		);

	private:
		ShaderCompiler() = default;
		~ShaderCompiler() = default;
		ShaderCompiler(const ShaderCompiler&) = delete;
		ShaderCompiler& operator=(const ShaderCompiler&) = delete;

		// DXC関連のオブジェクト
		Microsoft::WRL::ComPtr<IDxcUtils> dxcUtils_;
		Microsoft::WRL::ComPtr<IDxcCompiler3> dxcCompiler_;
		Microsoft::WRL::ComPtr<IDxcIncludeHandler> includeHandler_;
	};
}