#pragma once
#include <string>
#include <vector>

#include "ECS/Entity.h"
#include "ECS/IComponent.h"
#include "Math/MyMath.h"
#include "Physics/ShapeContact.h"

namespace EwanEngine {

	//=============================================================================
	// 当たった相手
	//=============================================================================


	/// <summary>当たりの段階。C# の OnHitEnter / OnHitStay / OnHitExit に対応する</summary>
	enum class HitPhase : int32_t { Enter = 0, Stay = 1, Exit = 2 };

	/// <summary>当たった相手1つぶん（CollisionSystem が作る）</summary>
	struct ColliderHit {
		EntityId other = kInvalidEntity;
		HitPhase phase = HitPhase::Enter;
		/// <summary>**自分を相手から離す向き**（長さ1）。押し返し・のけぞりの向きに使える</summary>
		MyMath::Vector3 normal = { 0.0f, 1.0f, 0.0f };
		/// <summary>当たった位置（ワールド・だいたい）。火花を出す場所など、見た目に使う</summary>
		MyMath::Vector3 point = { 0.0f, 0.0f, 0.0f };
		/// <summary>めり込みの深さ（押し出す前の値）。触れているだけなら 0 付近</summary>
		float depth = 0.0f;
	};

	//=============================================================================
	// Collider 部品
	//=============================================================================


	/// <summary>
	/// 当たり判定の形。同じエンティティの Transform に付いていきます（位置・回転・大きさ）。
	/// </summary>
	/// <remarks>
	/// - `shape`: "sphere"（`radius`）/ "capsule"（`radius` と `height`。ローカルの Y 方向に立つ）/
	///   "aabb"（`size`。回転しない）/ "obb"（`size`。回転する）。`center` はローカルのずれ。
	/// - **何に当たるか**は自分の `hits` に相手の `layer` を書きます（"*" で全部）。
	///   当たりを知らされるのは、相手の層を `hits` に書いた側だけです（弾が敵を書けば、弾だけが知る）。
	/// - `solid` どうしは重ならないよう押し離します（どちらかが相手の層を `hits` に書いていれば）。
	///   `movable` が false の側は動かず、相手が全部引き受けます（壁）。親の付いたものは動かしません。
	/// - `sweep`（球だけ）: 前のフレームの位置からの線分で判定します。1フレームに半径より速く動く弾が、相手をすり抜けないように。
	/// - `enabled` が false の間は判定しません（無敵時間など）。
	/// </remarks>
	class ColliderComponent : public IComponent {
	public:
		enum class ShapeType { Sphere, Capsule, Aabb, Obb };

		ShapeType shape = ShapeType::Sphere;
		MyMath::Vector3 center = { 0.0f, 0.0f, 0.0f };
		float radius = 0.5f;
		/// <summary>カプセルの高さ（丸い端も含めた全体）。半径の2倍より小さければ球になる</summary>
		float height = 2.0f;
		/// <summary>箱の大きさ（全体。半分ではない）</summary>
		MyMath::Vector3 size = { 1.0f, 1.0f, 1.0f };
		std::string layer = "Default";
		std::vector<std::string> hits = { "*" };
		bool solid = false;
		bool movable = true;
		bool sweep = false;
		bool enabled = true;

		struct Runtime {
			/// <summary>このフレームの当たり（Enter / Stay / Exit）。次の判定で作り直す</summary>
			std::vector<ColliderHit> hits;
			/// <summary>今のワールドの形（判定のたびに作る。窓口・デバッグ表示用）</summary>
			Physics::Shape shape;
			bool hasShape = false;
			/// <summary>`sweep` のための、前の判定のときの球の中心</summary>
			MyMath::Vector3 previousCenter = { 0.0f, 0.0f, 0.0f };
			bool hasPrevious = false;
			/// <summary>読んだ JSON の `shape` が知らない名前だった（CollisionSystem が報告する）</summary>
			std::string unknownShape;
			/// <summary>値のおかしさを1回だけ報告するため</summary>
			bool reported = false;
		} runtime;

		// --- 当たる相手・形 ---
		/// <summary>`layer` の相手に当たるか（`hits` に書いてあるか、"*" があるか）</summary>
		bool Hits(const std::string& otherLayer) const;

		/// <summary>このワールド行列の Transform に付いているときの形を作る（行ベクトルの流儀）</summary>
		Physics::Shape BuildWorldShape(const MyMath::Matrix4x4& world) const;

		/// <summary>"Enemy, Wall" → {"Enemy", "Wall"}</summary>
		static std::vector<std::string> SplitLayers(const std::string& text);

		// --- 保存・読み込み・エディタ ---
		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
		void Inspect() override;
		/// <summary>エディタで付けたら押し離す形で始める（動かす部品があれば動かされる・CharacterBody があればカプセル）</summary>
		void OnAddedInEditor(const Entity& entity) override;

		// --- 名前 ---
		/// <summary>シーン（Inspector が見ている World）とプレハブの Collider に出てくるレイヤーの名前（並べ替え済み・重なり無し）</summary>
		static std::vector<std::string> KnownLayers();

		static const char* ToString(ShapeType type);
		/// <summary>知らない名前なら false（`out` は変えない）</summary>
		static bool FromString(const std::string& name, ShapeType& out);
	};
}
