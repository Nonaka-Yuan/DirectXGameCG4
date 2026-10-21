#pragma once
#ifdef _DEBUG
#include "EwanEngine.h"
#include <string>
#include <vector>

class Stage;

/// <summary>
/// ステージをゲームの中で編集する（Debug ビルドだけ）。F1 でゲームと切り替える。
/// </summary>
/// <remarks>
/// - 左クリック（ドラッグで連続）: 選んでいるものを置く
/// - 右クリック（ドラッグで連続）: 消す。敵の印の上なら敵を、それ以外はブロックを消す
/// - WASD・矢印キー / ホイールボタンでドラッグ: カメラを動かす。ホイール: 寄る・引く
/// カーソルの位置は ImGui から読む（エンジンの Input はマウスの移動量しか持っていないので）。
/// Debug ではゲームの絵は「Game」パネルの中に出ているので、`GetGameViewRect` でその枠の中の位置に直す。
/// カメラは真横（回転なし）を向いている前提で、画面の点を z = 0 の面に写す。
/// </remarks>
class StageEditor {
public:
	enum class Tool {
		kBlock,
		kEnemy,
		kPlayerStart,
	};

	/// <summary>キーでカメラを動かす（ゲームの更新と同じ 60Hz で呼ぶ）</summary>
	void Update(EwanEngine::Camera& camera);

	/// <summary>
	/// マウスで stage と camera を書き換え、パネルと画面に重ねる格子・印を描く。
	/// </summary>
	/// <remarks>
	/// マウスはここで読む。ImGui のクリックは描画1回につき1回しか立たないので、
	/// 1回の描画で 0 回・2 回と回る Update で読むと、取りこぼしたり二重に置いたりする
	/// </remarks>
	void DrawImGui(Stage& stage, EwanEngine::Camera& camera);

	/// <summary>敵の種類名の選択肢（敵の表にあるもの）</summary>
	void SetEnemyTypes(std::vector<std::string> types) { enemyTypes_ = std::move(types); }

	/// <summary>保存・読み込みに使うファイル</summary>
	const char* GetFilePath() const { return filePath_; }
	/// <summary>ゲーム側でステージを移ったら、保存先もそのステージにする</summary>
	void SetFilePath(const std::string& path);

private:
	/// <summary>画面の点（ピクセル）を、z = 0 の面のワールド座標に写す</summary>
	MyMath::Vector2 ScreenToWorld(const MyMath::Vector2& screen, const EwanEngine::Camera& camera) const;
	/// <summary>ワールド座標（z = 0）を画面の点（ピクセル）に写す</summary>
	MyMath::Vector2 WorldToScreen(const MyMath::Vector2& world, const EwanEngine::Camera& camera) const;

	/// <summary>カーソルの近くにある敵の番号。無ければ -1</summary>
	int FindEnemyNear(const Stage& stage, const MyMath::Vector2& world) const;

	/// <summary>カーソルの位置から、敵・開始位置を置く場所を決める（吸着がオンならマスの下端中央）</summary>
	MyMath::Vector2 PlacementPosition(const MyMath::Vector2& world) const;

	/// <summary>カーソルがゲームの絵の上にあるとき、クリックで置く・消す、ホイールで寄る・引く</summary>
	void HandleMouse(Stage& stage, EwanEngine::Camera& camera);

	void DrawOverlay(const Stage& stage, const EwanEngine::Camera& camera);
	void DrawPanel(Stage& stage);

	Tool tool_ = Tool::kBlock;
	/// <summary>置く敵の種類名。敵側のデータの名前と合わせる</summary>
	char enemyType_[64] = "walker";
	std::vector<std::string> enemyTypes_;
	/// <summary>敵・開始位置をマスに吸着させるか</summary>
	bool snapToTile_ = true;
	char filePath_[256] = "resources/stages/stage01.json";
	/// <summary>保存・読み込みの結果。パネルに出す</summary>
	std::string message_;

	/// <summary>大きさの入力欄。Apply を押すまで反映しない</summary>
	int editWidth_ = 0;
	int editHeight_ = 0;

	/// <summary>カーソルが今いるワールド座標と、画面の上にあるか（ImGui のウィンドウの上なら false）</summary>
	MyMath::Vector2 cursorWorld_ = { 0.0f, 0.0f };
	bool isCursorInWorld_ = false;

	/// <summary>カメラを動かす速さ（画面の高さに対する割合 / フレーム）。引いているほど速く動く</summary>
	float cameraSpeed_ = 0.02f;
	/// <summary>敵を右クリックで消すとき、印からこの距離までなら当たり</summary>
	float enemyPickRadius_ = 1.0f;
	bool showGrid_ = true;
};
#endif
