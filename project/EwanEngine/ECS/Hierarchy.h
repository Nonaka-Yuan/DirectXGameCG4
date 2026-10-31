#pragma once
#include "World.h"
#include "Math/MyMath.h"
#include <string>
#include <vector>

/// 親子（Transform の `parent`）を扱う操作。エディタからも窓口からも使う（ImGui に依存しない）。
///
/// 親は**名前で**指す決まりなので、名前を変えるときは子の `parent` も書き換える必要があります（`Rename`）。

namespace EwanEngine::Hierarchy {

	/// <summary>`root` と、その子・孫（Transform の parent で辿れるもの）。World に入っている順で、`root` が先頭</summary>
	std::vector<Entity*> CollectTree(const World& world, Entity& root);

	/// <summary>`entity` の直接の子（World に入っている順）</summary>
	std::vector<Entity*> ChildrenOf(const World& world, const Entity& entity);

	/// <summary>`ancestor` が `entity` 自身か、その親・祖先か（親を変えて輪にならないかの確認）</summary>
	bool IsSelfOrAncestor(const World& world, const Entity& ancestor, const Entity& entity);

	/// <summary>
	/// 親を変える（`parent` が null なら親なし）。**画面の上の位置・向き・大きさはそのまま**（新しい親から見た値に計算し直す）。
	/// </summary>
	/// <remarks>
	/// 行列から位置・回転・大きさに分け直すので、親の大きさが軸ごとに違い、しかも回っていると、ぴったりには戻らない（ゆがみは表せない）。
	/// 輪になる親（自分の子孫）は選べない（false）。Transform が無ければ付ける。
	/// </remarks>
	bool SetParent(World& world, Entity& child, Entity* parent);

	/// <summary>
	/// ワールド行列を決めて、親から見た位置・回転・大きさに直して書く（ギズモで動かしたとき）。Transform が無ければ false
	/// </summary>
	bool SetWorldMatrix(World& world, Entity& entity, const MyMath::Matrix4x4& worldMatrix);

	/// <summary>名前を変え、その名前を親にしている子の `parent` も書き換える</summary>
	void Rename(World& world, Entity& entity, const std::string& name);
}
