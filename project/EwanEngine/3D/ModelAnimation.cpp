// Model のアニメーションの再生とレイヤー・関節の追加回転。Model.cpp から担当ごとに分けたもの（クラスは同じ）
#include <fstream>
#include <sstream>
#include <cassert>
#include <cmath>
#include <cstring>
#include <algorithm>
#include <numbers>
#include <unordered_map>

#include "Model.h"
#include "Base/FrameTimer.h"
#include "ModelResource.h"
#include "ModelInternal.h"
#include "Base/AssetPath.h"
#include "Graphics/TextureManager.h"
#include "Graphics/GraphicsPipeline.h"
#include "Graphics/ComputePipeline.h"
#include "WorldTransform.h"
#include "3D/Camera.h"
#include "DirectionalLight.h"
#include "PointLight.h"
#include "SpotLight.h"
#include "ObjectColor.h"
#include "PrimitiveDrawer.h"

using namespace MyMath;

namespace EwanEngine {

	//=============================================================================
	// 姿勢を調べる
	//=============================================================================


	// ===== 今の関節の姿勢を写す =====
	std::vector<QuaternionTransform> Model::CapturePose() const {
		std::vector<QuaternionTransform> pose;
		pose.reserve(skeleton_.joints.size());
		for (const Joint& joint : skeleton_.joints) { pose.push_back(joint.transform); }
		return pose;
	}

	// ===== 関節の名前を並べる =====
	std::vector<std::string> Model::GetJointNames() const {
		std::vector<std::string> names;
		if (!hasSkeleton_) { return names; }
		names.reserve(skeleton_.joints.size());
		for (const Joint& joint : skeleton_.joints) { names.push_back(joint.name); }
		return names;
	}

	//=============================================================================
	// 再生（体全体のクリップ）
	//=============================================================================


	// ===== 止めたまま、ある時刻の姿勢を見せる =====
	void Model::PreviewAnimation(const std::string& directoryPath, const std::string& filename, const std::string& clipName, float seconds) {
		const Animation* animation = Animatior::Acquire(directoryPath, filename, clipName);
		if (!animation) {
			return;
		}
		// 再生を始めたら頭から流れるように、再生位置は 0 にしておく
		animation_ = animation;
		currentClipKey_ = directoryPath + "/" + filename + "#" + clipName;
		animationTime_ = 0.0f;
		isAnimationFinished_ = false;
		hasAnimation_ = true;
		fadeDuration_ = 0.0f;
		fadeFrom_.clear();
		upperLayer_ = AnimationLayer{};
		if (hasSkeleton_) {
			ApplyAnimation(skeleton_, *animation, (std::clamp)(seconds, 0.0f, animation->duration));
			EwanEngine::Update(skeleton_);
		}
	}

	// ===== クリップを名前で流す（混ぜて切り替え） =====
	void Model::PlayAnimation(const std::string& directoryPath, const std::string& filename,
		const std::string& clipName, AnimationPlayback playback, float fadeSeconds) {

		// 状態を見て毎フレーム呼ばれる前提なので、同じものが要求されたら何もしない。
		// ここで弾かないと animationTime_ が毎フレーム0に戻り、先頭の姿勢で固まる
		std::string key = directoryPath + "/" + filename + "#" + clipName;
		if (hasAnimation_ && key == currentClipKey_ && playback == playback_) {
			return;
		}

		// キー列は全個体で同じなので、キャッシュ内の実体を参照するだけにする。
		// 体数ぶんパースもコピーもしない
		const Animation* animation = Animatior::Acquire(directoryPath, filename, clipName);
		if (!animation) {
			return; // クリップが無い。今流しているものをそのまま続ける
		}

		// 切り替えた瞬間の姿勢を覚えて、そこから混ぜる（前のクリップを流し続けないので、混ぜている途中でまた替えても姿勢が飛ばない）
		if (fadeSeconds > 0.0f && hasAnimation_ && hasSkeleton_) {
			fadeFrom_ = CapturePose();
			fadeElapsed_ = 0.0f;
			fadeDuration_ = fadeSeconds;
		} else {
			fadeDuration_ = 0.0f;
			fadeFrom_.clear();
		}

		animation_ = animation;
		currentClipKey_ = std::move(key);
		playback_ = playback;
		animationTime_ = 0.0f;
		isAnimationFinished_ = false;
		hasAnimation_ = true;
	}

	//=============================================================================
	// 上半身などのレイヤー
	//=============================================================================


