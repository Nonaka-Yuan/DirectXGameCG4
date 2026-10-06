#include "DebugCamera.h"
#include "Input/Input.h"
#include "Base/WinApp.h"

using namespace MyMath;

namespace EwanEngine {

	// 初期アロケーション・パラメータ初期化
	void DebugCamera::Initialize() {
		pitch_ = 0.0f;
		yaw_ = 0.0f;
		roll_ = 0.0f;
		matRot_ = MakeIdentity4x4();
		translation_ = { 0.0f, 0.0f, -50.0f }; // 注視点から少し引いた位置に初期配置

		Update();

		// 初回の射影行列構築
		UpdateProjection();
	}

	// 毎フレームのデバイス入力解析とトランスフォーム更新
	void DebugCamera::Update() {
		// エンジンの更新対応：動的ウィンドウリサイズが発生した場合は、プロジェクション行列も即座にアスペクト比を追従
		if (WinApp::GetInstance()->IsSizeDirty()) {
			UpdateProjection();
		}

		Input* input = Input::GetInstance();
		DIMOUSESTATE mouseMove = input->GetMouseMove();

		// カメラ制御の各種感度パラメータ
		const float rotateSpeed = 0.005f;
		const float panSpeed = 0.1f;
		const float zoomSpeed = 0.3f;
		const float moveSpeed = 0.3f;

		const float keyRotateSpeed = 0.02f;

		// -----------------------------------------------------------------
		// ① マウス右ボタン(RMB)ドラッグによる視線回転（ピッチ・ヨー）
		// -----------------------------------------------------------------
		if (input->PushMouseButton(1)) {
			pitch_ += mouseMove.lY * rotateSpeed; // マウスYの移動でX軸（縦見上げ）回転
			yaw_ += mouseMove.lX * rotateSpeed; // マウスXの移動でY軸（横振り向き）回転
		}

		// -----------------------------------------------------------------
		// ② キーボード（矢印キー）による補完的なカメラ回転
		// -----------------------------------------------------------------
		// 1. 上下矢印キーで「X軸回転（ピッチ / 上下を見上げる・見下ろす）」
		if (input->PushKey(DIK_UP))   pitch_ -= keyRotateSpeed;
		if (input->PushKey(DIK_DOWN)) pitch_ += keyRotateSpeed;

		// 2. Shiftキーの入力有無に応じて、左右矢印キーの挙動をトグル切り替え
		if (input->PushKey(DIK_LSHIFT) || input->PushKey(DIK_RSHIFT)) {
			// [Shift + 左右矢印]: Z軸回転（ロール / 画面そのものを左右に傾ける）
			if (input->PushKey(DIK_LEFT))  roll_ -= keyRotateSpeed;
			if (input->PushKey(DIK_RIGHT)) roll_ += keyRotateSpeed;
		} else {
			// [通常の左右矢印]: Y軸回転（ヨー / 左右を水平に見回す）
			if (input->PushKey(DIK_LEFT))  yaw_ -= keyRotateSpeed;
			if (input->PushKey(DIK_RIGHT)) yaw_ += keyRotateSpeed;
		}

		// 回転角の蓄積による計算エラーを防止するため、オイラー角から毎フレーム純粋に回転行列を再構成
		matRot_ = Multiply(MakeRotateXMatrix(pitch_), Multiply(MakeRotateYMatrix(yaw_), MakeRotateZMatrix(roll_)));

		// -----------------------------------------------------------------
		// ③ 現在の回転行列に基づいた各ローカル軸方向ベクトルの算出
		// -----------------------------------------------------------------
		const Vector3 forward = Normalize(TransformNormal({ 0.0f, 0.0f, 1.0f }, matRot_));
		const Vector3 right = Normalize(TransformNormal({ 1.0f, 0.0f, 0.0f }, matRot_));
		const Vector3 up = Normalize(TransformNormal({ 0.0f, 1.0f, 0.0f }, matRot_));

		// -----------------------------------------------------------------
		// ④ マウスホイール（MMB）およびCtrl組み合わせによる並行移動・拡大縮小（Blender準拠）
		// -----------------------------------------------------------------
		if (input->PushMouseButton(2)) {
			bool ctrlPressed = input->PushKey(DIK_LCONTROL) || input->PushKey(DIK_RCONTROL);
			if (ctrlPressed) {
				// [Ctrl + MMB]: ズーム操作。マウスの縦移動に応じて視線方向(forward)へ前後進
				translation_ += forward * (mouseMove.lY * zoomSpeed);
			} else {
				// [MMBのみ]: パン操作。視線に対して水平・垂直な方向（right / up）へ並行移動
				translation_ += ((-mouseMove.lX * panSpeed) * right) + ((mouseMove.lY * panSpeed) * up);
			}
		}

		// ⑤ カメラのワールド行列を算出し、その逆行列をビュー行列として確定する
		Matrix4x4 matTrans = MakeTranslateMatrix(translation_);
		Matrix4x4 worldMatrix = Multiply(matRot_, matTrans);
		viewMatrix_ = Inverse(worldMatrix); // ワールド行列の逆変換によりビュー行列が完成
	}

	// ウィンドウサイズ更新に完全に同期させるプロジェクション行列構築処理
	void DebugCamera::UpdateProjection() {
		// WinAppから最新の画面解像度を安全に取得
		float width = static_cast<float>(WinApp::GetInstance()->GetPendingWidth() > 0 ? WinApp::GetInstance()->GetPendingWidth() : WinApp::kWindowWidth);
		float height = static_cast<float>(WinApp::GetInstance()->GetPendingHeight() > 0 ? WinApp::GetInstance()->GetPendingHeight() : WinApp::kWindowHeight);

		float aspectRatio = width / height;

		// 画角 0.45f(約25度)、Nearクリップ 0.1f、Farクリップ 1000.0f でパースペクティブ行列を構築
		projectionMatrix_ = MakePerspectiveFovMatrix(0.45f, aspectRatio, 0.1f, 1000.0f);
	}

} // namespace EwanEngine