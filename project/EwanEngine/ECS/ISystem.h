#pragma once

namespace EwanEngine {

	class World;

	/// <summary>
	/// 振る舞い1つぶん。`World::ForEach` で関係のあるエンティティを拾って処理します。
	/// </summary>
	/// <remarks>
	/// **`Update` は固定の刻みで回ります。進んだ時間は `world.Clock().DeltaTime()`（秒）。動く物は「毎秒の値 × DeltaTime」で進めます**（`GameClock`）。
	/// どのシステムをどの順で回すかはシーンの JSON の `"systems"` に書きます。
	/// 状態はなるべくコンポーネントに置き、システム自身は空っぽに近く保ってください（読み直しで作り直されます）。
	/// </remarks>
	class ISystem {
	public:
		virtual ~ISystem() = default;

		/// <summary>固定の刻みの更新1回ぶん（進んだ時間は world.Clock().DeltaTime()）</summary>
		virtual void Update(World& world) { (void)world; }

		/// <summary>
		/// エディタで止めている間（編集中・一時停止）も Update を回すか。既定は false（ゲームを進めるシステム: 入力・動き・当たり・C#）。
		/// 値から結果を計算するだけでゲームを進めないシステム（行列・カメラ・描画の準備・UI）は true にする。
		/// true のシステムの中でゲームを進める処理があれば `World::IsSimulating` で分ける
		/// </summary>
		virtual bool RunsWhileStopped() const { return false; }

		/// <summary>描画1回ぶん。値を書き換えないでください（1回の描画の間に更新が0回のことも2回のこともある）</summary>
		virtual void Draw(World& world) { (void)world; }

		/// <summary>
		/// 画面の 2D（UI）を描く。`Draw` の絵をトーンマップした後の、画面の絵に描く（明るさの丸めが UI の色に掛からないように）。
		/// 3D の物はここで描かない（深さのバッファが無い）
		/// </summary>
		virtual void DrawUI(World& world) { (void)world; }
	};
}
