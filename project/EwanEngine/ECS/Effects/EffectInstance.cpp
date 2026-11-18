#include "EffectInstance.h"

#include <algorithm>
#include <cmath>
#include <numbers>

using MyMath::Matrix4x4;
using MyMath::Vector3;

namespace EwanEngine {

	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		constexpr float kFramesPerSecond = 60.0f;

		// ===== 点を行列で動かす =====
		/// <summary>点を行列で動かす（行ベクトルの流儀）</summary>
		Vector3 TransformPoint(const Vector3& v, const Matrix4x4& m) {
			return {
				v.x * m.m[0][0] + v.y * m.m[1][0] + v.z * m.m[2][0] + m.m[3][0],
				v.x * m.m[0][1] + v.y * m.m[1][1] + v.z * m.m[2][1] + m.m[3][1],
				v.x * m.m[0][2] + v.y * m.m[1][2] + v.z * m.m[2][2] + m.m[3][2],
			};
		}

		// ===== 長さ1に（長さが無ければ代わりの向き） =====
		Vector3 SafeNormalize(const Vector3& v, const Vector3& fallback) {
			const float length = MyMath::Length(v);
			return length > 1e-6f ? v / length : fallback;
		}

		// ===== 枠の向きを取り出す =====
		/// <summary>枠の向き（行列の行。伸びは落とす）</summary>
		void FrameAxes(const Matrix4x4& m, Vector3& x, Vector3& y, Vector3& z) {
			x = SafeNormalize({ m.m[0][0], m.m[0][1], m.m[0][2] }, { 1.0f, 0.0f, 0.0f });
			y = SafeNormalize({ m.m[1][0], m.m[1][1], m.m[1][2] }, { 0.0f, 1.0f, 0.0f });
			z = SafeNormalize({ m.m[2][0], m.m[2][1], m.m[2][2] }, { 0.0f, 0.0f, 1.0f });
		}

		// ===== 乱数の種を混ぜる =====
		/// <summary>種を混ぜる（出口の種・粒の種を、親と番号から作る）</summary>
		uint32_t Mix(uint32_t a, uint32_t b) {
			// boost の hash_combine と同じ形で混ぜ、xorshift と掛け算でビットをかき回す（近い番号でも違う種になる）
			uint32_t h = a ^ (b + 0x9E3779B9u + (a << 6) + (a >> 2));
			h ^= h >> 16; h *= 0x7FEB352Du; h ^= h >> 15; h *= 0x846CA68Bu; h ^= h >> 16;
			return h;
		}

		// 出る場所・向きの乱数の番号（値の番号 node*128 と重ならないよう大きく）
		constexpr uint32_t kSaltShape = 0x40000000u;
		constexpr uint32_t kSaltDirection = 0x40000010u;

		// ===== 球の面の上の向きを一様に選ぶ =====
		/// <summary>球の中（surface なら面）に一様に</summary>
		Vector3 RandomDirection(uint32_t seed, uint32_t salt) {
			// 高さ z と回りの角 phi をそれぞれ一様に選ぶと、球の面の上で一様になる（アルキメデスの定理）
			const float z = 1.0f - 2.0f * EffectRandom01(seed, salt);
			const float phi = 2.0f * std::numbers::pi_v<float> * EffectRandom01(seed, salt + 1);
			const float r = std::sqrt((std::max)(0.0f, 1.0f - z * z));
			return { r * std::cos(phi), z, r * std::sin(phi) };
		}

		// ===== 出る形の中の1点を選ぶ =====
		Vector3 ShapePoint(const EffectShape& shape, uint32_t seed) {
			Vector3 p = { 0.0f, 0.0f, 0.0f };
			switch (shape.type) {
			case EffectShape::Type::kSphere: {
				// 半径に立方根を掛けると、球の中で一様になる（外ほど体積が大きいため）
				const float u = shape.surface ? 1.0f : std::cbrt(EffectRandom01(seed, kSaltShape + 2));
				p = RandomDirection(seed, kSaltShape) * (shape.radius * u);
				break;
			}
			case EffectShape::Type::kCircle: {
				// 地面と平行な円（XZ）。半径に平方根を掛けると、円の中で一様になる
				const float angle = 2.0f * std::numbers::pi_v<float> * EffectRandom01(seed, kSaltShape);
				const float u = shape.surface ? 1.0f : std::sqrt(EffectRandom01(seed, kSaltShape + 1));
				p = { std::cos(angle) * shape.radius * u, 0.0f, std::sin(angle) * shape.radius * u };
				break;
			}
			case EffectShape::Type::kBox:
				p = {
					(EffectRandom01(seed, kSaltShape) - 0.5f) * shape.boxSize.x,
					(EffectRandom01(seed, kSaltShape + 1) - 0.5f) * shape.boxSize.y,
					(EffectRandom01(seed, kSaltShape + 2) - 0.5f) * shape.boxSize.z,
				};
				break;
			default:
				break;
			}
			return p;
		}

