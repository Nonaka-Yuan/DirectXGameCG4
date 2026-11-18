#pragma once
#include <memory>
#include <vector>
#include <random>

#include <d3d12.h>
#include <wrl.h>

#include "Graphics/PerFrameBuffer.h"
#include "Graphics/FrameConstant.h"
#include "3D/Camera.h"
#include "Math/MyMath.h"
#include "Graphics/GraphicsPipeline.h"
#include "3D/ObjectColor.h"

namespace EwanEngine {

	/// <summary>
	/// 2Dおよび3Dビルボード対応のパーティクル管理・描画クラス。
	/// DirectX12のインスタンシング描画を利用し、大量のパーティクルを効率的に処理します。
	/// エミッターを用いた発生、加速度フィールドによる物理挙動の適用、寿命管理、イージングなどを一元管理します。
	/// </summary>
	class Particle2D {
	public:
		// --- GPU に送る形と粒のデータ ---
		struct VertexData {
			MyMath::Vector4 position;
			MyMath::Vector2 texcoord;
		};

		struct Material {
			MyMath::Vector4 color;
			MyMath::Matrix4x4 uvTransform;
		};

		struct TransformationMatrix {
			MyMath::Matrix4x4 WVP;
			MyMath::Vector4 color;
		};

		// 描画空間のモード
		enum class ParticleSpace {
			k2D,          // スクリーン空間
			k3D_Billboard // 3Dワールド空間 + ビルボード
		};

		enum class EasingType {
			Linear,
			EaseIn,
			EaseOut,
		};

		struct Particle {
			MyMath::Vector3 position = { 0.0f, 0.0f, 0.0f };
			MyMath::Vector3 velocity = { 0.0f, 0.0f, 0.0f };
			MyMath::Vector2 scale = { 1.0f, 1.0f };
			float rotation = 0.0f;
			float rotationSpeed = 0.0f;
			/// <summary>寿命と経過（どちらもフレーム数）</summary>
			int lifeFrames = 1;
			int ageFrames = 0;
			MyMath::Vector4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
			bool isActive = false;
			EasingType easingType = EasingType::EaseIn;
		};

		struct ParticleCS {
			MyMath::Vector3 translate;
			MyMath::Vector3 scale;
			float lifeTime;
			MyMath::Vector3 velocity;
			float currentTime;
			MyMath::Vector4 color;
		};

		struct PerView {
			MyMath::Matrix4x4 viewProjection;
			MyMath::Matrix4x4 billboardMatrix;
		};

		struct Emitter {
			MyMath::Vector3 position = { 0.0f, 0.0f, 0.0f };
			uint32_t count = 1; // 発生数
			int intervalFrames = 6; // 何フレームごとに出すか
			int frameCounter = 0;   // 前に出してからのフレーム数

			MyMath::Vector3 minVelocity = { -0.016f, -0.016f, -0.016f }; // 最小初速（1フレームあたり）
			MyMath::Vector3 maxVelocity = { 0.016f,  0.016f,  0.016f }; // 最大初速（1フレームあたり）

			MyMath::Vector2 minScale = { 1.0f, 1.0f };             // 最小サイズ
			MyMath::Vector2 maxScale = { 1.0f, 1.0f };             // 最大サイズ

			float minRotation = 0.0f;                              // 最小初期回転角（ラジアン）
			float maxRotation = 0.0f;                              // 最大初期回転角（ラジアン）

			float minRotationSpeed = 0.0f;                         // 最小回転速度（1フレームあたり）
			float maxRotationSpeed = 0.0f;                         // 最大回転速度（1フレームあたり）

			int minLifeFrames = 60;                                // 最小寿命（フレーム）
			int maxLifeFrames = 60;                                // 最大寿命（フレーム）

			MyMath::Vector4 minColor = { 1.0f, 1.0f, 1.0f, 1.0f }; // 最小色（ランダム範囲）
			MyMath::Vector4 maxColor = { 1.0f, 1.0f, 1.0f, 1.0f }; // 最大色（ランダム範囲）

			EasingType easingType = EasingType::EaseIn;
		};

		struct AccelerationField {
			MyMath::Vector3 acceleration; // 加速度
			MyMath::AABB area; // 効果範囲（AABB）
		};

		// --- 作る・更新・描画 ---
		/// <summary>
		/// パーティクルインスタンスを生成します。
		/// </summary>
		/// <param name="textureHandle">描画に使用するテクスチャのハンドル</param>
		/// <returns>生成されたParticle2Dのユニークポインタ</returns>
		static std::unique_ptr<Particle2D> Create(uint32_t textureHandle);

