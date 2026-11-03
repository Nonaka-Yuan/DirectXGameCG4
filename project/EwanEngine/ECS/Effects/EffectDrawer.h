#pragma once
#include "Math/MyMath.h"
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace EwanEngine {

	struct EffectAsset;
	class EffectInstance;
	class Model;

	/// <summary>エフェクトを描くカメラ（行ベクトルの流儀の「ビュー × 射影」と、カメラの右・上・場所）</summary>
	struct EffectCamera {
		MyMath::Matrix4x4 viewProjection = MyMath::MakeIdentity4x4();
		MyMath::Vector3 right = { 1.0f, 0.0f, 0.0f };
		MyMath::Vector3 up = { 0.0f, 1.0f, 0.0f };
		MyMath::Vector3 position = { 0.0f, 0.0f, 0.0f };

		/// <summary>ビュー行列と射影行列から作る</summary>
		static EffectCamera FromMatrices(const MyMath::Matrix4x4& view, const MyMath::Matrix4x4& projection);
	};

	/// <summary>
	/// 動いているエフェクト（EffectInstance）を読んで、描き方ごとにまとめて描く（MVC の View）。粒の値は書き換えない。
	/// </summary>
	/// <remarks>
	/// - Effects システム（ゲームの絵）とエフェクトエディタのプレビュー（自分の描画先）が、それぞれ1つ持つ。
	/// - **絵とモデル（GPU の物）は `Prepare` で読む**（Update の側。Draw では作らない）。モデルは GPU が使い終わってから捨てる。
	/// - 描く前に、描画先（HDR の絵と深さ）とビューポートを設定しておくこと。
	/// </remarks>
	class EffectDrawer {
	public:
		EffectDrawer();
		~EffectDrawer();
		EffectDrawer(const EffectDrawer&) = delete;
		EffectDrawer& operator=(const EffectDrawer&) = delete;

		/// <summary>このエフェクトが使う絵とモデルを読んでおく（無ければ1回だけ問題として報告）</summary>
		void Prepare(const EffectAsset& asset);

		/// <summary>
		/// 描く。描いた物の数（板・輪・モデルは1つずつ、帯は1本で1つ）を返す。
		/// hiddenNodes があれば、その番号のノードは描かない（エディタの目のアイコン）
		/// </summary>
		int Draw(const std::vector<const EffectInstance*>& instances, const EffectCamera& camera, const std::vector<bool>* hiddenNodes = nullptr);

	private:
		/// <summary>"engine:..." か、ゲームのフォルダからのパス。空・読めなければ白（やわらかい形で描く）</summary>
		uint32_t Texture(const std::string& name);
		/// <summary>MeshRenderer と同じ名前で。読めなければ nullptr（1回だけ報告）</summary>
		Model* LoadModel(const std::string& name);

		std::unordered_map<std::string, uint32_t> textures_;
		/// <summary>model の描き方で使う形（GPU の物）</summary>
		std::unordered_map<std::string, std::unique_ptr<Model>> models_;
		std::unordered_set<std::string> reported_;
		uint32_t whiteTexture_ = UINT32_MAX;
	};
}