		// ===== 円すいの中の向きを選ぶ =====
		/// <summary>direction を軸に、開き spreadDegrees の円すいの中から一様に</summary>
		Vector3 ConeDirection(const Vector3& axis, float spreadDegrees, uint32_t seed) {
			if (spreadDegrees <= 0.0f) { return axis; }
			// cosθ を [cosMax, 1] で一様に選ぶと、球の面の一部（円すいの先）で一様になる。
			// 軸に直交する u・v を作り、軸の回りに phi だけ回した向きを組み立てる
			const float cosMax = std::cos(spreadDegrees * std::numbers::pi_v<float> / 180.0f);
			const float cosTheta = 1.0f - EffectRandom01(seed, kSaltDirection) * (1.0f - cosMax);
			const float sinTheta = std::sqrt((std::max)(0.0f, 1.0f - cosTheta * cosTheta));
			const float phi = 2.0f * std::numbers::pi_v<float> * EffectRandom01(seed, kSaltDirection + 1);
			const Vector3 helper = std::abs(axis.y) < 0.99f ? Vector3{ 0.0f, 1.0f, 0.0f } : Vector3{ 1.0f, 0.0f, 0.0f };
			const Vector3 u = MyMath::Normalize(MyMath::Cross(helper, axis));
			const Vector3 v = MyMath::Cross(axis, u);
			return u * (sinTheta * std::cos(phi)) + v * (sinTheta * std::sin(phi)) + axis * cosTheta;
		}
	}

	//=============================================================================
	// 作る
	//=============================================================================


	// ===== 根のノードの出口を作る =====
	EffectInstance::EffectInstance(std::shared_ptr<const EffectAsset> asset, uint32_t seed, const Matrix4x4& rootFrame)
		: asset_(std::move(asset)), seed_(seed) {
		for (uint32_t root : asset_->roots) { AddEmitter(root, -1, 0, Mix(seed_, root), rootFrame); }
	}

	// ===== 出口を1つ足す（空きがあれば使い回す） =====
	uint32_t EffectInstance::AddEmitter(uint32_t node, int parent, uint32_t parentGeneration, uint32_t seed, const Matrix4x4& frame) {
		uint32_t index;
		if (!freeEmitters_.empty()) {
			index = freeEmitters_.back();
			freeEmitters_.pop_back();
		} else {
			index = static_cast<uint32_t>(emitters_.size());
			emitters_.emplace_back();
		}
		Emitter& e = emitters_[index];
		e = Emitter{};
		e.node = node;
		e.parent = parent;
		e.parentGeneration = parentGeneration;
		e.seed = seed;
		e.frame = frame;
		e.active = true;
		return index;
	}

	//=============================================================================
	// やめる・終わったか
	//=============================================================================


	// ===== 新しく出すのをやめる =====
	void EffectInstance::Stop() { stopping_ = true; }

	// ===== 全部終わったか =====
	bool EffectInstance::IsFinished() const {
		if (aliveCount_ > 0 || time_ < gpuEndFrames_) { return false; }
		for (const Emitter& e : emitters_) {
			if (e.active && !e.done) { return false; }
		}
		return true;
	}

	//=============================================================================
	// 粒を出す・動かす
	//=============================================================================


	// ===== 粒の速さ（velocity の値）をワールドの向きで =====
	Vector3 EffectInstance::VelocityOf(const Particle& p, const EffectNode& node, float t) {
		const Vector3 v = node.velocity.Evaluate(t, p.seed);
		if (node.followAlways) { return v; }
		// エフェクトの向きで書いた値を、出た時の親の向きでワールドへ（エフェクトを回すと一緒に回る）
		return {
			v.x * p.axisX.x + v.y * p.axisY.x + v.z * p.axisZ.x,
			v.x * p.axisX.y + v.y * p.axisY.y + v.z * p.axisZ.y,
			v.x * p.axisX.z + v.y * p.axisY.z + v.z * p.axisZ.z,
		};
	}

	// ===== 粒のワールドの場所と速さを出す =====
	void EffectInstance::UpdateWorld(Particle& p) {
		const EffectNode& node = asset_->nodes[p.node];
		const Emitter& e = emitters_[p.emitter];
		const float t = p.LifeRatio();
		const Vector3 velocity = p.direction * node.speed.Evaluate(t, p.seed) + VelocityOf(p, node, t) + p.fall;
		if (node.followAlways) {
			p.worldPosition = TransformPoint(p.position, e.frame);
			p.worldVelocity = MyMath::TransformNormal(velocity, e.frame);
			FrameAxes(e.frame, p.axisX, p.axisY, p.axisZ);
		} else {
			p.worldPosition = p.position;
			p.worldVelocity = velocity;
		}
	}

	// ===== 粒を1つ出す =====
	void EffectInstance::Spawn(uint32_t emitterIndex, float overshootFrames) {
		Emitter& e = emitters_[emitterIndex];
		const EffectNode& node = asset_->nodes[e.node];

		// --- GPU の粒は頼みを書くだけ ---
		// GPU で動かすノードは頼みを書くだけ。同じ出口の同じ時刻の粒は1つにまとめる
		if (node.gpu) {
			gpuEndFrames_ = (std::max)(gpuEndFrames_, time_ + node.lifeFrames.MaxConstant());
			if (!gpuEmits_.empty()) {
				GpuEmit& last = gpuEmits_.back();
				if (last.seed == e.seed && last.node == e.node && last.overshootFrames == overshootFrames && last.firstSpawn + last.count == static_cast<uint32_t>(e.spawned)) {
					++last.count;
					++e.spawned;
					return;
				}
			}
			GpuEmit emit;
			emit.node = e.node;
			emit.seed = e.seed;
			emit.firstSpawn = static_cast<uint32_t>(e.spawned);
			emit.count = 1;
			emit.overshootFrames = overshootFrames;
			emit.frame = e.frame;
			gpuEmits_.push_back(emit);
			++e.spawned;
			return;
		}

		// --- 空きの場所を取る ---
		if (aliveCount_ >= kMaxParticles) { hitLimit_ = true; return; }

		uint32_t index;
		if (!freeParticles_.empty()) {
			index = freeParticles_.back();
			freeParticles_.pop_back();
		} else {
			index = static_cast<uint32_t>(particles_.size());
			particles_.emplace_back();
		}
		Particle& p = particles_[index];
		const uint32_t generation = p.generation + 1;
		p = Particle{};
		p.generation = generation;
		p.node = e.node;
		p.seed = Mix(e.seed, static_cast<uint32_t>(e.spawned));
		p.emitter = emitterIndex;
		p.alive = true;
		p.life = (std::max)(node.lifeFrames.Evaluate(0.0f, p.seed), 0.001f);

		// --- 出る場所と向き ---
		// 場所と向きは親の枠のローカルで決める
		const Vector3 local = node.shape.offset + ShapePoint(node.shape, p.seed);
		Vector3 direction = node.shape.radial
			? SafeNormalize(local - node.shape.offset, node.shape.direction)
			: node.shape.direction;
		direction = ConeDirection(direction, node.shape.spreadDegrees, p.seed);
		if (node.followAlways) {
			p.position = local;
			p.direction = direction;
		} else {
			// 親から離れて動くので、出た時にワールドへ写す（親が回っていれば向きも回る）
			p.position = TransformPoint(local, e.frame);
			p.direction = SafeNormalize(MyMath::TransformNormal(direction, e.frame), direction);
			FrameAxes(e.frame, p.axisX, p.axisY, p.axisZ);
		}
		p.order = static_cast<uint32_t>(e.spawned);

		++e.spawned;
		++e.alive;
		++aliveCount_;

		// --- 刻みの途中の分を進める ---
		// 刻みの途中で出た粒は、その分だけ進めておく（細かい間隔で出しても、同じ所に重ならない）
		if (overshootFrames > 0.0f) {
			p.age = overshootFrames;
			const float seconds = overshootFrames / kFramesPerSecond;
			const float t = p.LifeRatio();
			p.position += (p.direction * node.speed.Evaluate(t, p.seed) + VelocityOf(p, node, t)) * seconds;
		}
		UpdateWorld(p);

		// --- 子のノードの出口 ---
		// 子のノードは、この粒1つごとに出口を持つ
		for (uint32_t child : node.children) {
			Matrix4x4 frame = MyMath::MakeIdentity4x4();
			frame.m[3][0] = p.worldPosition.x;
			frame.m[3][1] = p.worldPosition.y;
			frame.m[3][2] = p.worldPosition.z;
			AddEmitter(child, static_cast<int>(index), p.generation, Mix(p.seed, child + 1), frame);
		}
	}

	// ===== 時間を進める（動かす・枠を写す・出す） =====
	void EffectInstance::Advance(float frames, const Matrix4x4& rootFrame) {
		frames = (std::max)(frames, 0.0f);
		const float seconds = frames / kFramesPerSecond;

		// --- 粒を動かす ---
		// 1. 粒を動かす（毎秒の値 × 秒。場所は自分の持ち方のまま）。寿命が来たら消す
		if (frames > 0.0f) {
			for (uint32_t i = 0; i < particles_.size(); ++i) {
				Particle& p = particles_[i];
				if (!p.alive) { continue; }
				p.age += frames;
				if (p.age >= p.life) {
					p.alive = false;
					--aliveCount_;
					--emitters_[p.emitter].alive;
					freeParticles_.push_back(i);
					continue;
				}
				const EffectNode& node = asset_->nodes[p.node];
				const float t = p.LifeRatio();
				p.fall += node.gravity * seconds;
				p.position += (p.direction * node.speed.Evaluate(t, p.seed) + VelocityOf(p, node, t) + p.fall) * seconds;
			}
		}

		// --- 親の枠を写す ---
		// 2. 親の枠を写してから、ワールドの場所を出す。ノードは親が先に並んでいるので、番号の順に回せば
		//    親の粒のワールドの場所が先に決まる（孫まで同じ更新で付いてくる）。親の粒が消えた出口は、もう出さない
		for (uint32_t nodeIndex = 0; nodeIndex < asset_->nodes.size(); ++nodeIndex) {
			for (Emitter& e : emitters_) {
				if (!e.active || e.node != nodeIndex) { continue; }
				if (e.parent < 0) {
					e.frame = rootFrame;
					continue;
				}
				const Particle& parent = particles_[e.parent];
				if (parent.alive && parent.generation == e.parentGeneration) {
					e.frame = MyMath::MakeIdentity4x4();
					e.frame.m[3][0] = parent.worldPosition.x;
					e.frame.m[3][1] = parent.worldPosition.y;
					e.frame.m[3][2] = parent.worldPosition.z;
				} else {
					e.done = true;
				}
			}
			for (Particle& p : particles_) {
				if (p.alive && p.node == nodeIndex) { UpdateWorld(p); }
			}
		}

		// --- 出す ---
		// 3. 出す。出す時刻（遅れ＋間隔×回数）が今の時刻までに来た分。
		//    出すと出口と粒の配列が伸びる（参照が外れる）ので、番号で引き直す
		for (uint32_t i = 0; i < emitters_.size(); ++i) {
			if (!emitters_[i].active) { continue; }
			if (stopping_) { emitters_[i].done = true; }
			if (!emitters_[i].done) {
				const EffectSpawn& spawn = asset_->nodes[emitters_[i].node].spawn;
				if (spawn.intervalFrames <= 0.0f) {
					if (emitters_[i].time >= spawn.delayFrames) {
						const float overshoot = emitters_[i].time - spawn.delayFrames;
						for (int n = 0; n < spawn.count; ++n) { Spawn(i, overshoot); }
						emitters_[i].done = true;
					}
				} else {
					// 回数で数える（上限で出せなかった粒があっても、回数が尽きれば終わる）
					const bool endless = spawn.count < 0;
					for (;;) {
						const int planned = emitters_[i].batches * spawn.perSpawn;
						if (!endless && planned >= spawn.count) { emitters_[i].done = true; break; }
						const float at = spawn.delayFrames + spawn.intervalFrames * static_cast<float>(emitters_[i].batches);
						if (at > emitters_[i].time) { break; }
						++emitters_[i].batches;
						const int n = endless ? spawn.perSpawn : (std::min)(spawn.perSpawn, spawn.count - planned);
						const float overshoot = emitters_[i].time - at;
						for (int k = 0; k < n; ++k) { Spawn(i, overshoot); }
					}
				}
			}
			Emitter& e = emitters_[i];
			e.time += frames;
			// 出し終わり、粒も残っていない出口は使い回す
			if (e.done && e.alive <= 0) {
				e.active = false;
				freeEmitters_.push_back(i);
			}
		}

		time_ += frames;
	}
}
