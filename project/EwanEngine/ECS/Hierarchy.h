#pragma once
#include <string>
#include <unordered_map>
#include <vector>

#include "World.h"
#include "Math/MyMath.h"

/// 親子を扱う操作。エディタからも窓口からも使う（ImGui に依存しない）。
/// 親は、UI（UIRect を持つ物）なら UIRect の `parent`、それ以外は Transform の `parent`（`ParentName`）。UI の親は UI だけ、3D の親は 3D だけ。
///
/// 親は**名前で**指す決まりなので、名前を変えるときは子の `parent` も書き換える必要があります（`Rename`）。

namespace EwanEngine::Hierarchy {

	/// <summary>親の名前（UI なら UIRect の parent、それ以外は Transform の parent。無ければ空）</summary>
	const std::string& ParentName(const Entity& entity);

	/// <summary>`root` と、その子・孫（親の名前で辿れるもの）。World に入っている順で、`root` が先頭</summary>
	std::vector<Entity*> CollectTree(const World& world, Entity& root);

	/// <summary>`entity` の直接の子（World に入っている順）</summary>
	std::vector<Entity*> ChildrenOf(const World& world, const Entity& entity);

	/// <summary>親子の木（根と、親 → 直接の子）。全部を1回だけ回って作る（Hierarchy パネルが毎フレーム使う）</summary>
	struct Tree {
		/// <summary>根: 親が無いか、親の名前が見つからない物（World に入っている順）</summary>
		std::vector<Entity*> roots;
		/// <summary>親 → 直接の子（World に入っている順）</summary>
		std::unordered_map<const Entity*, std::vector<Entity*>> children;

		/// <summary>`entity` の直接の子。無ければ空</summary>
		const std::vector<Entity*>& ChildrenOf(const Entity& entity) const;
	};

	/// <summary>
	/// 今の World の木を作る。親は `FindByName`（同じ名前が2つあれば先に入った方。Transform が親にする物と同じ）。
	/// 自分の名前を親にしている物は根にする。木を作った後に親子を変えても、この木は変わらない（次に作るときに効く）
	/// </summary>
	Tree BuildTree(const World& world);

	/// <summary>`ancestor` が `entity` 自身か、その親・祖先か（親を変えて輪にならないかの確認）</summary>
	bool IsSelfOrAncestor(const World& world, const Entity& ancestor, const Entity& entity);

	/// <summary>
	/// 親を変える（`parent` が null なら親なし）。**画面の上の位置・向き・大きさはそのまま**（新しい親から見た値に計算し直す）。
	/// </summary>
	/// <remarks>
	/// 行列から位置・回転・大きさに分け直すので、親の大きさが軸ごとに違い、しかも回っていると、ぴったりには戻らない（ゆがみは表せない）。
	/// 輪になる親（自分の子孫）は選べない（false）。Transform が無ければ付ける。
	/// UI（UIRect を持つ物）は、**画面の上の四角がそのまま**になるよう position と size を計算し直す（アンカーと pivot はそのまま）。
	/// UI の親は UI だけ、3D の親は 3D だけ（混ぜると false）。
	/// </remarks>
	bool SetParent(World& world, Entity& child, Entity* parent);

	/// <summary>
	/// ワールド行列を決めて、親から見た位置・回転・大きさに直して書く（ギズモで動かしたとき）。Transform が無ければ false
	/// </summary>
	bool SetWorldMatrix(World& world, Entity& entity, const MyMath::Matrix4x4& worldMatrix);

	/// <summary>名前を変え、その名前を親にしている子の `parent` も書き換える</summary>
	void Rename(World& world, Entity& entity, const std::string& name);
}
