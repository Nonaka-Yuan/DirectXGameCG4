#pragma once
#include "ISystem.h"
#include "3D/DirectionalLight.h"
#include <memory>

/// エンジンが最初から持っているシステム。JSON での名前は `RegisterBuiltinEcs` を見てください。
///
/// **順番の目安:** 入力（PlayerInput → InputCommand）→ 動かす（CommandMove）→ 行列を作る（Transform）
/// → カメラ（Camera）→ 描く（Render）。入力の3つは Input/InputSystems.h。
/// Transform より前に動かさないと、動いた結果が1フレーム遅れて画面に出ます。

namespace EwanEngine {

	/// <summary>
	/// Transform から行列を作って GPU に送ります。**親を先に計算する**ので、子は親に付いていきます。
	/// </summary>
	class TransformSystem : public ISystem {
	public:
		void Update(World& world) override;
	};

	/// <summary>active なカメラの行列を Transform から作ります。Transform の後に回してください</summary>
	class CameraSystem : public ISystem {
	public:
		void Update(World& world) override;
	};

	/// <summary>
	/// MeshRenderer を描きます。モデルの読み込み（名前が変わったときの読み直し）は Update でやります。
	/// </summary>
	/// <remarks>
	/// 光は最初の DirectionalLight を使い、無ければ自分で持っている既定の光を当てます。
	/// エンジンの `Model::SetDefaultDirectionalLight`（全モデル共通の光）は使いません。
	/// コンポーネントが消えたときに、消えた光を指したまま残るのを避けるためです。
	/// </remarks>
	class RenderSystem : public ISystem {
	public:
		void Update(World& world) override;
		void Draw(World& world) override;

	private:
		std::unique_ptr<DirectionalLight> fallbackLight_;
	};
}
