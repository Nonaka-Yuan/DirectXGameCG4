#pragma once
#include <string>
#include <unordered_map>
#include <vector>

#include "IComponent.h"
#include "Entity.h"
#include "Math/MyMath.h"

/// カメラの動き（追う・回す・壁で寄る・揺れ・切り替えのブレンド・場所で切り替える）。docs/design/camera.md。
///
/// **保存してある Transform は書き換えない。** 結果は CameraComponent の runtime（見せる姿勢）にだけ書く。
/// 計算するのは Camera システム（Transform と Collision の後なので、相手が今回動いた後の場所を追える）。

namespace EwanEngine {

	class World;
	class CameraComponent;

	//=============================================================================
	// カメラの姿勢
	//=============================================================================


	/// <summary>カメラの姿勢（場所と、右・上・前の向き。長さ 1）</summary>
	struct CameraPose {
		MyMath::Vector3 position = { 0.0f, 0.0f, 0.0f };
		MyMath::Vector3 right = { 1.0f, 0.0f, 0.0f };
		MyMath::Vector3 up = { 0.0f, 1.0f, 0.0f };
		MyMath::Vector3 forward = { 0.0f, 0.0f, 1.0f };
		float fovDegrees = 45.0f;

		/// <summary>ワールド行列（行ベクトルの流儀。1行目が右、3行目が前）</summary>
		MyMath::Matrix4x4 World() const;
		/// <summary>ワールド行列から（伸び縮みは外す）</summary>
		static CameraPose FromWorld(const MyMath::Matrix4x4& world, float fovDegrees);
		/// <summary>前と上から右と上を作り直す（直交に）</summary>
		static CameraPose LookAlong(const MyMath::Vector3& position, const MyMath::Vector3& forward, float fovDegrees);
		/// <summary>a → b を t で混ぜる（場所・向き・視野角）</summary>
		static CameraPose Blend(const CameraPose& a, const CameraPose& b, float t);
	};

	//=============================================================================
	// CameraFollow 部品
	//=============================================================================


	/// <summary>
	/// 相手を追うカメラ（Camera のエンティティに付ける）。見る点（相手の `pivot`）から `distance` 離れ、水平 `yaw`・上下 `pitch` の向きに置く。
	/// </summary>
	/// <remarks>
	/// - 回すのは相手の InputCommand の `look`（2軸）。倒し切ると 1 秒に `yawSpeedDegrees` / `pitchSpeedDegrees`。上下は範囲で止まる。
	/// - 見る点は `followSeconds` の時定数で遅れて付いてくる（ゲームの時間。0 でぴったり）。
	/// - `avoidWalls`: 見る点からカメラへ光線を飛ばし、`wallLayers` の Collider に当たったら手前へ（すぐ）。離れたら `wallReturnSeconds` で戻る。
	/// - 止めている間も、追った位置で見せる（なめらかにせず、すぐ。yaw / pitch は保存してある値）。
	/// - 再生中に回した yaw / pitch は保存しない（runtime）。
	/// </remarks>
	class CameraFollowComponent : public IComponent {
	public:
		std::string target;
		MyMath::Vector3 pivot = { 0.0f, 1.4f, 0.0f };
		float distance = 5.0f;
		float minDistance = 0.6f;
		float yawDegrees = 0.0f;
		float pitchDegrees = 15.0f;
		float pitchMinDegrees = -30.0f;
		float pitchMaxDegrees = 70.0f;
		std::string look = "Look";
		float yawSpeedDegrees = 180.0f;
		float pitchSpeedDegrees = 120.0f;
		bool invertY = false;
		float followSeconds = 0.12f;
		bool avoidWalls = true;
		std::vector<std::string> wallLayers;
		float wallMargin = 0.25f;
		float wallReturnSeconds = 0.3f;
		bool startBehind = true;

		struct Runtime {
			/// <summary>再生を始めてから回したか（false なら次の刻みで始めの向きに置く）</summary>
			bool started = false;
			float yaw = 0.0f;
			float pitch = 15.0f;
			/// <summary>遅れて付いてくる見る点（ワールド）</summary>
			MyMath::Vector3 pivot = { 0.0f, 0.0f, 0.0f };
			/// <summary>今の距離（壁で寄った後）</summary>
			float distance = 5.0f;
			/// <summary>なりたい場所（壁で寄る前）と、壁に当たった所（線で見せる）</summary>
			MyMath::Vector3 wanted = { 0.0f, 0.0f, 0.0f };
			bool hitWall = false;
			MyMath::Vector3 wallPoint = { 0.0f, 0.0f, 0.0f };
			bool targetMissingReported = false;
		} runtime;

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
		void Inspect() override;
	};

	//=============================================================================
	// CameraZone 部品
	//=============================================================================


	/// <summary>
	/// 場所でカメラを切り替える箱。自分の Transform の箱（±0.5 × scale）に `target` の位置が入っている間、`camera` の priority をこの値にする。
	/// </summary>
	/// <remarks>出るときは `exitMargin` だけ広げて判定する（境目で行ったり来たりしない）。当たり判定は使わない</remarks>
	class CameraZoneComponent : public IComponent {
	public:
		std::string target;
		std::string camera;
		int priority = 10;
		float exitMargin = 0.5f;

		struct Runtime {
			bool inside = false;
		} runtime;

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
	};

	//=============================================================================
	// 計算（追従・CameraZone・使うカメラ・揺れ）
	//=============================================================================


	namespace CameraRig {
		// --- 追従・CameraZone・使うカメラ ---
		/// <summary>追うカメラのなりたい姿勢（dt はゲームの時間。simulating でなければ、すぐに置く）。相手がいなければ false</summary>
		bool EvaluateFollow(World& world, Entity& camera, CameraFollowComponent& follow, float fovDegrees, float dt, bool simulating, CameraPose& out);
		/// <summary>ゾーンを判定し、カメラの名前 → 上書きする priority（入っているゾーンのいちばん大きい物）</summary>
		std::unordered_map<std::string, int> ZonePriorities(World& world);
		/// <summary>使っているカメラ（Camera システムが決めた物。まだなら、最初の active）。無ければ nullptr</summary>
		const CameraComponent* Used(World& world, const Entity** entity = nullptr);

		// --- 揺れ ---
		/// <summary>揺らす（strength 0〜1 の目安。足して 1 で止める）。本当の時間で消える。使っているカメラに乗る</summary>
		void Shake(float strength, float seconds);
		/// <summary>今の揺れの強さ（0〜1）</summary>
		float ShakeAmount();
		/// <summary>揺れを本当の時間で進め、今の揺れのずれ（場所 m・回転 度）を返す。maxOffset / maxDegrees は強さ 1 のときの大きさ</summary>
		void AdvanceShake(float dt, float maxOffset, float maxDegrees, MyMath::Vector3& offset, MyMath::Vector3& degrees);
		/// <summary>揺れを消す（シーンを読み直したとき）</summary>
		void ClearShake();
	}
}
