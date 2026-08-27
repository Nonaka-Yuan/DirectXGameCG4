#pragma once
#include "BattleWorld.h"
#include "SceneLayout.h"
#include "SceneUi.h"
#include <array>
#include <memory>

/// <summary>
/// 画面の流れ（タイトル → 戦闘 → 結果）を回す役。
/// </summary>
/// <remarks>
/// **戦場（`BattleWorld`）はここが持ち、アプリが終わるまで生かします。**
/// シーンと一緒に作り直すと、やり直しのたびに `.glb` の読み込みとGPU確保が走ります。
/// 遊び直すのは `BattleWorld::Reset()` です。
///
/// シーンごとにクラスを分けていないのは、3つとも「戦場を回すかどうか」と
/// 「どの絵とメニューを出すか」しか違わないためです。**分けると、
/// 戦場を借りるための配線が3箇所に増えます。**
/// 画面ごとの処理が育ってきたら、そのときに切り出してください。
/// </remarks>
class SceneManager {
public:
	void Initialize();
	void Update();
	void Draw();

	/// <summary>アプリを終わらせたいか。main のループがこれを見て抜けます</summary>
	bool WantsQuit() const { return wantsQuit_; }

	void DrawImGui();

private:
	/// <summary>今どの画面か</summary>
	enum class Phase {
		/// <summary>タイトル。何か押すまではメニューを出さない</summary>
		TitleAttract,
		/// <summary>タイトルのメニュー（スタート / プラクティス / やめる）</summary>
		TitleMenu,
		/// <summary>
		/// タイトルから戦闘へ移るあいだの暗転。**入力は受けません。**
		/// </summary>
		/// <remarks>
		/// タイトルを描いたまま、上から幕をだんだん濃くします。
		/// 真っ暗になったところで戦場を組み立て、**閉じた扉が開く**ところへ繋ぎます
		/// （扉は真っ黒から始まるので、切り替わりの境目が見えません）。
		/// </remarks>
		TitleFadeOut,
		/// <summary>戦闘。決着がつくまで戦場を回す</summary>
		Battle,
		/// <summary>
		/// ポーズ。**戦場は止まっています**（`Update` を呼びません）。
		/// </summary>
		/// <remarks>
		/// 戦闘と練習のどちらからでも入ります。**戻るときに戦場を作り直さない**ので、
		/// どちらで遊んでいたかは `BattleWorld` 側にそのまま残ります。
		/// </remarks>
		Paused,
		/// <summary>
		/// 決着の直後。**戦場はまだ動いています**（爆発を見せるため）。
		/// </summary>
		ResultSettle,
		/// <summary>結果のメニュー。**戦場は止まっています**</summary>
		ResultMenu,
	};

	void ChangePhase(Phase next);

	void UpdateTitleAttract();
	void UpdateTitleMenu();
	void UpdateTitleFadeOut();
	void UpdateBattle();
	void UpdatePaused();
	void UpdateResultSettle();
	void UpdateResultMenu();

	/// <summary>
	/// ポーズを開きたい入力があったか（`Esc` / パッドの `Start`）。
	/// </summary>
	/// <remarks>
	/// **押した瞬間だけ拾います。** 押しっぱなしだと開いた瞬間に閉じます。
	/// </remarks>
	static bool IsPausePressed();

	/// <summary>
	/// メニューの項目を並べます（位置と色だけ。絵は呼ぶ側が渡す）。
	/// </summary>
	/// <remarks>右下の「決定」の案内もここで一緒に置きます（メニューのある画面にだけ出すため）。</remarks>
	void ApplyMenu(const std::string* textures, int count);

	/// <summary>
	/// 決着後の暗転を1フレーム進めて、幕に反映します。
	/// </summary>
	/// <returns>今フレームに幕を描くか（濃さが0なら描きません）</returns>
	bool ApplyResultVeil();

	/// <summary>
	/// コックピットの扉を1フレーム進めて、左右のスプライトに反映します。
	/// </summary>
	/// <returns>今フレームに扉を描くか（開き切っていれば描きません）</returns>
	bool ApplyBattleDoors();

	/// <summary>戦場を遊べる状態にして戦闘へ入ります。</summary>
	void StartBattle(BattleWorld::Mode mode);

