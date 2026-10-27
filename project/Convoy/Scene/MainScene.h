#pragma once
#include "EwanEngine.h"
#include <memory>
#include <string>
#include "../Enemy/EnemyManager.h"
#include "../FollowCamera.h"
#include "../GameFonts.h"
#include "../ControlGuide.h"
#include "../HudNumber.h"
#include "../Player.h"
#include "../PlayerLevel.h"
#include "../Stage.h"
#include "../StageArrow.h"
#include "../StageEditor.h"

/// <summary>
/// ゲーム本編のシーン。ステージ・プレイヤー・敵・追従カメラを持つ。Debug では F1 でステージエディタに切り替わる。
/// </summary>
/// <remarks>
/// ステージに次のステージ（next）があれば、右端に着いたところで暗転して移る（ボス部屋への移動）。
/// やられたら少し止まってからゲームオーバー、ボスを倒したら少し待ってからクリアの結果（ResultScene）を上に重ねる。
/// </remarks>
class MainScene : public EwanEngine::IScene {
public:
	/// <summary>どこから始めるか（ゲームオーバーからのリトライで、やられたステージ・レベル・時間を持ち越す）</summary>
	struct Start {
		/// <summary>始めるステージ。空なら最初のステージ</summary>
		std::string stagePath;
		int level = 1;
		/// <summary>ここまでにかかった時間（フレーム）。クリアの時間はこれに足していく</summary>
		int playFrames = 0;
	};

	explicit MainScene(GameFonts& fonts, const Start& start = {}) : fonts_(fonts), start_(start) {}

	void Initialize() override;
	void Finalize() override;
	void Update() override;
	void Draw() override;
	void DrawImGui() override;

	const char* GetDebugName() const override { return "Main"; }

private:
	EwanEngine::Camera camera_;

	/// <summary>
	/// 平行光源。**3Dモデルを描くシーンには必ず1つ要ります。**
	/// </summary>
	/// <remarks>
	/// `Model::SetDefaultDirectionalLight` に渡しておかないと、モデルのシェーダが使う定数が空のまま描かれ、
	/// Debug では D3D12 のエラーで止まります。シーンを出るときに外します（消えた後に指したままにしない）。
	/// </remarks>
	std::unique_ptr<EwanEngine::DirectionalLight> directionalLight_;

	/// <summary>空。ステージのファイルが決める（無ければ夜の街）。ステージが変わって空も変わるときだけ作り直す</summary>
	std::unique_ptr<EwanEngine::Skybox> skybox_;
	std::string skyboxPath_;

	/// <summary>今の場面。暗転のあいだはゲームを止める</summary>
	enum class Phase {
		kPlaying,
		/// <summary>暗くしていく。暗くなりきったら pendingStage_ に移る</summary>
		kFadeOut,
		/// <summary>明るくしていく</summary>
		kFadeIn,
		/// <summary>ボスを倒した。少し待ってからクリアの結果を出す（そのあいだも動ける）</summary>
		kCleared,
		/// <summary>やられた。少し止まってからゲームオーバーの結果を出す</summary>
		kDefeated,
		/// <summary>結果を上に重ねた。もう何もしない（結果の画面が次のシーンへ切り替える）</summary>
		kResult,
	};

	/// <summary>結果の画面を上に重ねる</summary>
	void ShowResult(bool isClear);

	/// <summary>プレイヤーを開始位置に戻し、敵を置き場所から出し直す。snapCamera が false ならカメラは補間で戻る</summary>
	void RestartStage(bool snapCamera);

	/// <summary>path のステージを読んで、その開始位置から始める</summary>
	void ChangeStage(const std::string& path);

	/// <summary>暗転して path のステージへ移る</summary>
	void BeginStageTransition(const std::string& path);

	/// <summary>ゲームが動いているときの1フレーム</summary>
	void UpdatePlaying();

	/// <summary>体力ゲージ・パワー・操作の案内を並べる（四角は ShapeDrawer に積み、数字は levelNumber_、文字は Text に置く）</summary>
	void QueueHud();

	/// <summary>体力の右隣のパワー（レベル）表示（「パワー」と数字）</summary>
	void QueuePower();

	/// <summary>暗転の幕の濃さ（0〜1）</summary>
	float GetFadeAlpha() const;

	GameFonts& fonts_;
	Start start_;

	Stage stage_;
	/// <summary>次のステージがあるとき、右端の手前に出す「→」</summary>
	StageArrow stageArrow_;
	Player player_;
	EnemyManager enemies_;
	/// <summary>敵を倒すと上がるレベルと攻撃力。やられたとき（resetOnDeath が true のとき）と、最初のステージから始めるときに1へ戻る</summary>
	PlayerLevel level_;
	FollowCamera followCamera_;

	/// <summary>今いるステージのファイル</summary>
	std::string currentStagePath_;

	Phase phase_ = Phase::kPlaying;
	int phaseTimer_ = 0;
	/// <summary>暗転が終わったら移るステージ</summary>
	std::string pendingStage_;
	/// <summary>暗くする・明るくする長さ（フレーム）</summary>
	int fadeFrames_ = 30;
	/// <summary>ボスを倒してからクリアの結果を出すまで</summary>
	int clearWaitFrames_ = 180;
	/// <summary>やられてからゲームオーバーの結果を出すまで</summary>
	int defeatWaitFrames_ = 60;
	/// <summary>始めてからの時間（フレーム）。リトライでは持ち越す</summary>
	int playFrames_ = 0;

	/// <summary>レベルの数字（ThrustLimit の数字の絵）</summary>
	HudNumber levelNumber_;
	/// <summary>パワーの数字の左の「パワー」</summary>
	EwanEngine::Text powerLabel_;
	/// <summary>右上の操作の案内。キーボードかパッドかで表記が変わる</summary>
	ControlGuide controlGuide_;
	/// <summary>このフレームで HUD を描くか（エディタ中は描かない）</summary>
	bool showsHud_ = true;
	/// <summary>暗転の幕。数字より手前に出すので、ShapeDrawer ではなく Sprite で描く</summary>
	std::unique_ptr<EwanEngine::Sprite> fadeSprite_;
	uint32_t whiteTexture_ = 0;

#ifdef _DEBUG
	/// <summary>F1 で切り替える。編集中はプレイヤーを止めて、カメラはエディタが動かす</summary>
	StageEditor editor_;
	bool isEditing_ = false;
#endif
};
