#pragma once
#include "Math/MyMath.h"

/// エディタの見え方の切り替え（Tab）。ImGui に依存しない状態だけ（描画・入力のシステムが読む）。
///
/// - **Game ビュー**: ゲームのカメラで見る。マウスとキーはゲームへ。いつもの遊ぶ画面。
/// - **Debug ビュー**: エディタの自由なカメラで見る。**ゲームへのキーとマウスは止める**（PlayerInput が読まない）。
///   クリックで選び、ギズモで動かす・回す・伸ばす。ゲームの更新はそのまま回る（Unity の Scene ビューで遊びながら直すのと同じ）。
/// 切り替えと操作は SceneEditor（Debug だけ）。窓口の editor.view / editor.camera / editor.pick からも触れる。

namespace EwanEngine::EditorView {

	enum class Mode { Game, Debug };

	/// <summary>エディタの自由なカメラ。向きは yaw（Y 軸回り）と pitch（X 軸回り）の度。ロールは無い</summary>
	struct FreeCamera {
		MyMath::Vector3 position = { 0.0f, 6.0f, -10.0f };
		float yawDegrees = 0.0f;
		float pitchDegrees = 28.0f;
		float fovDegrees = 45.0f;
		float nearZ = 0.1f;
		float farZ = 1000.0f;
		/// <summary>1フレームに進む距離（ホイールで変える）</summary>
		float speed = 0.15f;
		/// <summary>ゲームのカメラから一度写したか（初めて Debug ビューにしたとき、ゲームのカメラの所から始める）</summary>
		bool initialized = false;
	};

	Mode GetMode();
	void SetMode(Mode mode);
	inline bool IsDebug() { return GetMode() == Mode::Debug; }

	/// <summary>
	/// Debug ビューで、エディタがキーを使っているか（右ボタンを押して WASDQE で飛んでいる間）。この間は PlayerInput がキーを読まない。
	/// </summary>
	/// <remarks>SceneEditor が毎フレーム入れる。それ以外のときは、Debug ビューでもゲームがキーとパッドを読む（2026-11-09 にユーザーと決めた）</remarks>
	void SetEditorUsingKeys(bool using_);
	bool IsEditorUsingKeys();

	/// <summary>
	/// Input Map Editor が割り当てを「押して決める」のを待っている（決めた物を離すまでも）。この間は PlayerInput がキーもパッドも読まない。
	/// </summary>
	/// <remarks>Game / Debug ビューのどちらでも効く。窓口の input.press は別の道なので効く</remarks>
	void SetCapturingInput(bool capturing);
	bool IsCapturingInput();

	FreeCamera& GetCamera();

	/// <summary>自由なカメラのワールド行列（向き × 位置。行ベクトルの流儀）</summary>
	MyMath::Matrix4x4 CameraWorld();
	/// <summary>ビュー行列（ワールド行列の逆）</summary>
	MyMath::Matrix4x4 CameraView();
	/// <summary>カメラの前（ローカルの +Z）・右（+X）・上（+Y）</summary>
	MyMath::Vector3 CameraForward();
	MyMath::Vector3 CameraRight();
	MyMath::Vector3 CameraUp();

	/// <summary>ゲームのカメラのワールド行列から、位置と向きを写す（初めて Debug ビューにしたとき）</summary>
	void CopyFromWorld(const MyMath::Matrix4x4& world, float fovDegrees);

	/// <summary>
	/// 描画に使った「ビュー × 射影」と画面の縦横比を覚える（RenderSystem が毎回書く。クリックの光線とギズモが読む）
	/// </summary>
	void SetLastMatrices(const MyMath::Matrix4x4& view, const MyMath::Matrix4x4& projection);
	const MyMath::Matrix4x4& GetLastView();
	const MyMath::Matrix4x4& GetLastProjection();
	bool HasLastMatrices();

	/// <summary>
	/// 画面の上の点（0〜1。左上が (0,0)）から、ワールドへ飛ばす光線。最後に描いたカメラの行列から作る
	/// </summary>
	bool ScreenRay(float u, float v, MyMath::Vector3& origin, MyMath::Vector3& direction);
}
