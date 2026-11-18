#pragma once
#include <unordered_set>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "AnimationEvents.h"
#include "ISystem.h"
#include "CameraRig.h"
#include "World.h"
#include "Math/MyMath.h"

/// エンジンが最初から持っているシステム。JSON での名前は `RegisterBuiltinEcs` を見てください。
///
/// **順番の目安:** 入力（PlayerInput → InputCommand）→ 動かす（CommandMove、Behaviours、CharacterBody）→ 行列を作る（Transform）
/// → カメラ（Camera）→ 描く（Render）。入力の3つは Input/InputSystems.h。
/// Transform より前に動かさないと、動いた結果が1フレーム遅れて画面に出ます。
///
/// **MVC:** Transform と Camera は CPU で値を計算するだけ（GPU を知らない）。GPU の物を持ち、GPU へ送るのは Render だけ。

namespace EwanEngine {

	class Model;

	//=============================================================================
	// モデルを名前で読む
	//=============================================================================


	/// <summary>
	/// MeshRenderer と同じ名前でモデルを読む（"engine:cube" → エンジンの resources/cube/cube.obj、"Name" → ゲームの resources/Name/Name.glb か .obj）。
	/// 無ければ nullptr。エフェクトの model も同じ名前の決まりにするために外へ出してある
	/// </summary>
	std::unique_ptr<Model> LoadEcsModel(const std::string& name);

	/// <summary>
	/// モデルのファイルを書き換えた（Assets で上書きして取り込んだ）。その名前を使っている MeshRenderer は、次の更新で読み直す
	/// </summary>
	void InvalidateEcsModel(const std::string& name);

	//=============================================================================
	// Transform システム
	//=============================================================================


	/// <summary>
	/// Transform からワールド行列を作ります（CPU だけ）。**親を先に計算する**ので、子は親に付いていきます。
	/// </summary>
	class TransformSystem : public ISystem {
	public:
		void Update(World& world) override;
		/// <summary>行列を作るだけ（ゲームを進めない）。止めている間も回す（編集で動かした物の行列を作る）</summary>
		bool RunsWhileStopped() const override { return true; }
	};

	//=============================================================================
	// Camera システム
	//=============================================================================


	/// <summary>
	/// カメラの見せる姿勢を作ります（CPU だけ）。Transform と Collision の後に回してください（docs/design/camera.md）。
	/// </summary>
	/// <remarks>
	/// 順は固定: 各カメラのなりたい姿勢（Transform か CameraFollow）→ ゾーンで優先度を上書き → 使うカメラを決めてブレンド → 揺れ → ビュー行列。
	/// 止めている間も回す（追った位置を見せる。保存してある Transform は書き換えない）。
	/// </remarks>
	class CameraSystem : public ISystem {
	public:
		CameraSystem();
		void Update(World& world) override;
		bool RunsWhileStopped() const override { return true; }

		/// <summary>ブレンドの様子（窓口の camera.state）</summary>
		struct BlendState {
			EntityId used = kInvalidEntity;
			float elapsed = 0.0f;
			float duration = 0.0f;
		};
		static const BlendState& GetBlendState() { return blendState_; }

	private:
		/// <summary>ブレンドの起点（切り替わった瞬間の見せる姿勢）と、前の更新の見せる姿勢（揺れの前）</summary>
		CameraPose from_;
		CameraPose shown_;
		bool hasShown_ = false;
		std::string ease_ = "inOut";
		static inline BlendState blendState_;
	};

	//=============================================================================
	// Render システム
	//=============================================================================


