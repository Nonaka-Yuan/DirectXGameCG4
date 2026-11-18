#pragma once
#include <string>
#include <vector>

#include <d3d12.h>
#include <dxcapi.h>
#include <wrl.h>

namespace EwanEngine {

	/// <summary>
	/// DirectX Shader Compiler (DXC) を用いたシェーダーコンパイル管理クラス
	/// </summary>
	/// <remarks>
	/// シングルトンパターンを適用しています。
	/// エンジンの機能更新に伴い、デバッグ情報の自動埋め込み、行優先(Row-Major)レイアウト、
	/// およびUTF-8エンコードによるファイル読み込みに対応しています。
	/// </remarks>
	class ShaderCompiler {
	public:
		/// <summary>
		/// シングルトンインスタンスを取得します。
		/// </summary>
		/// <returns>ShaderCompilerのユニークインスタンスへのポインタ</returns>
		static ShaderCompiler* GetInstance();

		/// <summary>
		/// DXC関連の初期化処理を行います。
		/// </summary>
		/// <remarks>
		/// DXCのコアユーティリティ、コンパイラインスタンスを生成し、
		/// シェーダー内の #include に対応するためのデフォルトインクルードハンドラをセットアップします。
		/// </remarks>
		void Initialize();

		/// <summary>
		/// シェーダーファイルをコンパイルして実行用バイナリ(Blob)を生成します。
		/// </summary>
		/// <param name="filePath">コンパイル対象のシェーダーファイルパス (例: L"Resources/Shaders/BasicVS.hlsl")</param>
		/// <param name="profile">シェーダープロファイル (例: L"vs_6_0", L"ps_6_0", L"cs_6_0")</param>
		/// <returns>コンパイル済みの実行用シェーダーバイナリ(IDxcBlob)</returns>
		/// <remarks>
		/// エントリーポイントは "main" 固定、最適化は無効化(Development/Debug向け仕様)されます。
		/// コンパイル時の警告・エラーはエンジン内部の Logger を通じてログ出力され、エラー時はアサートが発生します。
		/// </remarks>
		Microsoft::WRL::ComPtr<IDxcBlob> Compile(
			const std::wstring& filePath,
			const wchar_t* profile,
			const std::vector<std::wstring>& defines = {}
		);

	private:
		// シングルトンのため外部からの生成・コピーを禁止
		ShaderCompiler() = default;
		~ShaderCompiler() = default;
		ShaderCompiler(const ShaderCompiler&) = delete;
		ShaderCompiler& operator=(const ShaderCompiler&) = delete;

	private:
		/// <summary>
		/// ファイル読み込みやインクルードハンドラ生成を行うDXCユーティリティ
		/// </summary>
		Microsoft::WRL::ComPtr<IDxcUtils> dxcUtils_;

		/// <summary>
		/// コンパイルを実行するコンパイラ本体 (IDxcCompiler3)
		/// </summary>
		Microsoft::WRL::ComPtr<IDxcCompiler3> dxcCompiler_;

		/// <summary>
		/// HLSL内の #include 構文を解釈・処理するためのハンドラ
		/// </summary>
		Microsoft::WRL::ComPtr<IDxcIncludeHandler> includeHandler_;
	};
}