	// ===== 部分木にクリップを重ねる =====
	void Model::PlayAnimationOnLayer(const std::string& directoryPath, const std::string& filename,
		const std::string& clipName, const std::string& rootJointName, AnimationPlayback playback, float fadeSeconds) {

		// 状態を見て毎フレーム呼ばれる前提。同じ要求なら何もしない
		std::string key = directoryPath + "/" + filename + "#" + clipName + "@" + rootJointName;
		if (upperLayer_.animation && !upperLayer_.stopping && key == upperLayer_.clipKey && playback == upperLayer_.playback) {
			return;
		}

		const Animation* animation = Animatior::Acquire(directoryPath, filename, clipName);
		if (!animation) {
			return; // クリップが無い。今重ねているものをそのまま続ける
		}

		upperLayer_.animation = animation;
		upperLayer_.clipKey = std::move(key);
		upperLayer_.rootJoint = rootJointName;
		upperLayer_.playback = playback;
		upperLayer_.time = 0.0f;
		upperLayer_.finished = false;
		upperLayer_.stopping = false;
		if (fadeSeconds > 0.0f && hasSkeleton_) {
			upperLayer_.fadeFrom = CapturePose();
			upperLayer_.fadeElapsed = 0.0f;
			upperLayer_.fadeDuration = fadeSeconds;
		} else {
			upperLayer_.fadeDuration = 0.0f;
			upperLayer_.fadeFrom.clear();
		}
	}

	// ===== 重ねたクリップを頭から流し直す =====
	void Model::RestartAnimationLayer(float fadeSeconds) {
		if (!upperLayer_.animation) {
			return;
		}
		upperLayer_.time = 0.0f;
		upperLayer_.finished = false;
		if (fadeSeconds > 0.0f && hasSkeleton_) {
			upperLayer_.fadeFrom = CapturePose();
			upperLayer_.fadeElapsed = 0.0f;
			upperLayer_.fadeDuration = fadeSeconds;
		}
	}

	// ===== 重ねたクリップを外す（混ぜて戻す） =====
	void Model::StopAnimationLayer(float fadeSeconds) {
		if (fadeSeconds <= 0.0f || !upperLayer_.animation || !hasSkeleton_) {
			upperLayer_ = AnimationLayer{};
			return;
		}
		if (upperLayer_.stopping) {
			return;
		}
		// 今の姿勢から、下のクリップの姿勢へ戻してから消す
		upperLayer_.stopping = true;
		upperLayer_.fadeFrom = CapturePose();
		upperLayer_.fadeElapsed = 0.0f;
		upperLayer_.fadeDuration = fadeSeconds;
	}

	// ===== 重ねたクリップを進めて部分木に当てる =====
	void Model::UpdateAnimationLayer(float seconds) {
		if (!upperLayer_.animation) {
			return;
		}

		// --- 時刻を進めて部分木に当てる ---
		// 進め方は下のクリップと同じ規則。時刻だけ別に持っている
		if (!upperLayer_.stopping) {
			upperLayer_.time += layerAnimationSpeed_ * seconds;
			if (upperLayer_.playback == AnimationPlayback::Loop) {
				if (upperLayer_.animation->duration > 0.0f) {
					upperLayer_.time = std::fmod(upperLayer_.time, upperLayer_.animation->duration);
				} else {
					upperLayer_.time = 0.0f;
				}
			} else if (upperLayer_.time >= upperLayer_.animation->duration) {
				upperLayer_.time = upperLayer_.animation->duration;
				upperLayer_.finished = true;
			}

			ApplyAnimationSubtree(skeleton_, *upperLayer_.animation, upperLayer_.time, upperLayer_.rootJoint);
		}

		// --- 覚えた姿勢と混ぜる ---
		// 混ぜている途中なら、部分木だけを覚えた姿勢と混ぜる（止めている途中は、下のクリップの姿勢へ）
		if (upperLayer_.fadeDuration > 0.0f) {
			upperLayer_.fadeElapsed += seconds;
			const float t = (std::min)(upperLayer_.fadeElapsed / upperLayer_.fadeDuration, 1.0f);
			const float w = t * t * (3.0f - 2.0f * t); // smoothstep。始めと終わりをゆっくりにして、切り替えの継ぎ目を目立たせない
			auto found = skeleton_.jointMap.find(upperLayer_.rootJoint);
			if (found != skeleton_.jointMap.end()) {
				// 根の関節から子をたどり、部分木の関節だけを混ぜる（再帰の代わりに積む列を使う）
				std::vector<int32_t> pending{ found->second };
				while (!pending.empty()) {
					Joint& joint = skeleton_.joints[pending.back()];
					pending.pop_back();
					const QuaternionTransform& from = upperLayer_.fadeFrom[joint.index];
					joint.transform.translate = Lerp(from.translate, joint.transform.translate, w);
					joint.transform.scale = Lerp(from.scale, joint.transform.scale, w);
					joint.transform.rotate = Slerp(from.rotate, joint.transform.rotate, w);
					for (int32_t child : joint.children) { pending.push_back(child); }
				}
			}
			if (t >= 1.0f) {
				if (upperLayer_.stopping) {
					upperLayer_ = AnimationLayer{};
				} else {
					upperLayer_.fadeDuration = 0.0f;
					upperLayer_.fadeFrom.clear();
				}
			}
		}
	}

