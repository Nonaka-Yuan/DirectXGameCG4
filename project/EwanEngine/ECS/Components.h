#pragma once
#include "IComponent.h"
#include "Entity.h"
#include "Math/MyMath.h"
#include <string>

/// エンジンが最初から持っているコンポーネント。JSON での名前は `RegisterBuiltinEcs` を見てください。
///
/// **ここの部品は GPU の物を持ちません**（MVC の Model）。値と、CPU で計算した結果（runtime）だけです。
/// 描画に要るバッファやモデルの実体は、描画側（RenderSystem）が自分の持ち物として持ちます。
/// そのため、このヘッダは DX12 にも assimp にも依存しません。

namespace EwanEngine {

	/// <summary>位置・回転・大きさと親子関係（参考記事の Transform＋シーングラフ）</summary>
	/// <remarks>
	/// **回転はクォータニオンで持ちます**（ジンバルロックを避けるため）。JSON とインスペクタは度のオイラー角で見せます。
	/// オイラー角は X → Y → Z の順に回す決まりです（`MyMath::MakeQuaternionFromEuler`）。
	/// </remarks>
	class TransformComponent : public IComponent {
	public:
		MyMath::Vector3 position = { 0.0f, 0.0f, 0.0f };
		/// <summary>回転の正。直接書き換えてかまいません</summary>
		MyMath::Quaternion rotation = { 0.0f, 0.0f, 0.0f, 1.0f };
		MyMath::Vector3 scale = { 1.0f, 1.0f, 1.0f };
		/// <summary>親のエンティティの名前。空なら親なし。番号ではなく名前なのは、JSON を手で書けるように</summary>
		std::string parent;

		struct Runtime {
			/// <summary>ワールド行列（TransformSystem が計算する。親が先）</summary>
			MyMath::Matrix4x4 world = MyMath::MakeIdentity4x4();
			bool computed = false;
			EntityId parentId = kInvalidEntity;
		} runtime;

		/// <summary>
		/// 度のオイラー角。最後に度で設定した値が今の回転と同じなら、その値をそのまま返します
		/// （Unity と同じく、インスペクタで 180 と打ったら 180 のまま見えるように）
		/// </summary>
		MyMath::Vector3 GetEulerDegrees() const;
		void SetEulerDegrees(const MyMath::Vector3& degrees);

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
		void Inspect() override;

		/// <summary>ワールド座標での位置（`TransformSystem` が回った後の値）</summary>
		MyMath::Vector3 GetWorldPosition() const;

	private:
		MyMath::Vector3 eulerHintDegrees_ = { 0.0f, 0.0f, 0.0f };
	};

	/// <summary>
	/// モデルを描く。`model` は "engine:cube" でエンジンの素材、"Glaze" でゲームの resources/Glaze/
	/// </summary>
	/// <remarks>
	/// `blend` は "none" / "normal" / "add" / "subtract" / "multiply" / "screen"。
	/// 色の a が 1 未満か、blend が none / normal 以外なら半透明として奥から描かれます。
	/// </remarks>
	class MeshRendererComponent : public IComponent {
	public:
		std::string model = "engine:cube";
		MyMath::Vector4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
		std::string blend = "normal";

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
		void Inspect() override;
	};

	/// <summary>
	/// 同じエンティティの MeshRenderer のモデルに入っているアニメーションを流す。
	/// </summary>
	/// <remarks>
	/// アニメーションは**見た目だけ**の担当です（ゲームの挙動はアニメーションの長さを根拠にしない決まり）。
	/// なので再生は描画側（RenderSystem）がやります。ここに置くのは「どれを・どの速さで・繰り返すか」だけ。
	/// `clip` が空ならモデルの最初のクリップ。時間はロジックの更新1回ごとに1フレームぶん進みます。
	/// </remarks>
	class AnimationComponent : public IComponent {
	public:
		std::string clip;
		float speed = 1.0f;
		bool loop = true;

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
	};
	/// <summary>カメラ。同じエンティティの Transform の位置と向きから見ます。`active` の最初の1つが使われます</summary>
	class CameraComponent : public IComponent {
	public:
		float fovDegrees = 45.0f;
		float nearZ = 0.1f;
		float farZ = 1000.0f;
		bool active = true;

		struct Runtime {
			/// <summary>ビュー行列とカメラの位置（CameraSystem が計算する）。射影は画面の縦横比を知る描画側が作る</summary>
			MyMath::Matrix4x4 view = MyMath::MakeIdentity4x4();
			MyMath::Vector3 position = { 0.0f, 0.0f, 0.0f };
			bool valid = false;
		} runtime;

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
		void Inspect() override;
	};

	/// <summary>平行光源（太陽）。最初の1つがモデルに当たります。無ければ描画側の既定の光</summary>
	/// <remarks>
	/// `shadows` でレイトレの影（DXR 1.1 が使える GPU だけ。使えなければ影なし）。
	/// `shadowSoftness` は太陽の見かけの半径（度）。0 でくっきり、大きいほど縁がぼける（光線を4本に増やす）。
	/// Sky があれば、太陽の向きはこの `direction`（空の太陽も同じ所に出る）。
	/// </remarks>
	class DirectionalLightComponent : public IComponent {
	public:
		MyMath::Vector4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
		MyMath::Vector3 direction = { 0.3f, -1.0f, 0.5f };
		float intensity = 1.0f;
		bool shadows = true;
		float shadowSoftness = 0.0f;

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
		void Inspect() override;
	};
}
