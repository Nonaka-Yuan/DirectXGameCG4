#pragma once
#include <string>
#include <vector>

namespace EwanEngine {

	//=============================================================================
	// 入れ替えの知らせを受ける側
	//=============================================================================


	/// <summary>
	/// スクリプトの入れ替えの前後に呼ばれたいもの（C# の部品やシステムを持っている画面）。
	/// </summary>
	/// <remarks>
	/// **Before で C# の物を全部手放してください**（部品・システムを壊す）。1つでも残ったまま古いコードを捨てると、
	/// 消えたコードを呼んで落ちます。残したい状態は Before で写しておき、After で作り直します。
	/// </remarks>
	class IScriptReloadListener {
	public:
		virtual ~IScriptReloadListener() = default;
		virtual void OnBeforeScriptReload() = 0;
		virtual void OnAfterScriptReload() = 0;
	};

	//=============================================================================
	// C# のスクリプトを動かす窓口
	//=============================================================================


	/// <summary>
	/// C# のスクリプトを動かす窓口。hostfxr（.NET 公式の組み込み方）で .NET を起動し、ゲームの C# の dll を読みます。
	/// </summary>
	/// <remarks>
	/// 置き場所は exe の隣の `scripts/`（`EwanEngine.Scripting.dll` とゲームの dll）と `nethost.dll`。
	/// ゲームの vcxproj で `EwanEngine/Scripting/Scripting.targets` を読むと、ビルドのたびにそこへ揃います。
	///
	/// **.NET の起動は1プロセスに1回だけ**（.NET の決まり）。ゲームの作り直しでは、ゲームの dll だけを捨てて読み直します。
	/// C# のシステムと部品は登録表に名前で載るので、シーンの JSON からは C++ のものと区別なく並べられます。
	///
	/// **実行中の入れ替え（Release 以外）:** ゲームのフォルダの `scripts/` の .cs を見張り、変わったら裏で
	/// `dotnet build` して、更新の頭で差し替えます。エンジンの C#（EwanEngine.Scripting）を変えたときは起動し直してください
	/// （動いている間はファイルが掴まれていて、差し替えられない）。
	/// </remarks>
	class ScriptHost {
	public:
		// --- 読む・捨てる ---
		/// <summary>
		/// ゲームの C# を読んで、システムと部品を登録します。前に読んだものは捨てます。
		/// </summary>
		/// <param name="assemblyName">拡張子なしの名前（例 "Sandbox.Scripts"）。exe の隣の scripts/ から探します</param>
		/// <returns>読めたか。.NET が無い・dll が無いときは false（ログに理由。C++ だけで続けられる）</returns>
		static bool LoadGame(const std::wstring& assemblyName);

		/// <summary>
		/// ゲームの C# を捨てます。**C# の部品とシステムを全部壊してから呼んでください**（シーンを消した後）
		/// </summary>
		static void UnloadGame();

		// --- 更新とエディタ ---
		/// <summary>
		/// 更新1回ごとに、更新の頭で呼びます（GPU の仕事が終わっていて、物を捨ててよい所）。
		/// .cs の見張り、裏のビルドの進み具合の確認、ビルドが通っていたら入れ替えをします。
		/// </summary>
		static void Update();

		/// <summary>入れ替えの状態と「今ビルド」のボタン</summary>
		static void DrawImGui();

		// --- 入れ替えの知らせ ---
		static void AddReloadListener(IScriptReloadListener* listener);
		static void RemoveReloadListener(IScriptReloadListener* listener);

		// --- 読んでいる名前 ---
		/// <summary>今登録している C# のシステムの名前</summary>
		static const std::vector<std::string>& GetSystemNames();
		/// <summary>読んでいる C# の部品の名前（エディタの「開く」ボタンは、これに入っている部品だけに出す）</summary>
		static const std::vector<std::string>& GetComponentNames();
	};
}