		/// <summary>
		/// パーティクルシステムの初期化を行います。
		/// </summary>
		/// <param name="textureHandle">描画に使用するテクスチャのハンドル</param>
		void Initialize(uint32_t textureHandle);

		/// <summary>
		/// 発生中の全パーティクルの状態（位置、寿命、回転、アルファ値のイージングなど）を更新します。
		/// </summary>
		void Update();

		/// <summary>
		/// パーティクルのインスタンシング描画を行います。
		/// </summary>
		/// <param name="camera">描画に使用するカメラ情報</param>
		void Draw(const Camera& camera);

		// --- 粒を出す・消す ---
		/// <summary>
		/// 詳細なパラメータを指定してパーティクルを単発発生させます。
		/// </summary>
		/// <param name="position">発生位置</param>
		/// <param name="velocity">初速度（1フレームあたり）</param>
		/// <param name="scale">スケール</param>
		/// <param name="rotation">初期回転角（ラジアン）</param>
		/// <param name="rotationSpeed">回転速度</param>
		/// <param name="lifeFrames">寿命（フレーム数）</param>
		/// <param name="color">パーティクルの色</param>
		/// <param name="easingType">寿命に応じたアルファ値のイージングタイプ</param>
		void EmitParticle(const MyMath::Vector3& position, const MyMath::Vector3& velocity, const MyMath::Vector2& scale, float rotation, float rotationSpeed, int lifeFrames, const MyMath::Vector4& color, EasingType easingType = EasingType::EaseIn);

		/// <summary>
		/// 2D空間向けにパーティクルを単発発生させます。
		/// </summary>
		/// <param name="position">発生位置(2D)</param>
		/// <param name="velocity">初速度(2D)</param>
		/// <param name="scale">スケール(2D)</param>
		/// <param name="lifeFrames">寿命（フレーム数）</param>
		/// <param name="color">パーティクルの色</param>
		void Emit2D(const MyMath::Vector2& position, const MyMath::Vector2& velocity, const MyMath::Vector2& scale, int lifeFrames, const MyMath::Vector4& color);

		/// <summary>
		/// 3D空間向けにパーティクルを単発発生させます。
		/// </summary>
		/// <param name="position">発生位置(3D)</param>
		/// <param name="velocity">初速度(3D)</param>
		/// <param name="scale">スケール(2D)</param>
		/// <param name="lifeFrames">寿命（フレーム数）</param>
		/// <param name="color">パーティクルの色</param>
		void Emit3D(const MyMath::Vector3& position, const MyMath::Vector3& velocity, const MyMath::Vector2& scale, int lifeFrames, const MyMath::Vector4& color);

		/// <summary>
		/// エミッターの設定に基づいて継続的にパーティクルを発生させます。
		/// </summary>
		/// <param name="emitter">パーティクル発生条件を定義したエミッター</param>
		void UpdateEmitter(Emitter& emitter);

		/// <summary>
		/// 発生中の全パーティクルを強制的に非アクティブ（消去）にします。
		/// </summary>
		void Clear();

		// --- 描き方 ---
		/// <summary>
		/// 描画空間モード（2Dまたは3Dビルボード）を設定します。
		/// </summary>
		/// <param name="mode">適用する描画空間のモード</param>
		void SetSpaceMode(ParticleSpace mode) { spaceMode_ = mode; }

		/// <summary>
		/// ブレンドモードを設定します。
		/// </summary>
		/// <param name="blendMode">適用するブレンドモード</param>
		void SetBlendMode(BlendMode blendMode) { blendMode_ = blendMode; }

		/// <summary>
		/// 現在設定されているブレンドモードを取得します。
		/// </summary>
		/// <returns>現在のブレンドモード</returns>
		BlendMode GetBlendMode() const { return blendMode_; }

		// --- 設定 ---
		/// <summary>
		/// パーティクル全体の色（マテリアルカラー）をObjectColor形式で設定します。
		/// </summary>
		/// <param name="objectColor">適用するオブジェクトカラー情報</param>
		void SetColor(const EwanEngine::ObjectColor& objectColor);

		/// <summary>
		/// パーティクル全体の色（マテリアルカラー）をVector4形式で設定します。
		/// </summary>
		/// <param name="color">適用するRGBAカラー</param>
		void SetColor(const MyMath::Vector4& color);

