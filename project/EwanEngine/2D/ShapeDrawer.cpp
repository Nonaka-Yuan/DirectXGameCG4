#include "ShapeDrawer.h"

#include <algorithm>

#include "Base/GraphicsDevice.h"
#include "Base/AssetPath.h"
#include "Graphics/GraphicsPipeline.h"
#include "Graphics/TextureManager.h"

using namespace MyMath;

namespace EwanEngine {

	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		// ===== 2つの点の間を割合で取る =====
		/// <summary>MyMath に Vector2 版の Lerp が無いのでここだけで用意する</summary>
		Vector2 Lerp2(const Vector2& a, const Vector2& b, float t) {
			return { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t };
		}
	}

	//=============================================================================
	// 四角形の形
	//=============================================================================


	// ===== 軸にそろった四角形 =====
	Quad Quad::FromRect(const Vector2& leftTop, const Vector2& size) {
		return Quad{
			{ leftTop.x,          leftTop.y },
			{ leftTop.x + size.x, leftTop.y },
			{ leftTop.x + size.x, leftTop.y + size.y },
			{ leftTop.x,          leftTop.y + size.y },
		};
	}

	// ===== 上辺をずらした平行四辺形 =====
	Quad Quad::FromSkewedRect(const Vector2& leftTop, const Vector2& size, float skewX) {
		return Quad{
			{ leftTop.x + skewX,          leftTop.y },
			{ leftTop.x + skewX + size.x, leftTop.y },
			{ leftTop.x + size.x,         leftTop.y + size.y },
			{ leftTop.x,                  leftTop.y + size.y },
		};
	}

	//=============================================================================
	// 初期化・終了
	//=============================================================================


	// ===== 1つだけの描画器 =====
	ShapeDrawer* ShapeDrawer::GetInstance() {
		static ShapeDrawer instance;
		return &instance;
	}

	// ===== バッファを作る =====
	void ShapeDrawer::Initialize() {
		if (isInitialized_) {
			return;
		}

		auto* graphicsDevice = GraphicsDevice::GetInstance();

		// --- 頂点バッファ。毎フレーム書き換えるので、フレームの数だけ複製を持つ（GPU が前のフレームの分を読んでいる間に上書きしない） ---
		vertices_.Create(sizeof(VertexData) * kMaxQuads * 4);
		vertexBufferView_.SizeInBytes = sizeof(VertexData) * kMaxQuads * 4;
		vertexBufferView_.StrideInBytes = sizeof(VertexData);

		// --- インデックスバッファ。並びは固定なので一度書いたら触らない ---
		indexResource_ = graphicsDevice->CreateBufferResource(sizeof(uint32_t) * kMaxQuads * 6);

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
		materials_.Create(kMaterialStride * kMaxQuads);

		// --- 2D用の射影行列 ---
		// 専用の定数バッファは持たない。CPU 側の値を、描くときにそのフレームのリングへ写す（FrameConstant）
		mappedWvp_ = wvpConstant_.Data();
		mappedWvp_->WVP = MakeIdentity4x4();

		// --- テクスチャを省いたときの白 ---
		whiteTextureHandle_ = TextureManager::GetInstance()->Load(EngineAsset("resources/white1x1.png"));

		textureHandles_.resize(kMaxQuads, whiteTextureHandle_);

		isInitialized_ = true;
	}

	// ===== バッファを手放す =====
	void ShapeDrawer::Finalize() {
		if (!isInitialized_) {
			return;
		}

		mappedWvp_ = nullptr;
		vertices_.Release();
		materials_.Release();
		indexResource_.Reset();

		textureHandles_.clear();
		quadCount_ = 0;
		isInitialized_ = false;
	}

	//=============================================================================
	// 積む
	//=============================================================================


	// ===== 積んだ四角形を捨てる =====
	void ShapeDrawer::Reset() {
		quadCount_ = 0;
	}

	// ===== 四角形を1つ積む =====
	void ShapeDrawer::DrawQuad(const Quad& quad, const Vector4& color, uint32_t textureHandle) {
		if (!isInitialized_ || quadCount_ >= kMaxQuads) {
			// 上限に達したら黙って捨てる。デバッグ表示のために落とすほどではない
			return;
		}

		// 今のフレームの複製に書く
		VertexData* vertices = vertices_.As<VertexData>() + quadCount_ * 4;
		vertices[0].position = { quad.leftTop.x,     quad.leftTop.y,     0.0f, 1.0f };
		vertices[0].texcoord = { 0.0f, 0.0f };
		vertices[1].position = { quad.rightTop.x,    quad.rightTop.y,    0.0f, 1.0f };
		vertices[1].texcoord = { 1.0f, 0.0f };
		vertices[2].position = { quad.rightBottom.x, quad.rightBottom.y, 0.0f, 1.0f };
		vertices[2].texcoord = { 1.0f, 1.0f };
		vertices[3].position = { quad.leftBottom.x,  quad.leftBottom.y,  0.0f, 1.0f };
		vertices[3].texcoord = { 0.0f, 1.0f };

		auto* material = reinterpret_cast<MaterialData*>(materials_.As<uint8_t>() + quadCount_ * kMaterialStride);
		material->color = color;
		material->uvTransform = MakeIdentity4x4();

		textureHandles_[quadCount_] = (textureHandle == kWhiteTexture) ? whiteTextureHandle_ : textureHandle;

		++quadCount_;
	}

	// ===== ゲージを1つ積む =====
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

	//=============================================================================
	// 描画
	//=============================================================================


	// ===== 積んだ四角形をまとめて描く =====
	void ShapeDrawer::ExecuteDraw() {
		if (!isInitialized_ || quadCount_ == 0) {
			return;
		}

		auto* graphicsDevice = GraphicsDevice::GetInstance();
		auto* commandList = graphicsDevice->GetCommandList();

		// --- 射影とパイプライン ---
		// 画面サイズは実行中に変わりうるので毎回作り直す
		mappedWvp_->WVP = MakeOrthographicMatrix(
			0.0f, 0.0f,
			static_cast<float>(graphicsDevice->GetWidth()),
			static_cast<float>(graphicsDevice->GetHeight()),
			0.0f, 1.0f);

		auto* pipeline = GraphicsPipeline::GetInstance();
		commandList->SetGraphicsRootSignature(pipeline->GetRootSignature(PipelineType::kSprite));
		commandList->SetPipelineState(pipeline->GetPipelineState(PipelineType::kSprite));
		commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

		vertexBufferView_.BufferLocation = vertices_.GpuAddress();
		commandList->IASetVertexBuffers(0, 1, &vertexBufferView_);
		commandList->IASetIndexBuffer(&indexBufferView_);
		commandList->SetGraphicsRootConstantBufferView(1, wvpConstant_.GpuAddress());

		// --- 四角形ごとに色とテクスチャを替えて描く ---
		D3D12_GPU_VIRTUAL_ADDRESS materialBase = materials_.GpuAddress();

		for (uint32_t i = 0; i < quadCount_; ++i) {
			commandList->SetGraphicsRootConstantBufferView(0, materialBase + i * kMaterialStride);
			commandList->SetGraphicsRootDescriptorTable(
				2, TextureManager::GetInstance()->GetSrvHandleGPU(textureHandles_[i]));
			commandList->DrawIndexedInstanced(6, 1, i * 6, 0, 0);
		}
	}
}
