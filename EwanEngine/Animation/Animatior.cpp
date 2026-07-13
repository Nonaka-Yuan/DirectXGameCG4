#include "Animatior.h"
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>
#include <cassert>

namespace EwanEngine {
	Animation Animatior::LoadAnimationFile(const std::string& directoryPath, const std::string& filename) {
		Animation animation; // 今回作るアニメーション
		Assimp::Importer importer;
		std::string filePath = directoryPath + "/" + filename;
		const aiScene* scene = importer.ReadFile(filePath.c_str(), 0);
		assert(scene->mNumAnimations != 0);
		aiAnimation* animationAssimp = scene->mAnimations[0];	// 最初のアニメーションを取得
		animation.duration = float(animationAssimp->mDuration / animationAssimp->mTicksPerSecond); // アニメーションの尺を取得

		// assimpでは個々のNodeのAnimationをchanelと呼んでいるのでchannelを回してNodeAnimationの情報を取ってくる
		for (uint32_t channelIndex = 0; channelIndex < animationAssimp->mNumChannels; ++channelIndex) {
			aiNodeAnim* nodeAnimationAssimp = animationAssimp->mChannels[channelIndex];
			NodeAnimation& nodeAnimation = animation.nodeAnimations[nodeAnimationAssimp->mNodeName.C_Str()];
			
			// 位置
			for (uint32_t keyIndex = 0; keyIndex < nodeAnimationAssimp->mNumPositionKeys; ++keyIndex) {
				aiVectorKey& keyAssimp = nodeAnimationAssimp->mPositionKeys[keyIndex];
				KeyframeVector3 keyframe;
				keyframe.time = float(keyAssimp.mTime / animationAssimp->mTicksPerSecond);
				keyframe.value = { -keyAssimp.mValue.x, keyAssimp.mValue.y, keyAssimp.mValue.z };	// 右手->左手
				nodeAnimation.translate.keyframes.push_back(keyframe);
			}

			// 回転
			for (uint32_t keyIndex = 0; keyIndex < nodeAnimationAssimp->mNumRotationKeys; ++keyIndex) {
				aiQuatKey& keyAssimp = nodeAnimationAssimp->mRotationKeys[keyIndex];
				KeyframeQuaternion keyframe;
				keyframe.time = float(keyAssimp.mTime / animationAssimp->mTicksPerSecond);
				// 右手->左手変換に伴い、Y軸・Z軸回転成分の符号を反転
				keyframe.value = { keyAssimp.mValue.x, -keyAssimp.mValue.y, -keyAssimp.mValue.z, keyAssimp.mValue.w };
				nodeAnimation.rotate.keyframes.push_back(keyframe);
			}

			// スケール
			for (uint32_t keyIndex = 0; keyIndex < nodeAnimationAssimp->mNumScalingKeys; ++keyIndex) {
				aiVectorKey& keyAssimp = nodeAnimationAssimp->mScalingKeys[keyIndex];
				KeyframeVector3 keyframe;
				keyframe.time = float(keyAssimp.mTime / animationAssimp->mTicksPerSecond);
				keyframe.value = { keyAssimp.mValue.x, keyAssimp.mValue.y, keyAssimp.mValue.z };
				nodeAnimation.scale.keyframes.push_back(keyframe);
			}

			// --- 【追加】キーフレームが空だった場合のクラッシュ防止 ---
			if (nodeAnimationAssimp->mNumPositionKeys == 0) {
				KeyframeVector3 keyframe;
				keyframe.time = 0.0f;
				keyframe.value = { 0.0f, 0.0f, 0.0f }; // デフォルト位置
				nodeAnimation.translate.keyframes.push_back(keyframe);
			}
			if (nodeAnimationAssimp->mNumRotationKeys == 0) {
				KeyframeQuaternion keyframe;
				keyframe.time = 0.0f;
				keyframe.value = { 0.0f, 0.0f, 0.0f, 1.0f }; // Quaternionの無回転状態
				nodeAnimation.rotate.keyframes.push_back(keyframe);
			}
			if (nodeAnimationAssimp->mNumScalingKeys == 0) {
				KeyframeVector3 keyframe;
				keyframe.time = 0.0f;
				keyframe.value = { 1.0f, 1.0f, 1.0f }; // デフォルトスケール
				nodeAnimation.scale.keyframes.push_back(keyframe);
			}
		}


		return animation;
	}

	MyMath::Vector3 Animatior::CalculateValue(const std::vector<KeyframeVector3>& keyframes, float time) {
		assert(!keyframes.empty());
		if (keyframes.size() == 1 || time <= keyframes[0].time) {
			return keyframes[0].value;
		}
		for (size_t index = 0; index < keyframes.size() - 1; ++index) {
			size_t nextIndex = index + 1;
			// indexとnextIndexの二つのkeyframeを取得して範囲内に時刻があるかを判定
			if (keyframes[index].time <= time && time <= keyframes[nextIndex].time) {
				// 範囲内を補間する
				float t = (time - keyframes[index].time) / (keyframes[nextIndex].time - keyframes[index].time);
				return MyMath::Lerp(keyframes[index].value, keyframes[nextIndex].value, t);
			}
		}
		return (*keyframes.rbegin()).value;
	}

	MyMath::Quaternion Animatior::CalculateValue(const std::vector<KeyframeQuaternion>& keyframes, float time) {
		assert(!keyframes.empty());
		if (keyframes.size() == 1 || time <= keyframes[0].time) {
			return keyframes[0].value;
		}
		for (size_t index = 0; index < keyframes.size() - 1; ++index) {
			size_t nextIndex = index + 1;
			// indexとnextIndexの二つのkeyframeを取得して範囲内に時刻があるかを判定
			if (keyframes[index].time <= time && time <= keyframes[nextIndex].time) {
				// 範囲内を補間する
				float t = (time - keyframes[index].time) / (keyframes[nextIndex].time - keyframes[index].time);
				return MyMath::Slerp(keyframes[index].value, keyframes[nextIndex].value, t);
			}
		}

		return (*keyframes.rbegin()).value;
	}
}