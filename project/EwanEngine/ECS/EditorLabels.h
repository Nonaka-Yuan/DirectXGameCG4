#pragma once
#include <string>
#include <string_view>

/// エディタ（インスペクタ）に出す、部品の値の日本語の名前と説明の表。
///
/// **画面の言葉は日本語、データの名前（部品の名前・JSON のキー）は英語**（docs/design/editor.md）。
/// 欄には日本語の名前を出し、マウスを乗せると説明と JSON のキーが出る。表に無いキー（C# の部品のフィールドなど）はキーのまま。
/// ImGui の ID はキーで決める（"寿命###lifeFrames"）ので、名前を直しても欄の状態は変わらない。

namespace EwanEngine::EditorLabels {

	//=============================================================================
	// 名前と説明の表
	//=============================================================================


	/// <summary>キー1つの日本語の名前と説明</summary>
	struct Text {
		const char* label;
		const char* help;
	};

	/// <summary>部品の名前（"Transform"）とキーで引く。無ければ nullptr</summary>
	const Text* Find(std::string_view component, std::string_view key);

	//=============================================================================
	// 今の部品（ComponentScope）
	//=============================================================================


	/// <summary>
	/// 今インスペクタに出している部品（SceneEditor が部品ごとに作る）。この間の `Label` / `Help` はこの部品の表を引く
	/// </summary>
	class ComponentScope {
	public:
		explicit ComponentScope(std::string_view component);
		~ComponentScope();
		ComponentScope(const ComponentScope&) = delete;
		ComponentScope& operator=(const ComponentScope&) = delete;

	private:
		std::string previous_;
	};

	//=============================================================================
	// 欄の名前と説明
	//=============================================================================


	/// <summary>
	/// 欄の名前（ImGui に渡す文字）。表にあれば "日本語###key"、無ければ key。次の数回の呼び出しまで有効
	/// </summary>
	const char* Label(std::string_view key);

#ifdef USE_IMGUI
	/// <summary>直前の欄にマウスが乗っていたら、説明と JSON のキーを出す（表に無いキーはキーだけ）</summary>
	void Help(std::string_view key);

	/// <summary>作り方の間違いを知らせる文（橙・幅で折り返す）</summary>
	void Warning(const char* format, ...);
#endif
}
