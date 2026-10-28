#pragma once
#include "ISystem.h"
#include "World.h"
#include <memory>
#include <string>
#include <vector>

namespace EwanEngine {

	/// <summary>
	/// シーンの JSON と World を行き来させます。形はこう:
	/// </summary>
	/// <remarks>
	/// <code>
	/// {
	///   "systems": [ "KeyboardMove", "Transform", "Camera", "Render" ],
	///   "entities": [
	///     { "name": "Box", "components": { "Transform": { "position": [0, 0.5, 0] }, "MeshRenderer": {} } }
	///   ]
	/// }
	/// </code>
	/// 書いていない値はコンポーネントの既定値になります。
	/// 登録されていない名前（コンポーネント・システム）は動かさずにログに出し、**保存のときはそのまま書き戻します。**
	/// </remarks>
	class SceneSerializer {
	public:
		struct Scene {
			/// <summary>JSON に書いてあった順の全部の名前（登録されていないものも。保存でそのまま書き戻す）</summary>
			std::vector<std::string> systemNames;
			/// <summary>実際に回すもの。登録されていない名前の分は無い</summary>
			std::vector<std::unique_ptr<ISystem>> systems;
		};

		/// <summary>World を空にしてから読みます。ファイルが無い・壊れているときは false（World は空のまま）</summary>
		static bool Load(const std::string& path, World& world, Scene& scene);

		static bool Save(const std::string& path, const World& world, const Scene& scene);

		/// <summary>ファイルを通さない版。スクリプトの入れ替えで、今の状態を写して戻すのに使います</summary>
		static nlohmann::ordered_json ToJson(const World& world, const Scene& scene);
		/// <summary>World と Scene を空にしてから JSON の中身で作り直します</summary>
		static void FromJson(const nlohmann::ordered_json& root, World& world, Scene& scene);
	};
}