	/// <summary>
	/// 暗転を始めます。明けたら `StartBattle` へ繋がります。
	/// </summary>
	/// <remarks>**どちらで遊ぶかはここで覚えます**（暗転のあいだ持ち越すため）。</remarks>
	void BeginTitleFadeOut(BattleWorld::Mode mode);

	/// <summary>やり直しのたびに種を進める。同じ配置の繰り返しを避けるため</summary>
	uint32_t NextWaveSeed() { return ++waveSeed_; }

	BattleWorld world_;
	SceneLayout layout_;

	Phase phase_ = Phase::TitleAttract;

	/// <summary>この画面に入ってからの経過フレーム</summary>
	int phaseFrame_ = 0;

	/// <summary>
	/// 決着してからの経過フレーム。暗転の濃さを決めます。
	/// </summary>
	/// <remarks>
	/// **`phaseFrame_` とは別に持ちます。** 暗転は `ResultSettle` で始まって
	/// `ResultMenu` へ跨いで続くので、画面が変わるたびに0へ戻る数え方では足りません。
	/// `ResultSettle` へ入るときだけ0に戻します（決着は必ずここを通ります）。
	/// </remarks>
	int resultVeilFrame_ = 0;

	/// <summary>このフレームに決着後の幕を描くか。濃さが0のあいだは描きません</summary>
	bool drawsResultVeil_ = false;

	/// <summary>このフレームに決定の案内を描くか。絵が無ければ描きません</summary>
	bool drawsDecideGuide_ = false;

	/// <summary>このフレームに扉を描くか。開き切ったら描きません</summary>
	bool drawsBattleDoors_ = false;

	SceneMenu menu_;

	/// <summary>
	/// タイトルの背景。空（スカイボックス）と、置いてあれば3Dの絵。
	/// </summary>
	TitleStage titleStage_;
	/// <summary>タイトルのロゴ／結果の見出しに使い回す1枚</summary>
	SceneSprite banner_;
	/// <summary>ポーズで戦場を覆う幕。メニューを読みやすくするため</summary>
	SceneSprite veil_;
	/// <summary>「なにか押してください」</summary>
	SceneSprite prompt_;
	/// <summary>右下の「決定」の案内。メニューのある3画面で共通</summary>
	SceneSprite decideGuide_;

	/// <summary>タイトルから戦闘へ移るときの暗転の幕</summary>
	SceneSprite transitionVeil_;

	/// <summary>
	/// コックピットの扉。**左右で1枚ずつ**（1枚を使い回すと片側にしか出ません）。
	/// </summary>
	std::array<SceneSprite, 2> battleDoors_;

	/// <summary>暗転が明けたら始める戦い方。決定した瞬間に覚えます</summary>
	BattleWorld::Mode pendingMode_ = BattleWorld::Mode::Battle;

	/// <summary>
	/// 戦闘に入ってからのフレーム数。扉の開き具合に使います。
	/// </summary>
	/// <remarks>
	/// `phaseFrame_` と別に持つのは、**ポーズから戻ったときに扉が閉じ直さない**ようにするためです
	/// （`phaseFrame_` は画面へ入り直すたびに0へ戻ります）。
	/// </remarks>
	int doorFrame_ = 0;
	/// <summary>メニューの項目。**1項目につき1枚**（1枚を使い回すと最後の位置に集まります）</summary>
	std::array<SceneSprite, 3> menuItems_;

	/// <summary>このフレームに描くメニューの項目数</summary>
	int menuItemCount_ = 0;

	/// <summary>タイトルでは戦場を描きません（初期化直後の絵が出てしまうため）</summary>
	bool drawsWorld_ = false;

	bool wantsQuit_ = false;

	uint32_t waveSeed_ = 20260826u;

	static constexpr const char* kLayoutPath = "resources/Scene/layout.json";

	/// <summary>
	/// ポーズ中のBGMの音量倍率。
	/// </summary>
	/// <remarks>
	/// **止めずに下げます。** 止めると、ポーズを開け閉めするたびに曲が頭へ戻ります。
	/// </remarks>
	static constexpr float kPausedBgmScale = 0.35f;
};
