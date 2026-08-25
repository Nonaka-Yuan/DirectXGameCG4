#pragma once
#include <string>

/// <summary>
/// 機体1種類ぶんの「体の寸法と置き方」。
/// </summary>
/// <remarks>
/// 技表（`ActionTable`）・AI表（`AIBehaviorTable`）・噴射（`ThrusterTable`）と同じく、
/// **機体名をキーに JSON から読んで全個体で共有**します。
/// `resources/machines/<機体名>.json` を読み、無ければ既定値のまま動きます。
/// 既定値は OO_Frame の値そのものなので、JSONを置かない機体は今までどおりの見え方になります。
///
/// ここに置くのは「体の形」と「どのテーブルを引くか」だけです。速度やブーストは
/// `Locomotion::Parameters`、フレームデータは技表の担当で、そちらへ混ぜないでください。
/// </remarks>
struct MachineSpec {
	/// <summary>
	/// 技表（`ActionTable`）を引くキー。
	/// </summary>
	/// <remarks>
	/// **既定は機体IDそのものです。** 別の機体の技表を借りたいときだけJSONで指定します。
	///
	/// 「同じ骨格・同じ技で、モデルだけ違う」機体（色違いの敵など）のための逃げ道です。
	/// 技表をコピーして持たせると、**片方だけ調整して片方を忘れます。**
	/// 検証テストが見に行くのも片方だけなので、ズレても気づけません。
	///
	/// `MachineTable::Acquire` が空なら機体IDで埋めるので、
	/// **読む側は常に有効な名前として扱えます**（フォールバックを書く必要はありません）。
	/// </remarks>
	std::string actions;

	/// <summary>
	/// 噴射の設定（`ThrusterTable`）を引くキー。
	/// </summary>
	/// <remarks>
	/// 考え方は `actions` と同じです。リグが同じならノズルの位置も同じなので、
	/// モデルだけ違う機体は元の機体を指すだけで済みます。
	///
	/// **どのボーンに付けるかは `thrusterJoint` の担当です。** ここは設定ファイルのキーでしかなく、
	/// `thrusterJoint` が空なら、こちらに何を書いても噴射そのものが付きません。
	/// </remarks>
	std::string effects;

	/// <summary>
	/// 機体中心の高さ（ロックオンマーカーと被弾判定の中心）。
	/// </summary>
	/// <remarks>
	/// **機体の底面からの高さ**です。`floatHeight` で浮かせても勝手に追従するので、
	/// 浮遊機体だからといってここを足し込まないでください。
	///
	/// 見た目の中心よりやや上に置くのが定石です（マーカーが胸〜頭に乗る）。
	/// 目安は `tests/bin/mesh_dump.exe <glb>` が出す「中心の高さ」。
	/// </remarks>
	float centerHeight = 5.0f;

	/// <summary>当たり判定の半径。見た目より少し大きめに取って当たり感を出す</summary>
	float hitRadius = 3.0f;

	/// <summary>
	/// 地面から浮いている高さ。`Locomotion::Parameters::groundY` になります。
	/// </summary>
	/// <remarks>
	/// **浮遊機体はこれで浮かせてください。モデル側に焼かないこと。**
	/// ここに入れておけば ImGui で詰められますし、座標そのものが上がるので
	/// ロックオンも被弾判定も弾の狙い先も全部ついてきます。
	///
	/// 0 なら地上機です。着地硬直やジャンプの判定もこの高さが基準になります。
	/// </remarks>
	float floatHeight = 0.0f;

	/// <summary>
	/// 描画だけを上下にずらす量。**アセットのピボットのズレを吸収するためのものです。**
	/// </summary>
	/// <remarks>
	/// このエンジンの約束は「root（原点）＝機体の底面、y=0」です。
	/// Blender側で原点が底面に無いモデルは、ここで差を埋めます。
	/// `tests/bin/mesh_dump.exe` が出す「最下点の高さ」の符号を反転した値が入ります。
	///
	/// **浮かせる目的で使わないでください。** 見た目しか動かないので、
	/// ロックオンも当たり判定も置き去りになります。浮かせるのは `floatHeight` です。
	///
	/// モデルを正しい原点で描き直したら 0 に戻してください。
	/// </remarks>
	float modelOffsetY = 0.0f;

	/// <summary>モデルの正面と yaw=0 のズレを吸収する角度（ラジアン）</summary>
	float modelYawOffset = 0.0f;

	/// <summary>
	/// 技を出しているあいだ、**機体ごと**狙い先を向くか。
	/// </summary>
	/// <remarks>
	/// **上半身を捻れないリグ向けの設定です。**
	/// OO_Frame は waist / body / head の背骨があるので、体は進行方向を向いたまま
	/// 上半身だけで相手を狙えます（`Character::UpdateUpperBodyAim`）。
	/// 背骨のボーンが無い機体はそれができないので、代わりに機体ごと回します。
	///
	/// 勢いは殺しません（`Locomotion::RequestFaceLock`）。撃ちながら横へ流れられます。
	/// 背を向けて出したときの振り向き撃ち（技データの `faceTarget`）とは別物で、
	/// そちらが成立しているフレームはそちらが優先されます。
	/// </remarks>
	bool faceAimWhileActing = false;

	/// <summary>耐久値。`Status::Parameters::maxHp` になります</summary>
	float maxHp = 620.0f;

	/// <summary>
	/// 撃破の爆発の大きさの比。
	/// </summary>
	/// <remarks>
	/// 爆発の**仕組み**は全機共通（`ExplosionEffect` を1つ共有）ですが、大きさまで同じにすると
	/// 小さい機体の爆発が本体の何倍にもなります。全高の比を目安にしてください
	/// （OO_Frame の全高6.2を1.0とすると、全高2.0の Mark.09 は0.5前後）。
	/// </remarks>
	float explosionScale = 1.0f;

	/// <summary>
	/// バーニアの位置の基準にするボーン名。
	/// </summary>
	/// <remarks>
	/// **空文字なら噴射そのものを付けません。** 浮遊機体やバーニアを持たない機体用です。
	/// 名前を書いてもそのボーンがモデルに無ければ、機体ローカルのオフセットに落ちます。
	/// </remarks>
	std::string thrusterJoint = "body";
};

/// <summary>
/// 機体名 → `MachineSpec` のキャッシュ。
/// </summary>
class MachineTable {
public:
	/// <summary>
	/// 機体の寸法を取得します。同じ機体名なら2回目以降はキャッシュを返します。
	/// </summary>
	/// <param name="modelName">機体ID。resources/machines/&lt;modelName&gt;.json を読みます</param>
	/// <returns>
	/// 寸法。ファイルが無い場合は組み込みの既定値が入ったものを返します（nullptrは返しません）。
	/// `actions` / `effects` は空のままでは返りません。必ず有効なキーが入っています。
	/// </returns>
	static const MachineSpec* Acquire(const std::string& modelName);

	/// <summary>キャッシュを破棄します（アプリ終了時に1度）。</summary>
	static void Finalize();
};
