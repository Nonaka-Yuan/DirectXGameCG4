#include "ShapeDrawer.h"
#include "Base/DirectXCommon.h"
#include "Base/AssetPath.h"
#include "Graphics/GraphicsPipeline.h"
#include "Graphics/TextureManager.h"
#include <algorithm>

using namespace MyMath;

namespace EwanEngine {
	namespace {
		/// <summary>MyMath に Vector2 版の Lerp が無いのでここだけで用意する</summary>
		Vector2 Lerp2(const Vector2& a, const Vector2& b, float t) {
			return { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t };
		}
	}

	Quad Quad::FromRect(const Vector2& leftTop, const Vector2& size) {
		return Quad{
			{ leftTop.x,          leftTop.y },
			{ leftTop.x + size.x, leftTop.y },
			{ leftTop.x + size.x, leftTop.y + size.y },
			{ leftTop.x,          leftTop.y + size.y },
		};
	}

	Quad Quad::FromSkewedRect(const Vector2& leftTop, const Vector2& size, float skewX) {
		return Quad{
			{ leftTop.x + skewX,          leftTop.y },
			{ leftTop.x + skewX + size.x, leftTop.y },
			{ leftTop.x + size.x,         leftTop.y + size.y },
			{ leftTop.x,                  leftTop.y + size.y },
		};
	}

	ShapeDrawer* ShapeDrawer::GetInstance() {
		static ShapeDrawer instance;
		return &instance;
	}

	void ShapeDrawer::Initialize() {
		if (isInitialized_) {
			return;
		}

		auto* dxCommon = DirectXCommon::GetInstance();

		// --- 頂点バッファ。毎フレーム書き換えるので常時マップしたままにする ---
		vertexResource_ = dxCommon->CreateBufferResource(sizeof(VertexData) * kMaxQuads * 4);
		vertexResource_->Map(0, nullptr, reinterpret_cast<void**>(&mappedVertices_));

		vertexBufferView_.BufferLocation = vertexResource_->GetGPUVirtualAddress();
		vertexBufferView_.SizeInBytes = sizeof(VertexData) * kMaxQuads * 4;
		vertexBufferView_.StrideInBytes = sizeof(VertexData);

		// --- インデックスバッファ。並びは固定なので一度書いたら触らない ---
		indexResource_ = dxCommon->CreateBufferResource(sizeof(uint32_t) * kMaxQuads * 6);

		indexBufferView_.BufferLocation = indexResource_->GetGPUVirtualAddress();
		indexBufferView_.SizeInBytes = sizeof(uint32_t) * kMaxQuads * 6;
		indexBufferView_.Format = DXGI_FORMAT_R32_UINT;

		uint32_t* mappedIndices = nullptr;
		indexResource_->Map(0, nullptr, reinterpret_cast<void**>(&mappedIndices));
		for (uint32_t i = 0; i < kMaxQuads; ++i) {
			uint32_t vertex = i * 4;
			uint32_t index = i * 6;
			// 左上→右上→右下 と 左上→右下→左下 の2枚
			mappedIndices[index + 0] = vertex + 0;
			mappedIndices[index + 1] = vertex + 1;
			mappedIndices[index + 2] = vertex + 2;
			mappedIndices[index + 3] = vertex + 0;
			mappedIndices[index + 4] = vertex + 2;
			mappedIndices[index + 5] = vertex + 3;
		}
		indexResource_->Unmap(0, nullptr);

		// --- 四角形ごとのマテリアル。CBVは256バイト境界にしか置けないので刻んで詰める ---
		materialResource_ = dxCommon->CreateBufferResource(kMaterialStride * kMaxQuads);
		materialResource_->Map(0, nullptr, reinterpret_cast<void**>(&mappedMaterials_));

		// --- 2D用の射影行列 ---
		wvpResource_ = dxCommon->CreateBufferResource(sizeof(TransformationMatrix));
		wvpResource_->Map(0, nullptr, reinterpret_cast<void**>(&mappedWvp_));
		mappedWvp_->WVP = MakeIdentity4x4();

		whiteTextureHandle_ = TextureManager::GetInstance()->Load(EngineAsset("resources/white1x1.png"));

		textureHandles_.resize(kMaxQuads, whiteTextureHandle_);

		isInitialized_ = true;
	}

