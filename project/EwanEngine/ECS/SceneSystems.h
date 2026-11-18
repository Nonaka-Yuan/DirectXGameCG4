#pragma once
#include <string>
#include <vector>

#include "SceneSerializer.h"
#include "World.h"

/// シーンの "systems" と部品を合わせる。部品に要るシステムは `ComponentRegistry::Register` に書く。
///
/// 順番を間違えると動きがおかしくなるので、足すときは標準の順番（SceneSystems.cpp の表1つ）を見て、正しい位置に入れる。
/// エディタの変更なら EcsScene が自動で足す。手で書いたファイルは直さず、開いたときに問題として報告する。

namespace EwanEngine::SceneSystems {

	/// <summary>今いる部品が要るシステム1つと、最初にそれを要るようにした物（知らせるため）</summary>
	struct Need {
		std::string system;
		std::string entity;
		std::string component;
	};

	/// <summary>World の部品が要るシステム全部（重ならない。見つけた順）。登録されていないシステムは入れない</summary>
	std::vector<Need> FindNeeded(const World& world);

	bool Has(const SceneSerializer::Scene& scene, const std::string& system);

	/// <summary>
	/// 標準の順番で後に来る最初のシステムの前に入れる（無ければ最後）。表に無い物（C# のシステム）の位置は動かさない。
	/// システムを回している最中に呼ばないこと（回している配列が変わるため）
	/// </summary>
	void Insert(SceneSerializer::Scene& scene, const std::string& system);

	/// <summary>外す。システムを回している最中に呼ばないこと</summary>
	void Remove(SceneSerializer::Scene& scene, const std::string& system);
}
