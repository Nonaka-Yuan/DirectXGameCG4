#pragma once
#include "externals/nlohmann/json.hpp"

namespace EwanEngine {

	class Entity;

	/// <summary>
	/// コンポーネントの基底。**データだけを持ち、振る舞いはシステムに書きます。**
	/// </summary>
	/// <remarks>
	/// シーンの JSON と行き来するので、保存したい値は `Load` / `Save` の両方に書いてください。
	/// GPU のバッファなど実行時にだけ要るものは保存せず、システムが初めて触ったときに作ります。
	/// 種類の名前（JSON のキー）は `ComponentRegistry` に登録したときに決まります。
	/// </remarks>
	class IComponent {
	public:
		virtual ~IComponent() = default;

		/// <summary>JSON から値を読みます。キーが無ければ今の値（既定値）のまま</summary>
		virtual void Load(const nlohmann::json& json) { (void)json; }

		/// <summary>JSON に書き出します。`Load` で読み戻せる形にしてください</summary>
		virtual nlohmann::json Save() const { return nlohmann::json::object(); }

		/// <summary>
		/// インスペクタに出す編集欄（ImGui）。Debug 以外では呼ばれません。
		/// </summary>
		/// <remarks>
		/// 書かなければ、`Save()` の JSON から編集欄を自動で作り、変えたら `Load()` に戻します（JsonInspector）。
		/// 度とラジアンの換算など、見せ方を変えたいときだけ書いてください。
		/// </remarks>
		virtual void Inspect();

		/// <summary>
		/// エディタの「+ 部品を足す」で付けた直後（エンティティに入る前）に1回呼ばれます。Debug だけ。
		/// </summary>
		/// <remarks>
		/// 人が付けたときだけの初めの値（Collider は押し離す、など）。**ファイルを読んだときの既定値は変えない**（書いていないキーの意味が変わるため）。
		/// </remarks>
		virtual void OnAddedInEditor(const Entity& entity) { (void)entity; }
	};
}
