#pragma once
#include <string>
#include <vector>

#include "externals/nlohmann/json.hpp"

#include "World.h"
#include "Math/MyMath.h"

/// プレハブ: エンティティのひな形（親子ごと）。`resources/prefabs/<名前>.json` に、シーンと同じ形で書きます。
///
/// <code>
/// { "entities": [
///     { "name": "Shot", "components": { "Transform": {}, "Collider": { ... } } },
///     { "name": "Glow", "components": { "Transform": { "parent": "Shot" }, "MeshRenderer": {} } }
/// ] }
/// </code>
///
/// - **最初の1つが親**。ほかは親子でつながっていてもいなくてもよい（まとめて出し、まとめて消す）。
/// - 出すたびに名前を付け直す（`Shot`、`Shot#2` …）。親は名前で指す決まりなので、同じ名前が2つあると子が違う親に付くため。
///   子の `parent` も新しい名前に書き換える。
/// - シーンに置いたものは**つながったまま**: シーンには `"prefab": "Coin"` とプレハブと違う所だけを書く。
///   プレハブのファイルを直すと、置いたもの全部に効く（読み直したとき）。

namespace EwanEngine::Prefab {

	/// <summary>`resources/prefabs/<name>.json` を読む（一度読んだら覚える）。無い・壊れていれば nullptr（1回だけ問題として報告）</summary>
	const nlohmann::ordered_json* Find(const std::string& name);

	/// <summary>覚えたプレハブを忘れる（シーンの読み直しで、直したファイルを読み直すため）</summary>
	void ClearCache();

	/// <summary>`resources/prefabs/` にある名前の一覧</summary>
	std::vector<std::string> List();

	struct SpawnOptions {
		/// <summary>親の名前。空ならプレハブの名前から重ならない名前を作る（シーンに書いた名前はそのまま使う）</summary>
		std::string rootName;
		const MyMath::Vector3* position = nullptr;
		const MyMath::Quaternion* rotation = nullptr;
		/// <summary>シーンの JSON に書いた「違う所」（"components" / "removed" / "children"）。無ければ nullptr</summary>
		const nlohmann::ordered_json* overrides = nullptr;
	};

	/// <summary>
	/// プレハブを出して、親を返します。プレハブが無ければ nullptr。
	/// </summary>
	/// <remarks>
	/// **すぐに作ります**（予約しない）。回している途中に作っても、その回には入らない（World::ForEach と Behaviours の決まり）ので壊れません。
	/// 後に並んだシステム（Transform・Collision・Render）は同じフレームで扱うので、出したフレームから画面に出ます。
	/// </remarks>
	Entity* Instantiate(World& world, const std::string& prefab, const SpawnOptions& options = {});

	/// <summary>
	/// 消す予約。子・孫（Transform の parent で辿れるもの）と、同じプレハブから出た子もまとめて（Unity の Destroy と同じ）。
	/// </summary>
	void DestroyTree(World& world, EntityId id);

	/// <summary>シーンに書く形: `name` と `prefab` と、プレハブと違う所だけ（"components" / "removed" / "children"）</summary>
	nlohmann::ordered_json SaveInstance(const World& world, const Entity& root);

	/// <summary>
	/// `root` と子・孫を `resources/prefabs/<名前>.json` に書き出し、置いてあったものをそのプレハブにつなぎます。書いた名前を返す（失敗は空）。
	/// </summary>
	/// <remarks>
	/// 名前は `root` の名前から `#2` などを取ったもの。同じ名前のファイルがあれば `名前_2` …（上書きしない）。
	/// 親の外への `parent`（root の親）は書かない。中に別のプレハブから出たものがあれば、つながりを切って中身ごと書く（入れ子は無いため）。
	/// </remarks>
	std::string SaveAsPrefab(World& world, Entity& root);

	/// <summary>`base` が空いていればそのまま、使われていれば `base#2`、`base#3` …</summary>
	std::string UniqueName(const World& world, const std::string& base);
}