	/// <summary>
	/// 描画（MVC の View）。MeshRenderer を集め、ソートキーで並べ替えてから描きます（参考記事 第5部の RenderQueue）。
	/// </summary>
	/// <remarks>
	/// - **GPU の物はここが持つ**: エンティティごとの「描画用の分身」（モデル・GPU の行列・色）、カメラ、光。
	///   部品（Model）には GPU の物を持たせない。
	/// - **Update**: 分身を作る・捨てる・モデルを読み直す（更新の頭＝GPU が止まっている所なので、捨ててよい）。
	///   部品の値は読むだけ。
	/// - **Draw**: 集める → 並べ替える → パイプラインが変わった所だけ設定し直して描く。行列や色を GPU へ送るのもここ。
	///   部品の値は書き換えない。
	/// </remarks>
	class RenderSystem : public ISystem {
	public:
		RenderSystem();
		~RenderSystem() override;

		// --- 更新・描画 ---
		void Update(World& world) override;
		void Draw(World& world) override;
		/// <summary>止めている間も描画の分身を作る（アニメーションと雲は、ゲームを進めている更新だけ進める）</summary>
		bool RunsWhileStopped() const override { return true; }

		// --- 前の描画の数（窓口・エディタ） ---
		/// <summary>前の描画で描いた数と、パイプラインを設定し直した回数（窓口の render.stats 用）</summary>
		int GetLastDrawn() const { return lastDrawn_; }
		int GetLastPipelineBinds() const { return lastPipelineChanges_; }
		/// <summary>前の描画で、視錐台の外だったので描かなかった数（Game ビューだけ。Debug ビューはいつも 0）</summary>
		int GetLastCulled() const { return lastCulled_; }

		int64_t GetLastTriangles() const { return lastTriangles_; }

		// --- 描画の分身を読む（エディタ・窓口） ---
		struct PickHit {
			EntityId entity = kInvalidEntity;
			/// <summary>光線の始まりからの距離（ワールド）</summary>
			float distance = 0.0f;
		};
		/// <summary>
		/// ワールドの光線が当たる、描いているモデルを近い順に（エディタのクリックで選ぶ）。
		/// </summary>
		/// <remarks>
		/// モデルの**三角形**に当てる（見た目どおり）。先にモデルを囲む箱で絞る。頂点は読んだときの形（バインドポーズ）なので、
		/// アニメーションで動いた形とはずれる。値は読むだけ（描画の分身を持つのがここなので、ここに置く）。
		/// </remarks>
		std::vector<PickHit> Pick(World& world, const MyMath::Vector3& origin, const MyMath::Vector3& direction);

		/// <summary>アニメーションの今の状態（窓口の animation.state）。モデルが無ければ false。読むだけで、ゲームの挙動の根拠にしない</summary>
		struct AnimationState {
			bool hasSkeleton = false;
			float time = 0.0f;
			float duration = 0.0f;
			bool fading = false;
			bool layerActive = false;
			float layerTime = 0.0f;
		};
		bool GetAnimationState(EntityId entity, AnimationState& out) const;

		/// <summary>描いているモデルを囲む箱（モデルのローカル）。モデルが無ければ false（エディタが選んだ物の枠を描く）</summary>
		bool GetLocalBounds(EntityId entity, MyMath::AABB& out);

	private:
		struct Proxy;
		struct GpuState;

		std::unordered_map<EntityId, std::unique_ptr<Proxy>> proxies_;
		/// <summary>Animation を進める（進めた後のイベントを鳴らす）</summary>
		void UpdateAnimations(World& world);
		/// <summary>骨に付けた物の行列を、進めた骨に合わせる</summary>
		void UpdateBoneAttachments(World& world);
		/// <summary>クリップごとのイベント（モデルの隣の 名前.anim.json）</summary>
		AnimationEventTable animationEvents_;
		std::unordered_set<std::string> animationReported_;
		std::unique_ptr<GpuState> gpu_;
		/// <summary>共有メッシュ → ソートキーに入れる番号（同じ形が続くように）</summary>
		std::unordered_map<const void*, uint32_t> meshIds_;
		int lastDrawn_ = -1;
		int lastPipelineChanges_ = -1;
		int lastCulled_ = 0;
		int64_t lastTriangles_ = 0;
	};
}
