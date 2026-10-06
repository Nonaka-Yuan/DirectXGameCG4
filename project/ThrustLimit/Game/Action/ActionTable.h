#pragma once
#include "ActionData.h"
#include <memory>
#include <string>
#include <vector>

/// <summary>
/// 1機体分の技表。JSONから読み込み、全個体で共有します。
/// </summary>
/// <remarks>
/// フレームデータは体数によらず同一なので、Model の共有リソースと同じく
/// パスをキーにキャッシュします。敵が10体いてもJSONは1度しか読みません。
///
/// 銃口の位置だけは実機を見ないと詰められないので、`DrawImGui`（デバッグ専用）から
/// 直接編集できるようにしてあります。**共有を崩していない**ので、
/// 触るとその機体の全個体が同時に変わります。
/// </remarks>
class ActionTable {
public:
	/// <summary>
	/// 技表を取得します。同じ機体名なら2回目以降はキャッシュを返します。
	/// </summary>
	/// <param name="modelName">機体名。resources/actions/&lt;modelName&gt;.json を読みます</param>
	/// <returns>技表。ファイルが無い場合は組み込みの既定値が入ったものを返します</returns>
	static const ActionTable* Acquire(const std::string& modelName);

	/// <summary>キャッシュを破棄します（アプリ終了時に1度）。</summary>
	static void Finalize();

#ifdef _DEBUG
	/// <summary>
	/// 銃口の位置を実機で詰めるための編集窓口。
	/// </summary>
	/// <remarks>
	/// **触った値はその場で本物の弾に効きます**（技表は全個体で共有しているので、
	/// その機体の全個体が同時に変わります）。球だけ動かして弾は元の位置から出る、
	/// という食い違いが起きないようにするためです。
	///
	/// 保存は `muzzleOffset` の数字だけを書き換えます。JSONを組み立て直さないので、
	/// **コメント（`_comment` など）も並び順もそのまま残ります。**
	/// 書式が想定と違って書き換えられなかったときは何もせず失敗を報告するので、
	/// そのときは Copy を押して手で貼ってください。
	/// </remarks>
	static void DrawImGui();
#endif

	/// <summary>入力に対応する技を探します。無ければ nullptr。</summary>
	const ActionData* Find(ActionInput input) const;

	/// <summary>技の総数。弾数カウンタの確保に使います。</summary>
	size_t GetCount() const { return actions_.size(); }

	const ActionData& Get(size_t index) const { return actions_[index]; }

	/// <summary>
	/// ボタンで出せる技のインデックスを引きます。無ければ -1。
	/// </summary>
	/// <remarks>
	/// derivedOnly の技（格闘の2段目以降）は飛ばします。同じ input の技が
	/// いくつ並んでいても、ボタンから出るのは1つだけです。
	/// </remarks>
	int IndexOf(ActionInput input) const;

	/// <summary>技名でインデックスを引きます。無ければ -1。</summary>
	int IndexOfName(const std::string& name) const;

	/// <summary>
	/// 技を出していないときに持っている武器のサブメッシュ名。空なら持ち替えない。
	/// </summary>
	const std::string& GetDefaultWeapon() const { return defaultWeapon_; }

	/// <summary>
	/// 弾を出すボーン名（機体ごとに1つ）。空なら機体ローカルのオフセットで撃ちます。
	/// </summary>
	/// <remarks>
	/// BulletSpec::muzzleOffset は、この名前が入っているとき**そのボーンの空間**で解釈されます。
	/// 銃を持つ手のボーン（このモデルでは R_hand）を指すのが基本で、
	/// 銃口に専用のボーンを足したならそちらを指してください（その場合オフセットは 0 になります）。
	/// </remarks>
	const std::string& GetMuzzleJoint() const { return muzzleJoint_; }

private:
	/// <summary>JSONを読んで中身を構築します。失敗したら既定値を1つ入れます。</summary>
	void Load(const std::string& filePath);

	/// <summary>ファイルが無い・壊れている場合に使う最低限のメイン射撃</summary>
	void FillDefault();

	std::vector<ActionData> actions_;

	/// <summary>技中でないときの武器。JSONの "defaultWeapon"</summary>
	std::string defaultWeapon_;

	/// <summary>弾を出すボーン名。空なら機体ローカルのオフセットで撃つ</summary>
	std::string muzzleJoint_;
};