	void ShapeDrawer::Finalize() {
		if (!isInitialized_) {
			return;
		}

		vertexResource_->Unmap(0, nullptr);
		materialResource_->Unmap(0, nullptr);
		wvpResource_->Unmap(0, nullptr);
		mappedVertices_ = nullptr;
		mappedMaterials_ = nullptr;
		mappedWvp_ = nullptr;

		vertexResource_.Reset();
		indexResource_.Reset();
		materialResource_.Reset();
		wvpResource_.Reset();

		textureHandles_.clear();
		quadCount_ = 0;
		isInitialized_ = false;
	}

	void ShapeDrawer::Reset() {
		quadCount_ = 0;
	}

	void ShapeDrawer::DrawQuad(const Quad& quad, const Vector4& color, uint32_t textureHandle) {
		if (!isInitialized_ || quadCount_ >= kMaxQuads) {
			// 上限に達したら黙って捨てる。デバッグ表示のために落とすほどではない
			return;
		}

		VertexData* vertices = mappedVertices_ + quadCount_ * 4;
		vertices[0].position = { quad.leftTop.x,     quad.leftTop.y,     0.0f, 1.0f };
		vertices[0].texcoord = { 0.0f, 0.0f };
		vertices[1].position = { quad.rightTop.x,    quad.rightTop.y,    0.0f, 1.0f };
		vertices[1].texcoord = { 1.0f, 0.0f };
		vertices[2].position = { quad.rightBottom.x, quad.rightBottom.y, 0.0f, 1.0f };
		vertices[2].texcoord = { 1.0f, 1.0f };
		vertices[3].position = { quad.leftBottom.x,  quad.leftBottom.y,  0.0f, 1.0f };
		vertices[3].texcoord = { 0.0f, 1.0f };

		auto* material = reinterpret_cast<MaterialData*>(mappedMaterials_ + quadCount_ * kMaterialStride);
		material->color = color;
		material->uvTransform = MakeIdentity4x4();

		textureHandles_[quadCount_] = (textureHandle == kWhiteTexture) ? whiteTextureHandle_ : textureHandle;

		++quadCount_;
	}

	void ShapeDrawer::DrawGauge(const Quad& quad, float rate,
		const Vector4& fillColor, const Vector4& backColor, uint32_t textureHandle) {

		if (backColor.w > 0.0f) {
			DrawQuad(quad, backColor, textureHandle);
		}

		rate = std::clamp(rate, 0.0f, 1.0f);
		if (rate <= 0.0f) {
			return;
		}

		// 上辺と下辺をそれぞれ rate の位置で補間する。
		// こうすると切れ目が左辺と平行になるので、傾いたゲージでも形が崩れない
		Quad fill;
		fill.leftTop = quad.leftTop;
		fill.leftBottom = quad.leftBottom;
		fill.rightTop = Lerp2(quad.leftTop, quad.rightTop, rate);
		fill.rightBottom = Lerp2(quad.leftBottom, quad.rightBottom, rate);

		DrawQuad(fill, fillColor, textureHandle);
	}

	void ShapeDrawer::ExecuteDraw() {
		if (!isInitialized_ || quadCount_ == 0) {
			return;
		}

		auto* dxCommon = DirectXCommon::GetInstance();
		auto* commandList = dxCommon->GetCommandList();

		// 画面サイズは実行中に変わりうるので毎回作り直す
		mappedWvp_->WVP = MakeOrthographicMatrix(
			0.0f, 0.0f,
			static_cast<float>(dxCommon->GetWidth()),
			static_cast<float>(dxCommon->GetHeight()),
			0.0f, 1.0f);

		auto* pipeline = GraphicsPipeline::GetInstance();
		commandList->SetGraphicsRootSignature(pipeline->GetRootSignature(PipelineType::kSprite));
		commandList->SetPipelineState(pipeline->GetPipelineState(PipelineType::kSprite));
		commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

		commandList->IASetVertexBuffers(0, 1, &vertexBufferView_);
		commandList->IASetIndexBuffer(&indexBufferView_);
		commandList->SetGraphicsRootConstantBufferView(1, wvpResource_->GetGPUVirtualAddress());

		D3D12_GPU_VIRTUAL_ADDRESS materialBase = materialResource_->GetGPUVirtualAddress();

		for (uint32_t i = 0; i < quadCount_; ++i) {
			commandList->SetGraphicsRootConstantBufferView(0, materialBase + i * kMaterialStride);
			commandList->SetGraphicsRootDescriptorTable(
				2, TextureManager::GetInstance()->GetSrvHandleGPU(textureHandles_[i]));
			commandList->DrawIndexedInstanced(6, 1, i * 6, 0, 0);
		}
	}
}