		/// <summary>
		/// 完全ランダムな色（アルファ値は1.0固定）を取得します。
		/// </summary>
		/// <returns>ランダムに生成されたRGBAカラー</returns>
		MyMath::Vector4 GetRandomColor() { return { distColor_(mt_), distColor_(mt_), distColor_(mt_), 1.0f }; }

		/// <summary>
		/// 指定した基準色から一定範囲内のランダムな色を取得します。
		/// </summary>
		/// <param name="center">基準となる色</param>
		/// <param name="range">変動幅（0.0 ~ 1.0のスケール）</param>
		/// <returns>範囲内でランダムにばらけさせたカラー</returns>
		MyMath::Vector4 GetRandomColorInRange(const MyMath::Vector4& center, float range);

		/// <summary>
		/// パーティクルに適用するテクスチャのハンドルを設定します。
		/// </summary>
		/// <param name="textureHandle">テクスチャハンドル</param>
		void SetTextureHandle(uint32_t textureHandle) { textureHandle_ = textureHandle; }

		/// <summary>
		/// パーティクルの最大発生可能数を変更します。
		/// インスタンシング用リソースも再生成されるため、初期化時などの呼び出しを推奨します。
		/// </summary>
		/// <param name="count">最大インスタンス数</param>
		void SetMaxInstanceCount(uint32_t count);

		/// <summary>
		/// 指定範囲（AABB）内にいるパーティクルに対して加速度（風や重力など）を適用します。
		/// </summary>
		/// <param name="field">加速度と影響範囲を定義した構造体</param>
		void ApplyAccelerationField(const AccelerationField& field);

		// --- デバッグの線 ---
		/// <summary>
		/// エミッターの発生位置をデバッグ用のライン（クロスヘア）で描画します。
		/// </summary>
		/// <param name="emitter">対象のエミッター</param>
		static void DrawDebugEmitter(const Emitter& emitter);

		/// <summary>
		/// 加速度フィールドの範囲と方向をデバッグ用のライン（ワイヤーフレーム）で描画します。
		/// </summary>
		/// <param name="field">対象の加速度フィールド</param>
		static void DrawDebugAccelerationField(const AccelerationField& field);

		// --- 作る・壊す ---
		Particle2D() = default;
		/// <summary>確保したインスタンシング用のSRV枠を返します（中身は instancing_ が壊れるときに返る）</summary>
		~Particle2D();
	private:

		// --- GPU の入れ物を作る ---
		void CreateVertexResource();
		void CreateIndexResource();
		void CreateMaterialResource();
		void CreateInstancingResource();
		void CreateInstancingSRV();

		// --- 更新と行列 ---
		void UpdateMaterialData();
		void UpdateInstancingData(const Camera& camera);

		float CalculateEasing(float t, EasingType type);

		MyMath::Matrix4x4 MakeWorldMatrix(const Particle& particle) const;
		MyMath::Matrix4x4 MakeWVP(const Particle& particle, const Camera& camera) const;

	private:
		ParticleSpace spaceMode_ = ParticleSpace::k3D_Billboard;
		static const uint32_t kDefaultMaxInstanceCount = 100;

		uint32_t textureHandle_ = 0;
		uint32_t maxInstanceCount_ = kDefaultMaxInstanceCount;
		uint32_t activeInstanceCount_ = 0;

		std::unique_ptr<ObjectColor> objectColor_;

		uint32_t vertexCount_ = 4;
		uint32_t indexCount_ = 6;

		std::vector<Particle> particles_;

		// 頂点
		Microsoft::WRL::ComPtr<ID3D12Resource> vertexResource_;
		D3D12_VERTEX_BUFFER_VIEW vertexBufferView_{};

		// インデックス
		Microsoft::WRL::ComPtr<ID3D12Resource> indexResource_;
		D3D12_INDEX_BUFFER_VIEW indexBufferView_{};

		// マテリアル
		FrameConstant<Material> materialConstant_;
		Material* materialData_ = nullptr;

		// インスタンシング用
		/// <summary>インスタンスの配列。毎フレーム書き直すのでフレームごとに複製を持つ</summary>
		PerFrameBuffer instancing_;
		TransformationMatrix* instancingData_ = nullptr;


		BlendMode blendMode_ = BlendMode::kNormal;

		// 乱数生成器の準備
		std::mt19937 mt_{ std::random_device{}() };
		std::uniform_real_distribution<float> distColor_{ 0.0f, 1.0f };
	};

}