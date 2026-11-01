#pragma once
#include <optional>
#include <string>
#include <vector>

namespace EwanEngine {

	/// <summary>
	/// ゲームの `resources/scenes/` にあるシーンの一覧。**シーンは名前（ファイル名から .json を除いた物）で呼びます。**
	/// </summary>
	/// <remarks>
	/// - 中のフォルダも全部見る（`stages/stage1.json` の名前は "stage1"、グループは "stages"）。
	///   名前にフォルダを含めないのは、C# の `Scene.Load("stage1")` や起動シーンの指定が、ファイルを動かしても変わらないようにするため。
	/// - **同じ名前が2つあれば、どちらも使わない**（どちらを開くか決まらない）。開こうとしたら問題として報告する。
	/// - 一覧は覚えない。呼ぶたびにフォルダを見る（起動中に作ったシーンもすぐ出る。数十本なら速さは問題にならない）。
	/// - ImGui に依存しない（窓口・C# からも使う）。
	/// </remarks>
	namespace SceneCatalog {

		struct Entry {
			/// <summary>呼ぶ名前（ファイル名から .json を除いた物）</summary>
			std::string name;
			/// <summary>ゲームのフォルダからの相対パス（"resources/scenes/stages/stage1.json"）</summary>
			std::string path;
			/// <summary>resources/scenes/ からのフォルダ（直下なら空。入れ子は "a/b"）</summary>
			std::string group;
			/// <summary>同じ名前が別のフォルダにもある（開けない）</summary>
			bool duplicate = false;
		};

		/// <summary>シーンのフォルダ（ゲームのフォルダからの相対）</summary>
		constexpr const char* kFolder = "resources/scenes";

		/// <summary>全部のシーン（グループ → 名前の順）</summary>
		std::vector<Entry> List();

		/// <summary>名前からパス。無い・同じ名前が2つあるときは空（理由は `error` に）</summary>
		std::optional<std::string> Find(const std::string& name, std::string* error = nullptr);

		/// <summary>
		/// 名前でもパスでも受けてパスにする（"stage1" も "resources/scenes/stage1.json" も）。
		/// ".json" で終わる物はパスとみなし、ファイルがあればそのまま返す
		/// </summary>
		std::optional<std::string> Resolve(const std::string& nameOrPath, std::string* error = nullptr);

		/// <summary>パスから名前（ファイル名から .json を除いた物）</summary>
		std::string NameOf(const std::string& path);

		/// <summary>
		/// 新しいシーンの名前として使えるか（英数字と _ - と、フォルダの区切りの /）。
		/// 使えなければ理由を返す（使えるなら空）。同じ名前がどこかのフォルダにあっても使えない
		/// </summary>
		std::string ValidateNewName(const std::string& nameWithFolder);

		/// <summary>"stages/stage1" → "resources/scenes/stages/stage1.json"</summary>
		std::string PathForNewName(const std::string& nameWithFolder);

		/// <summary>同じ名前が2つあるものを、問題として報告する（起動したときに1回）</summary>
		void ReportDuplicates();
	}
}
