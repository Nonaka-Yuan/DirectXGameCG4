#pragma once
#include <string>
#include <vector>

namespace EwanEngine {

	/// <summary>
	/// C# のスクリプトを動かす窓口。hostfxr（.NET 公式の組み込み方）で .NET を起動し、ゲームの C# の dll を読みます。
	/// </summary>
	/// <remarks>
	/// 置き場所は exe の隣の `scripts/`（`EwanEngine.Scripting.dll` とゲームの dll）と `nethost.dll`。
	/// ゲームの vcxproj で `EwanEngine/Scripting/Scripting.targets` を読むと、ビルドのたびにそこへ揃います。
	///
	/// **.NET の起動は1プロセスに1回だけ**（.NET の決まり）。ゲームの作り直しでは、ゲームの dll だけを捨てて読み直します。
	/// C# のシステムは `SystemRegistry` に名前で登録されるので、シーンの JSON からは C++ のシステムと区別なく並べられます。
	/// </remarks>
	class ScriptHost {
	public:
		/// <summary>
		/// ゲームの C# を読んで、システムを登録します。前に読んだものは捨てます。
		/// </summary>
		/// <param name="assemblyName">拡張子なしの名前（例 "Sandbox.Scripts"）。exe の隣の scripts/ から探します</param>
		/// <returns>読めたか。.NET が無い・dll が無いときは false（ログに理由。C++ だけで続けられる）</returns>
		static bool LoadGame(const std::wstring& assemblyName);

		/// <summary>
		/// ゲームの C# を捨てます。**C# のシステムを全部壊してから呼んでください**（シーンを消した後）
		/// </summary>
		static void UnloadGame();

		/// <summary>今登録している C# のシステムの名前</summary>
		static const std::vector<std::string>& GetSystemNames();
	};
}
