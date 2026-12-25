#include "EffectPreview.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <numbers>

#include "EffectDrawer.h"
#include "EffectInstance.h"
#include "Base/GraphicsDevice.h"
#include "Graphics/GraphicsPipeline.h"
#include "Graphics/TextureCapture.h"

using MyMath::Matrix4x4;
using MyMath::Vector3;

namespace EwanEngine {

	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		/// <summary>EffectGrid.PS.hlsl の GridParams と同じ並び</summary>
		struct GridParams {
			Matrix4x4 inverseViewProjection;
			Matrix4x4 viewProjection;
			Vector3 cameraPosition;
			float showGrid;
			Vector3 background;
			float pad;
		};
		static_assert(sizeof(GridParams) == 160, "EffectGrid.PS.hlsl の GridParams と大きさが違います");

		/// <summary>色の絵を消す色。背景はグリッドの全画面で塗る</summary>
		constexpr std::array<float, 4> kClearColor = { 0.0f, 0.0f, 0.0f, 1.0f };
		constexpr float kDegToRad = std::numbers::pi_v<float> / 180.0f;
	}

	//=============================================================================
	// 作る・壊す
	//=============================================================================


	// ===== 作る =====
	EffectPreview::EffectPreview() = default;

	// ===== 壊す（描画先は RenderTexture が、GPU が使い終わってから捨てる） =====
	EffectPreview::~EffectPreview() = default;

	// ===== 大きさに合った描画先を用意する =====
	void EffectPreview::Ensure(int size) {
		if (size_ == size && color_) { return; }
		color_.Create(size, size, kSceneColorFormat, kClearColor);
		depth_.Create(size, size);
		display_.Create(size, size, kDisplayFormat, kClearColor);
		size_ = size;
	}

	//=============================================================================
	// 絵を渡す
	//=============================================================================


	// ===== 仕上げた絵を PNG に書く =====
	bool EffectPreview::Capture(const std::wstring& path, std::string& error) {
		if (!display_) { error = "the preview has not been drawn yet"; return false; }
		return SaveTextureToPng(display_.GetResource(), path, error);
	}

	//=============================================================================
	// 描画
	//=============================================================================


	// ===== エフェクトだけを自分の絵に描いて仕上げる =====
	void EffectPreview::Render(int size, const View& view, const std::vector<const EffectInstance*>& instances, const std::vector<bool>* hiddenNodes,
		bool grid, float background, EffectDrawer& drawer) {
		size = (std::clamp)(size, 64, 2048);
		Ensure(size);
		GraphicsDevice* dx = GraphicsDevice::GetInstance();
		ID3D12GraphicsCommandList* commandList = dx->GetCommandList();

		// --- カメラ: target のまわりを回る ---
		const Vector3 rotation = { view.pitchDegrees * kDegToRad, view.yawDegrees * kDegToRad, 0.0f };
		Matrix4x4 cameraWorld = MyMath::MakeAffineMatrix({ 1.0f, 1.0f, 1.0f }, rotation, { 0.0f, 0.0f, 0.0f });
		// 行ベクトルの流儀なので、回した行列の3行目が前。target から前の逆へ distance 下がった所に置き、4行目（位置）に書く
		const Vector3 forward = { cameraWorld.m[2][0], cameraWorld.m[2][1], cameraWorld.m[2][2] };
		const Vector3 position = view.target - forward * view.distance;
		cameraWorld.m[3][0] = position.x;
		cameraWorld.m[3][1] = position.y;
		cameraWorld.m[3][2] = position.z;
		const Matrix4x4 viewMatrix = MyMath::Inverse(cameraWorld);
		const Matrix4x4 projection = MyMath::MakePerspectiveFovMatrix(view.fovDegrees * kDegToRad, 1.0f, 0.05f, 500.0f);
		const EffectCamera camera = EffectCamera::FromMatrices(viewMatrix, projection);

		// --- HDR の絵と深さへ描く ---
		color_.BeginDraw(&depth_);

		// --- 背景と床（全画面の三角形1枚。床の深さも書く） ---
		GraphicsPipeline* pipelines = GraphicsPipeline::GetInstance();
		if (ID3D12RootSignature* rootSignature = pipelines->GetRootSignature("EffectGrid")) {
			GridParams p{};
			p.viewProjection = camera.viewProjection;
			p.inverseViewProjection = MyMath::Inverse(camera.viewProjection);
			p.cameraPosition = camera.position;
			p.showGrid = grid ? 1.0f : 0.0f;
			// 背景の明るさ（見た目どおりの 0〜1）を線形に
			const float b = std::pow((std::clamp)(background, 0.0f, 1.0f), 2.2f);
			p.background = { b, b, b * 1.05f };
			const auto upload = dx->AllocateUpload(sizeof(p));
			std::memcpy(upload.cpu, &p, sizeof(p));
			commandList->SetGraphicsRootSignature(rootSignature);
			commandList->SetPipelineState(pipelines->GetPipelineState("EffectGrid", BlendMode::kNone));
			commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
			commandList->SetGraphicsRootConstantBufferView(0, upload.gpu);
			commandList->DrawInstanced(3, 1, 0, 0);
		}

		// --- エフェクト ---
		lastDrawn_ = drawer.Draw(instances, camera, hiddenNodes);

		// --- 仕上げ: ゲームと同じ決まり（PostProcess の既定）で、画面の形式の絵へ ---
		color_.EndDraw();
		HdrSettings settings;
		settings.tonemap = HdrSettings::Tonemap::kAces;
		settings.encodeSrgb = true;
		settings.bloom = true;
		// パイプラインは a（不透明度）を書かない（RGB だけ）。BeginDraw が a = 1 の色で消すので、ImGui に出しても透けない
		display_.BeginDraw();
		post_.ResolveTo(settings, color_.GetSrv(), size, size, display_.GetRtv(), size, size);
		display_.EndDraw();
	}
}
