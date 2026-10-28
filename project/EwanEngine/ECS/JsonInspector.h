#pragma once
#include "externals/nlohmann/json.hpp"

namespace EwanEngine {

	/// <summary>
	/// JSON の object の中身を、そのまま ImGui の編集欄にします。変えたら true。
	/// </summary>
	/// <remarks>
	/// `IComponent::Inspect` を書いていない部品（C# の部品も）は、これで `Save()` の結果を編集して `Load()` に戻します。
	///
	/// `schema` はキー → 型名（"float" / "int" / "bool" / "string" / "vec2" / "vec3" / "vec4" / "color"）。
	/// 無ければ JSON の見た目から決めます（ただし JSON では 1.0 と 1 の区別が付かないことがあるので、
	/// 小数の欄が整数の欄に見えることがある。C# の部品はスキーマを渡すので起きない）。
	/// Debug 以外では何もせず false。
	/// </remarks>
	bool InspectJson(nlohmann::json& value, const nlohmann::json* schema = nullptr);
}
