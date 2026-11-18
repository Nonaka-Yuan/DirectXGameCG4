#pragma once
#include <string>
#include <vector>

#include "ECS/IComponent.h"
#include "ECS/ISystem.h"
#include "Math/MyMath.h"

namespace EwanEngine {

	//=============================================================================
	// CharacterBody 部品
	//=============================================================================


	/// <summary>
	/// 歩く物（キャラ）の体。重力で落ち、床に立ち、壁で止まり、坂を上り、低い段差を越えます。同じエンティティの Collider の形を使います。
	/// </summary>
	/// <remarks>
	/// - **動かす側は速さを頼むだけ。** Transform を直接書かない（壁を抜ける）。
	///   その更新だけの移動（歩き・踏み込み）は `RequestMove`、残り続ける勢い（ジャンプ・ノックバック）は `runtime.velocity`。
	/// - `Collider` は別に要ります（カプセルをすすめる）。`enabled` が false でも床には立ちます（無敵の間に床を抜けないように）。
	/// - 親の付いた物には使えません。
	/// </remarks>
	class CharacterBodyComponent : public IComponent {
	public:
		/// <summary>重力（m/秒²）。0 なら落ちない</summary>
		float gravity = 30.0f;
		/// <summary>落ちる速さの上限（m/秒）</summary>
		float maxFallSpeed = 40.0f;
		/// <summary>横の勢いが1秒に失う割合。ノックバックの止まりやすさ</summary>
		float drag = 6.0f;
		/// <summary>立てる坂の角度（度）。これより急なら壁として扱う</summary>
		float maxSlopeDegrees = 45.0f;
		/// <summary>歩いて越えられる段差の高さ（m）</summary>
		float stepHeight = 0.3f;
		/// <summary>立っていた物がこの距離（m）までで下に続いていれば、離れずに付いていく（下り坂・下り段差で跳ねない）</summary>
		float snapDistance = 0.2f;

		struct Runtime {
			/// <summary>残り続ける勢い（m/秒）。保存しない</summary>
			MyMath::Vector3 velocity = { 0.0f, 0.0f, 0.0f };
			/// <summary>この更新だけの移動（m/秒）。CharacterBody システムが使って 0 に戻す</summary>
			MyMath::Vector3 move = { 0.0f, 0.0f, 0.0f };
			bool grounded = false;
			MyMath::Vector3 groundNormal = { 0.0f, 1.0f, 0.0f };
			/// <summary>システムが回っていないと頼みがたまり続けるので、気づけるように数える</summary>
			int pendingRequests = 0;
			bool reported = false;
		} runtime;

		/// <summary>この更新だけ `velocity`（m/秒）で動く。何回呼んでも足される</summary>
		void RequestMove(const MyMath::Vector3& velocity);

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
		/// <summary>値の欄（自動）に加えて、床にならない相手・足元のずれを知らせる</summary>
		void Inspect() override;

		/// <summary>作り方の間違いで「床を抜ける・壁を抜ける」ことになっていないか（Inspector と窓口の character.state が見せる）</summary>
		struct Diagnosis {
			bool noCollider = false;
			/// <summary>`hits` に名前で書いた相手のうち、押し離す（solid）が切れていて床・壁にならない物の名前</summary>
			std::vector<std::string> notSolid;
			/// <summary>当たる相手に solid な物が1つも無い（立てる床が無い）</summary>
			bool noSolidObstacle = false;
			/// <summary>形の下の端が Transform の位置より下にある量（m。0 なら足元＝位置）。モデルが床に沈んで見える</summary>
			float footBelowOrigin = 0.0f;
			/// <summary>足元を位置に合わせる center の Y（ローカル）</summary>
			float suggestedCenterY = 0.0f;
		};
		static Diagnosis Diagnose(World& world, const Entity& self);
	};

	//=============================================================================
	// CharacterBody システム
	//=============================================================================


	/// <summary>
	/// CharacterBody を動かします。**順番: 動かすもの（CommandMove・Behaviours）→ CharacterBody → Transform → Collision。**
	/// </summary>
	/// <remarks>
	/// 床と動かない壁はここで解き、キャラどうし・押せる箱は今までどおり Collision が押し離します。
	/// 計算は固定の回数で乱数も無いので、同じ入力なら同じ結果です。
	/// </remarks>
	class CharacterBodySystem : public ISystem {
	public:
		void Update(World& world) override;
	};
}
