#pragma once
#include "IComponent.h"
#include "Entity.h"
#include "3D/Camera.h"
#include "3D/DirectionalLight.h"
#include "3D/Model.h"
#include "3D/ObjectColor.h"
#include "3D/WorldTransform.h"
#include "Math/MyMath.h"
#include <memory>
#include <string>

/// エンジンが最初から持っているコンポーネント。JSON での名前は `RegisterBuiltinEcs` を見てください。
///
/// どれも「保存する値」と「実行時だけの値（runtime）」に分けてあります。
/// runtime の方はシステムが初めて触ったときに作るので、JSON にもインスペクタにも出ません。

namespace EwanEngine {

	/// <summary>位置・回転・大きさと親子関係（参考記事の Transform＋シーングラフ）</summary>
	class TransformComponent : public IComponent {
	public:
		MyMath::Vector3 position = { 0.0f, 0.0f, 0.0f };
		/// <summary>ラジアン。JSON とインスペクタでは度で見せます</summary>
		MyMath::Vector3 rotation = { 0.0f, 0.0f, 0.0f };
		MyMath::Vector3 scale = { 1.0f, 1.0f, 1.0f };
		/// <summary>親のエンティティの名前。空なら親なし。番号ではなく名前なのは、JSON を手で書けるように</summary>
		std::string parent;

		struct Runtime {
			WorldTransform world;
			bool initialized = false;
			EntityId parentId = kInvalidEntity;
		} runtime;

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
		void Inspect() override;

		/// <summary>ワールド座標での位置（`TransformSystem` が回った後の値）</summary>
		MyMath::Vector3 GetWorldPosition() const;
	};

	/// <summary>モデルを描く。`model` は "engine:cube" でエンジンの素材、"Glaze" でゲームの resources/Glaze/</summary>
	class MeshRendererComponent : public IComponent {
	public:
		std::string model = "engine:cube";
		MyMath::Vector4 color = { 1.0f, 1.0f, 1.0f, 1.0f };

		struct Runtime {
			std::unique_ptr<Model> model;
			std::unique_ptr<ObjectColor> color;
			/// <summary>今読んであるもの。`model` と違えば読み直す</summary>
			std::string loadedName;
			MyMath::Vector4 sentColor = { -1.0f, -1.0f, -1.0f, -1.0f };
		} runtime;

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
		void Inspect() override;
	};

	/// <summary>カメラ。同じエンティティの Transform の位置と向きから見ます。`active` の最初の1つが使われます</summary>
	class CameraComponent : public IComponent {
	public:
		float fovDegrees = 45.0f;
		float nearZ = 0.1f;
		float farZ = 1000.0f;
		bool active = true;

		struct Runtime {
			std::unique_ptr<Camera> camera;
		} runtime;

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
		void Inspect() override;
	};

	/// <summary>平行光源。最初の1つがモデルに当たります。無ければ描画側の既定の光</summary>
	class DirectionalLightComponent : public IComponent {
	public:
		MyMath::Vector4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
		MyMath::Vector3 direction = { 0.3f, -1.0f, 0.5f };
		float intensity = 1.0f;

		struct Runtime {
			std::unique_ptr<DirectionalLight> light;
		} runtime;

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
		void Inspect() override;
	};
}
