#include "ShaderCompiler.h"
#include "base/Logger.h"
#include <cassert>
#include <format>

#pragma comment(lib, "dxcompiler.lib")

namespace EwanEngine {
	ShaderCompiler* ShaderCompiler::GetInstance() {
		static ShaderCompiler instance;
		return &instance;
	}

	void ShaderCompiler::Initialize() {
		HRESULT hr = S_FALSE;

		// dxCompilerを初期化
		hr = DxcCreateInstance(CLSID_DxcUtils, IID_PPV_ARGS(&dxcUtils_));
		assert(SUCCEEDED(hr));
		hr = DxcCreateInstance(CLSID_DxcCompiler, IID_PPV_ARGS(&dxcCompiler_));
		assert(SUCCEEDED(hr));

		// includeに対応するための設定
		hr = dxcUtils_->CreateDefaultIncludeHandler(&includeHandler_);
		assert(SUCCEEDED(hr));
	}

	Microsoft::WRL::ComPtr<IDxcBlob> ShaderCompiler::Compile(const std::wstring& filePath, const wchar_t* profile) {
		// これからシェーダーをコンパイルする旨をログに出す
		EwanEngine::Log(EwanEngine::ConvertString(std::format(L"Begin CompileShader,path:{},profile:{}", filePath, profile)));
		// 受け取ったCOMオブジェクトは全部 ComPtr で持つ（関数を抜けるときに解放される）
		using Microsoft::WRL::ComPtr;

		// ファイルを読む
		ComPtr<IDxcBlobEncoding> shaderSource;
		HRESULT hr = dxcUtils_->LoadFile(filePath.c_str(), nullptr, &shaderSource);
		// 読み込めなかったら止める
		assert(SUCCEEDED(hr));
		// 読み込んだファイルの内容を設定する
		DxcBuffer shaderSourceBuffer;
		shaderSourceBuffer.Ptr = shaderSource->GetBufferPointer();
		shaderSourceBuffer.Size = shaderSource->GetBufferSize();
		shaderSourceBuffer.Encoding = DXC_CP_UTF8; // UTF-8でエンコードされていることを伝える
		// Compileする
		LPCWSTR arguments[] = {
			filePath.c_str(),
			L"-E", L"main", // エントリーポイントはmain関数
			L"-T", profile, // シェーダープロファイルを指定
			L"-Zi",L"-Qembed_debug",	 // デバッグ情報を埋め込む
			L"-Od",	 // 最適化はしない
			L"-Zpr", // メモリレイアウトは行優先

		};
		// 実際にシェーダーをコンパイルする
		ComPtr<IDxcResult> shaderResult;
		hr = dxcCompiler_->Compile(
			&shaderSourceBuffer,	// 読み込んだファイル
			arguments,				// コンパイルオプション
			_countof(arguments),	// コンパイルオプションの数
			includeHandler_.Get(),			// includeが含まれた諸々
			IID_PPV_ARGS(&shaderResult)	// コンパイル結果
		);
		assert(SUCCEEDED(hr));
		// 警告、エラーが出てないか確認する
		ComPtr<IDxcBlobUtf8> shaderError;
		shaderResult->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&shaderError), nullptr);
		if (shaderError != nullptr && shaderError->GetStringLength() != 0) {
			EwanEngine::Log(shaderError->GetStringPointer());
			assert(false);
		}
		// Compile結果を受け取って返す
		// コンパイル結果から実行用のバイナリ部分を取得
		ComPtr<IDxcBlob> shaderBlob;
		hr = shaderResult->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&shaderBlob), nullptr);
		assert(SUCCEEDED(hr));
		// シェーダーのコンパイルが成功した旨をログに出す
		EwanEngine::Log(EwanEngine::ConvertString(std::format(L"Complete Succeeded, path:{}, profile:{}", filePath, profile)));
		// 実行用のバイナリを返す
		return shaderBlob;
	}
}
