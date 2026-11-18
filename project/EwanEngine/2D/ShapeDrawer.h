#pragma once
#include <cstdint>
#include <vector>

#include <d3d12.h>
#include <wrl.h>

#include "Graphics/PerFrameBuffer.h"
#include "Graphics/FrameConstant.h"
#include "Math/MyMath.h"

namespace EwanEngine {

	//=============================================================================
	// 四角形の4頂点
	//=============================================================================


	/// <summary>
	/// 画面座標で指定する四角形の4頂点。
	/// </summary>
	/// <remarks>
	/// 配列ではなく名前付きにしてあるのは、順序を取り違えて図形がねじれる事故を防ぐためです。
	/// 4点は好きな位置に置けるので、軸に並行でない平行四辺形も台形も描けます。
	/// </remarks>
	struct Quad {
		MyMath::Vector2 leftTop{};
		MyMath::Vector2 rightTop{};
		MyMath::Vector2 rightBottom{};
		MyMath::Vector2 leftBottom{};

		/// <summary>左上の座標とサイズから軸並行の矩形を作ります。</summary>
		static Quad FromRect(const MyMath::Vector2& leftTop, const MyMath::Vector2& size);

		/// <summary>
		/// 上辺を右へ skewX だけずらした平行四辺形を作ります。
		/// </summary>
		/// <param name="skewX">上辺の横方向のずれ。正で右に倒れる</param>
		/// <remarks>EXVS系のHUDによくある、斜めに傾いたゲージ用です。</remarks>
		static Quad FromSkewedRect(const MyMath::Vector2& leftTop, const MyMath::Vector2& size, float skewX);
	};

	//=============================================================================
	// 2D の四角形の描画器
	//=============================================================================


	/// <summary>
	/// 2Dの四角形を即時モードで描くデバッグ・HUD用の描画器。
	/// </summary>
	/// <remarks>
	/// Sprite と違い、呼ぶ側がオブジェクトを持ちません。1フレーム分を溜めてから
	/// まとめて描くので、必要な場所で DrawQuad / DrawGauge を呼ぶだけで済みます。
	///
	/// 使い方は PrimitiveDrawer と同じ流れです。
	///   Reset()        … フレームの先頭で積み荷を空にする
	///   DrawGauge(...) … Update でも Draw でも好きなだけ積む
	///   ExecuteDraw()  … スプライトの描画パスの中でまとめて描く
	///
    /// スプライト用のパイプラインをそのまま流用しているので、シェーダの追加は不要です。
	/// </remarks>
	class ShapeDrawer {
	public:
		/// <summary>textureHandle を省略したときに使われる、白1x1テクスチャを表す値。</summary>
		/// <remarks>0 は有効なテクスチャハンドルなので、番兵には使えません。</remarks>
		static constexpr uint32_t kWhiteTexture = UINT32_MAX;

		// --- 初期化・終了 ---
		static ShapeDrawer* GetInstance();

		void Initialize();
		void Finalize();

		// --- 積む・描く ---
		/// <summary>積んである図形を捨てます。フレームの先頭で呼んでください。</summary>
		void Reset();

		/// <summary>
		/// 四角形を1つ積みます。
		/// </summary>
		/// <param name="quad">4頂点（画面座標）</param>
		/// <param name="color">乗算色。テクスチャを省略した場合はこの色がそのまま出ます</param>
		/// <param name="textureHandle">省略すると白1x1</param>
		void DrawQuad(const Quad& quad, const MyMath::Vector4& color, uint32_t textureHandle = kWhiteTexture);

		/// <summary>
		/// ゲージを1つ積みます。背景を敷いてから、左辺から rate の割合だけ塗ります。
		/// </summary>
		/// <param name="quad">ゲージ全体の4頂点</param>
		/// <param name="rate">残量の割合（0〜1。範囲外は丸めます）</param>
		/// <param name="fillColor">中身の色</param>
		/// <param name="backColor">背景の色。アルファを0にすれば背景なしになります</param>
		/// <param name="textureHandle">省略すると白1x1</param>
		/// <remarks>
		/// 上辺と下辺をそれぞれ rate の位置で補間するので、傾いたゲージでも
		/// 切れ目が左辺と平行に保たれます。
		/// 右から減らしたい場合は、左右を入れ替えた Quad を渡してください。
		/// </remarks>
		void DrawGauge(const Quad& quad, float rate,
			const MyMath::Vector4& fillColor,
			const MyMath::Vector4& backColor = { 0.0f, 0.0f, 0.0f, 0.5f },
			uint32_t textureHandle = kWhiteTexture);

		/// <summary>積んである図形をまとめて描きます。スプライトの描画パス内で呼んでください。</summary>
		void ExecuteDraw();

	private:
		ShapeDrawer() = default;
		~ShapeDrawer() = default;
		ShapeDrawer(const ShapeDrawer&) = delete;
		ShapeDrawer& operator=(const ShapeDrawer&) = delete;

		// --- GPU に送る形 ---
		struct VertexData {
			MyMath::Vector4 position;
			MyMath::Vector2 texcoord;
		};

		/// <summary>スプライト用ピクセルシェーダの Material と同じ並びにすること</summary>
		struct MaterialData {
			MyMath::Vector4 color;
			MyMath::Matrix4x4 uvTransform;
		};

		struct TransformationMatrix {
			MyMath::Matrix4x4 WVP;
		};

		// --- 上限 ---
		/// <summary>
		/// 1フレームに積める四角形の上限。超えたぶんは黙って捨てられます。
		/// </summary>
		/// <remarks>
		/// HUDの数字を7セグメント（1文字あたり最大7枚）で描いているので、
		/// 桁数のぶんだけ枚数が要ります。敵の数だけHPの数字が並ぶ想定で余裕を持たせてあります。
		/// </remarks>
		static constexpr uint32_t kMaxQuads = 512;

		/// <summary>定数バッファビューは256バイト境界にしか置けない</summary>
		static constexpr uint32_t kMaterialStride = 256;

		// --- バッファと積んだ物 ---
		/// <summary>四角形の頂点。毎フレーム書き直すのでフレームごとに複製を持つ</summary>
		PerFrameBuffer vertices_;
		D3D12_VERTEX_BUFFER_VIEW vertexBufferView_{};

		Microsoft::WRL::ComPtr<ID3D12Resource> indexResource_;
		D3D12_INDEX_BUFFER_VIEW indexBufferView_{};

		/// <summary>四角形ごとの色。kMaterialStride 刻みで詰めてある</summary>
		PerFrameBuffer materials_;

		FrameConstant<TransformationMatrix> wvpConstant_;
		TransformationMatrix* mappedWvp_ = nullptr;

		/// <summary>積んだ四角形ごとのテクスチャ。描画時に切り替える</summary>
		std::vector<uint32_t> textureHandles_;

		uint32_t quadCount_ = 0;
		uint32_t whiteTextureHandle_ = 0;
		bool isInitialized_ = false;
	};
}