	//=============================================================================
	// 関節（足す回転・行列）
	//=============================================================================


	// ===== 関節に足す回転を決める =====
	void Model::SetJointAdditiveRotation(const std::string& jointName, const Quaternion& rotation) {
		jointAdditiveRotations_[jointName] = rotation;
	}

	// ===== 関節の行列を聞く =====
	bool Model::TryGetJointMatrix(const std::string& jointName, Matrix4x4& out) const {
		if (!hasSkeleton_) {
			return false;
		}

		auto found = skeleton_.jointMap.find(jointName);
		if (found == skeleton_.jointMap.end()) {
			return false;
		}

		out = skeleton_.joints[found->second].skeletonSpaceMatrix;
		return true;
	}

	// ===== 足す回転を全部消す =====
	void Model::ClearJointAdditiveRotations() {
		jointAdditiveRotations_.clear();
	}

	// ===== 足す回転を姿勢に掛ける =====
	void Model::ApplyJointAdditiveRotations() {
		for (const auto& entry : jointAdditiveRotations_) {
			auto found = skeleton_.jointMap.find(entry.first);
			if (found == skeleton_.jointMap.end()) {
				continue; // そのボーンを持たないモデル。黙って無視する
			}

			// 親空間で掛ける。順番を逆にするとボーン自身のローカル軸まわりの回転になり、
			// 背骨のように向きの揃っていないボーンでは腕や頭が予想外の方向へ流れる
			Joint& joint = skeleton_.joints[found->second];
			joint.transform.rotate = entry.second * joint.transform.rotate;
		}
	}

	//=============================================================================
	// 再生（頭から流し直す）
	//=============================================================================


	// ===== 体全体のクリップを頭から流し直す =====
	void Model::RestartAnimation(float fadeSeconds) {
		if (fadeSeconds > 0.0f && hasAnimation_ && hasSkeleton_) {
			fadeFrom_ = CapturePose();
			fadeElapsed_ = 0.0f;
			fadeDuration_ = fadeSeconds;
		}
		animationTime_ = 0.0f;
		isAnimationFinished_ = false;
	}

	//=============================================================================
	// デバッグ表示
	//=============================================================================


	// ===== 骨組みを線と球で描く =====
	void Model::DrawSkeleton(const WorldTransform& worldTransform) const {
		if (!hasSkeleton_) {
			return;
		}

		auto* drawer = PrimitiveDrawer::GetInstance();

		// 全ジョイントの骨組み構造を走査して線・球を描画
		for (const Joint& joint : skeleton_.joints) {
			Matrix4x4 jointWorldMatrix = joint.skeletonSpaceMatrix * worldTransform.matWorld_;
			Vector3 jointPos = {
				jointWorldMatrix.m[3][0],
				jointWorldMatrix.m[3][1],
				jointWorldMatrix.m[3][2]
			};

			// ジョイント位置に小さな球（黄色）
			drawer->DrawSphere(jointPos, 0.05f, { 1.0f, 1.0f, 0.0f, 1.0f });

			// 親ジョイントとの間にボーン接続線（緑色）を引く
			if (joint.parent) {
				Matrix4x4 parentWorldMatrix = skeleton_.joints[*joint.parent].skeletonSpaceMatrix * worldTransform.matWorld_;
				Vector3 parentPos = {
					parentWorldMatrix.m[3][0],
					parentWorldMatrix.m[3][1],
					parentWorldMatrix.m[3][2]
				};
				drawer->DrawLine3d(parentPos, jointPos, { 0.0f, 1.0f, 0.0f, 1.0f });
			}
		}
	}

}
