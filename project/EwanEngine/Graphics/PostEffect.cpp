#include "PostEffect.h"

#include <array>

#include "Base/GraphicsDevice.h"
#include "Graphics/GraphicsPipeline.h"
#include "Debug/ImGuiManager.h"
#include "Debug/EditorPanels.h"

namespace EwanEngine {

	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		// ===== 効果からパイプラインを引く =====
		// 効果と、それを実装しているパイプラインの対応表。
		// 効果を足すときは PostEffectType・PixelShader・GraphicsPipeline とここの4箇所を触ります
		PipelineType ToPipelineType(PostEffectType type) {
			switch (type) {
			case PostEffectType::kGrayscale:
				return PipelineType::kGrayscale;

			case PostEffectType::kNone:
			default:
				return PipelineType::kCopyImage;
			}
		}
	}

	//=============================================================================
	// 描画
	//=============================================================================


	// ===== 1つだけの物 =====
	PostEffect* PostEffect::GetInstance() {
		static PostEffect instance;
		return &instance;
	}

	// ===== 選んである効果で描く =====
	void PostEffect::Draw(D3D12_GPU_DESCRIPTOR_HANDLE srcSRV) {
		Draw(effect_, srcSRV);
	}

	// ===== 効果を指定して全画面に描く =====
	void PostEffect::Draw(PostEffectType type, D3D12_GPU_DESCRIPTOR_HANDLE srcSRV) {
		ID3D12GraphicsCommandList* commandList = GraphicsDevice::GetInstance()->GetCommandList();
		GraphicsPipeline* pipeline = GraphicsPipeline::GetInstance();

		const PipelineType pipelineType = ToPipelineType(type);

		commandList->SetGraphicsRootSignature(pipeline->GetRootSignature(pipelineType));

		// 出力先を無条件に塗り潰すので、ブレンドはしない
		commandList->SetPipelineState(pipeline->GetPipelineState(pipelineType, BlendMode::kNone));

		// 頂点バッファもインデックスバッファもバインドしない。
		// 頂点は Fullscreen.VS.hlsl 側の定数配列から SV_VertexID で引くので、3頂点描くだけでよい
		commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		commandList->SetGraphicsRootDescriptorTable(0, srcSRV);
		commandList->DrawInstanced(3, 1, 0, 0);
	}

	//=============================================================================
	// エディタ（ImGui）
	//=============================================================================


	// ===== 効果を選ぶパネル =====
	void PostEffect::DrawImGui() {
#ifdef USE_IMGUI
		// 操作の言葉は日本語、パネルの名前は英語（docs/design/editor.md）
		static constexpr std::array<const char*, 2> kEffectNames = { "None (Copy)", "Grayscale" };

		if (!EditorPanels::Begin("PostEffect")) { return; }
		int current = static_cast<int>(effect_);
		if (ImGui::Combo("かける物", &current, kEffectNames.data(), static_cast<int>(kEffectNames.size()))) {
			effect_ = static_cast<PostEffectType>(current);
		}
		ImGui::End();
#endif
	}
}
