#pragma once
#include <memory>
#include <utility>
#include <vector>

#include "EffectAsset.h"

namespace EwanEngine {

	/// <summary>
	/// 動いているエフェクト1つ（CPU で動かす）。**GPU を知らない。** 描くのは EffectSystem::Draw が粒を読んで。
	/// </summary>
	/// <remarks>
	/// - 時間はフレームで進める（`Advance(frames)`）。呼ぶ側がゲームの時間（スロー・ヒットストップ）を決める。
	/// - **乱数は種から作る**ので、同じ種・同じ進め方なら毎回同じ粒になる（プレビューとテストが毎回同じ絵）。
	/// - 出口（Emitter）は、根のノードは1つずつ、子のノードは親の粒1つごとに1つ。親の粒が消えると出すのをやめる。
	/// - 粒の場所は follow が "spawn" ならワールド、"always" なら親（の出口の枠）のローカルで持つ。
	/// </remarks>
	class EffectInstance {
	public:
		/// <summary>1つのエフェクトで同時に生きている粒の上限（超えた分は出さない）</summary>
		static constexpr size_t kMaxParticles = 4096;

		// --- 粒 ---
		struct Particle {
			uint32_t node = 0;
			uint32_t seed = 0;
			/// <summary>出した出口の番号（follow "always" の枠を引く）</summary>
			uint32_t emitter = 0;
			uint32_t generation = 0;
			/// <summary>経過と寿命（フレーム）</summary>
			float age = 0.0f;
			float life = 1.0f;
			/// <summary>場所と向き（follow "spawn" ならワールド、"always" なら親の枠のローカル）</summary>
			MyMath::Vector3 position = {};
			MyMath::Vector3 direction = { 0.0f, 1.0f, 0.0f };
			/// <summary>重力で付いた速度（m/秒）</summary>
			MyMath::Vector3 fall = {};
			/// <summary>ワールドの場所と速度（動かすたびに計算する。描画と子の枠が読む）</summary>
			MyMath::Vector3 worldPosition = {};
			MyMath::Vector3 worldVelocity = {};
			/// <summary>親の向き（ワールドの X・Y・Z の軸。長さ 1）。"spawn" なら出た時の親の向き、"always" なら今の親の向き。ring・model・ribbon が使う</summary>
			MyMath::Vector3 axisX = { 1.0f, 0.0f, 0.0f };
			MyMath::Vector3 axisY = { 0.0f, 1.0f, 0.0f };
			MyMath::Vector3 axisZ = { 0.0f, 0.0f, 1.0f };
			/// <summary>出口の中で出た順（ribbon が古い順につなぐ）</summary>
			uint32_t order = 0;
			bool alive = false;

			/// <summary>寿命の割合（0〜1）</summary>
			float LifeRatio() const { return life > 0.0f ? (std::min)(age / life, 1.0f) : 1.0f; }
		};

		/// <summary>
		/// その粒の velocity（毎秒）。エフェクトの向きで書いた値なので、follow "spawn" なら出た時の親の向き（axisX/Y/Z）で回してワールドへ。
		/// "always" は親のローカルのまま（UpdateWorld が枠で回す）。GPU の粒も同じ（frameRotation）
		/// </summary>
		static MyMath::Vector3 VelocityOf(const Particle& p, const EffectNode& node, float t);

		// --- 出口と GPU への頼み ---
		struct Emitter {
			uint32_t node = 0;
			/// <summary>親の粒の番号と世代。根なら -1</summary>
			int parent = -1;
			uint32_t parentGeneration = 0;
			uint32_t seed = 0;
			/// <summary>親の枠（ワールド行列）。親が生きている間は毎回写す</summary>
			MyMath::Matrix4x4 frame = MyMath::MakeIdentity4x4();
			/// <summary>出口ができてからのフレーム</summary>
			float time = 0.0f;
			int spawned = 0;
			int batches = 0;
			/// <summary>この出口から出て、まだ生きている粒の数（0 で出し終わっていれば枠を使い回す）</summary>
			int alive = 0;
			bool done = false;
			bool active = false;
		};

		/// <summary>GPU で動かすノードの「出して」の頼み。粒はこのクラスには無く、呼ぶ側（EffectDrawer）が受け取って GPU へ渡す</summary>
		struct GpuEmit {
			uint32_t node = 0;
			/// <summary>出口の種と、出口の中で何番目から（粒の種を CPU と同じ作り方で作る）</summary>
			uint32_t seed = 0;
			uint32_t firstSpawn = 0;
			uint32_t count = 0;
			float overshootFrames = 0.0f;
			MyMath::Matrix4x4 frame = MyMath::MakeIdentity4x4();
		};

		// --- 作る・進める ---
		EffectInstance(std::shared_ptr<const EffectAsset> asset, uint32_t seed, const MyMath::Matrix4x4& rootFrame);

		/// <summary>frames だけ進める。rootFrame はエンティティのワールド行列</summary>
		void Advance(float frames, const MyMath::Matrix4x4& rootFrame);

		// --- やめる・終わったか ---
		/// <summary>新しく出すのをやめる（出ている粒は寿命まで動く）</summary>
		void Stop();
		bool IsStopping() const { return stopping_; }
		/// <summary>全部の出口が出し終わり、生きている粒も無い</summary>
		bool IsFinished() const;

		// --- 読む ---
		const EffectAsset& Asset() const { return *asset_; }
		const std::shared_ptr<const EffectAsset>& AssetPtr() const { return asset_; }
		uint32_t Seed() const { return seed_; }
		/// <summary>始めてからのフレーム</summary>
		float Time() const { return time_; }
		size_t AliveCount() const { return aliveCount_; }
		/// <summary>上限で出せなかった粒があったか</summary>
		bool HitLimit() const { return hitLimit_; }

		// std::exchange は中身を取り出して、代わりに空を入れる（受け取ったら空に戻る）
		/// <summary>たまった GPU の頼みを受け取る（1回の Advance ごとに呼ぶ）</summary>
		std::vector<GpuEmit> TakeGpuEmits() { return std::exchange(gpuEmits_, {}); }

		/// <summary>粒（死んだ物も入っている。alive を見る）</summary>
		const std::vector<Particle>& Particles() const { return particles_; }

	private:
		// --- 内部の道具 ---
		uint32_t AddEmitter(uint32_t node, int parent, uint32_t parentGeneration, uint32_t seed, const MyMath::Matrix4x4& frame);
		void Spawn(uint32_t emitterIndex, float overshootFrames);
		void UpdateWorld(Particle& p);

		// --- 持っている物 ---
		std::shared_ptr<const EffectAsset> asset_;
		uint32_t seed_ = 0;
		float time_ = 0.0f;
		bool stopping_ = false;
		bool hitLimit_ = false;
		size_t aliveCount_ = 0;
		std::vector<Particle> particles_;
		std::vector<uint32_t> freeParticles_;
		std::vector<Emitter> emitters_;
		std::vector<uint32_t> freeEmitters_;
		std::vector<GpuEmit> gpuEmits_;
		/// <summary>GPU の粒が全部消える時刻（フレーム）。GPU から読まずに、寿命の長さで見積もる</summary>
		float gpuEndFrames_ = 0.0f;
	};
}
