#pragma once
#include <filesystem>
#include <string>

#include "ScriptInterop.h"

namespace EwanEngine::CppScripts {

	/// ゲームの C++ スクリプト（`Games/名前/scripts/*.cpp`）の DLL を、ビルドする・見張る・読む・捨てる。
	/// 登録表に載せるのと入れ替えの順番は ScriptHost（C# と同じ道を通す）。なぜこの形かは docs/design/scripting_cpp.md。

	enum class Status { None, Watching, Building, Failed };

	// --- ゲームを開く・閉じる ---
	/// <summary>
	/// `sourceDir/名前.vcxproj` があれば、要るときだけビルドして待つ。無ければ `outputDir` に作ってある DLL を使う。
	/// </summary>
	/// <returns>読める DLL があるか（C++ スクリプトの無いゲームも false。問題にはしない）</returns>
	bool Open(const std::filesystem::path& sourceDir, const std::wstring& name, const std::filesystem::path& outputDir);
	void Close();
	bool HasDll();

	// --- 見張りとビルド ---
	/// <summary>更新の頭で毎回呼ぶ。裏のビルドが通って新しい DLL ができたら、その1回だけ true（呼んだ側が入れ替える）</summary>
	bool Update();
	void RequestBuild();
	Status GetStatus();
	/// <summary>最後に失敗したビルドの、最初のエラー</summary>
	const std::string& LastError();

	// --- 読む・捨てる ---
	/// <summary>DLL の写しを読んで、関数の表を渡し合う</summary>
	bool Load(const ScriptInterop::NativeApi& native, ScriptInterop::ManagedApi& api);
	/// <summary>DLL を捨てる。**先に `api.UnloadGame` でスクリプトを全部壊しておくこと**</summary>
	void Unload();
}
