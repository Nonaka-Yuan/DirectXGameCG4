#pragma once

namespace EwanEngine {

	class World;

	/// <summary>
	/// 振る舞い1つぶん。`World::ForEach` で関係のあるエンティティを拾って処理します。
	/// </summary>
	/// <remarks>
	/// **時間は引数で渡しません。`Update` 1回が60fps基準の1フレームです**（参考記事の deltaTime は使わない）。
	/// どのシステムをどの順で回すかはシーンの JSON の `"systems"` に書きます。
	/// 状態はなるべくコンポーネントに置き、システム自身は空っぽに近く保ってください（読み直しで作り直されます）。
	/// </remarks>
	class ISystem {
	public:
		virtual ~ISystem() = default;

		/// <summary>60Hz固定の更新1回ぶん</summary>
		virtual void Update(World& world) { (void)world; }

		/// <summary>描画1回ぶん。値を書き換えないでください（1回の描画の間に更新が0回のことも2回のこともある）</summary>
		virtual void Draw(World& world) { (void)world; }
	};
}
