#include "Animator.h"
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>
#include <cassert>
#include <fstream>
#include <memory>
#include <unordered_map>
#include <Windows.h>

namespace EwanEngine {
	namespace {
		// パス → 解析済みアニメーション。unique_ptr なのは、要素追加でリハッシュが起きても
		// Acquire が返した参照が生き残るようにするため
		std::unordered_map<std::string, std::unique_ptr<Animation>>& AnimationCache() {
			static std::unordered_map<std::string, std::unique_ptr<Animation>> cache;
			return cache;
		}
	}

	const Animation& Animatior::Acquire(const std::string& directoryPath, const std::string& filename) {
		std::string key = directoryPath + "/" + filename;

		auto& cache = AnimationCache();
		auto found = cache.find(key);
		if (found != cache.end()) {
			return *found->second;
		}

		Animatior animatior;
		auto animation = std::make_unique<Animation>(animatior.LoadAnimationFile(directoryPath, filename));
		const Animation& result = *animation;
		cache.emplace(std::move(key), std::move(animation));
		return result;
	}

	void Animatior::Finalize() {
		AnimationCache().clear();
	}

	// アニメーションファイルのロード処理
	Animation Animatior::LoadAnimationFile(const std::string& directoryPath, const std::string& filename) {
		Animation animation; // 今回作るアニメーション
		Assimp::Importer importer;
		std::string filePath = directoryPath + "/" + filename;

		// 指定の拡張子が無ければ.glbを探す（Model::CreateFromGLTFと同じ規約に合わせる）
		std::ifstream fileCheck(filePath);
		if (!fileCheck.is_open()) {
			size_t dotPos = filename.find_last_of('.');
			std::string baseName = (dotPos == std::string::npos) ? filename : filename.substr(0, dotPos);
			filePath = directoryPath + "/" + baseName + ".glb";
		}

		const aiScene* scene = importer.ReadFile(filePath.c_str(), 0);

		// ファイルが開けなかった場合、nullptrのまま参照すると原因の分からないクラッシュになるため先に検出する
		if (!scene) {
			OutputDebugStringA(("Failed to load animation file: " + filePath + "\n").c_str());
			OutputDebugStringA(importer.GetErrorString());
			OutputDebugStringA("\n");
		}
		assert(scene);

		// アニメーションデータが1つも含まれていない場合はアサートで検出
		assert(scene->mNumAnimations != 0);

		aiAnimation* animationAssimp = scene->mAnimations[0];	// 最初のアニメーションを取得
		// 単位を「Ticks」から「秒」に変換して尺を取得
		animation.duration = float(animationAssimp->mDuration / animationAssimp->mTicksPerSecond);

		// assimpでは個々のNodeのAnimationをchannelと呼んでいるので、channelを走査してNodeAnimationの情報を抽出
		for (uint32_t channelIndex = 0; channelIndex < animationAssimp->mNumChannels; ++channelIndex) {
			aiNodeAnim* nodeAnimationAssimp = animationAssimp->mChannels[channelIndex];
			NodeAnimation& nodeAnimation = animation.nodeAnimations[nodeAnimationAssimp->mNodeName.C_Str()];

			// 1. 位置（Translation）キーフレームの解析
			for (uint32_t keyIndex = 0; keyIndex < nodeAnimationAssimp->mNumPositionKeys; ++keyIndex) {
				aiVectorKey& keyAssimp = nodeAnimationAssimp->mPositionKeys[keyIndex];
				KeyframeVector3 keyframe;
				keyframe.time = float(keyAssimp.mTime / animationAssimp->mTicksPerSecond);
				// 右手座標系から左手座標系への変換に伴い、X軸を反転
				keyframe.value = { -keyAssimp.mValue.x, keyAssimp.mValue.y, keyAssimp.mValue.z };
				nodeAnimation.translate.keyframes.push_back(keyframe);
			}

			// 2. 回転（Rotation）キーフレームの解析
			for (uint32_t keyIndex = 0; keyIndex < nodeAnimationAssimp->mNumRotationKeys; ++keyIndex) {
				aiQuatKey& keyAssimp = nodeAnimationAssimp->mRotationKeys[keyIndex];
				KeyframeQuaternion keyframe;
				keyframe.time = float(keyAssimp.mTime / animationAssimp->mTicksPerSecond);
				// 右手座標系から左手座標系への変換に伴い、Y軸・Z軸の回転成分の符号を反転
				keyframe.value = { keyAssimp.mValue.x, -keyAssimp.mValue.y, -keyAssimp.mValue.z, keyAssimp.mValue.w };
				nodeAnimation.rotate.keyframes.push_back(keyframe);
			}

			// 3. スケール（Scaling）キーフレームの解析
			for (uint32_t keyIndex = 0; keyIndex < nodeAnimationAssimp->mNumScalingKeys; ++keyIndex) {
				aiVectorKey& keyAssimp = nodeAnimationAssimp->mScalingKeys[keyIndex];
				KeyframeVector3 keyframe;
				keyframe.time = float(keyAssimp.mTime / animationAssimp->mTicksPerSecond);
				keyframe.value = { keyAssimp.mValue.x, keyAssimp.mValue.y, keyAssimp.mValue.z };
				nodeAnimation.scale.keyframes.push_back(keyframe);
			}

			// --- キーフレームが空だった場合のクラッシュ防止 ---
			// アニメーションソフトの書き出しによって特定のチャンネルが空になる現象を回避するセーフティネット
			if (nodeAnimationAssimp->mNumPositionKeys == 0) {
				KeyframeVector3 keyframe;
				keyframe.time = 0.0f;
				keyframe.value = { 0.0f, 0.0f, 0.0f }; // デフォルト位置 (原点)
				nodeAnimation.translate.keyframes.push_back(keyframe);
			}
			if (nodeAnimationAssimp->mNumRotationKeys == 0) {
				KeyframeQuaternion keyframe;
				keyframe.time = 0.0f;
				keyframe.value = { 0.0f, 0.0f, 0.0f, 1.0f }; // 単位クォータニオン (無回転)
				nodeAnimation.rotate.keyframes.push_back(keyframe);
			}
			if (nodeAnimationAssimp->mNumScalingKeys == 0) {
				KeyframeVector3 keyframe;
				keyframe.time = 0.0f;
				keyframe.value = { 1.0f, 1.0f, 1.0f }; // デフォルトスケール (等倍)
				nodeAnimation.scale.keyframes.push_back(keyframe);
			}
		}

		return animation;
	}

	// Vector3（位置・スケール）の補間計算
	MyMath::Vector3 Animatior::CalculateValue(const std::vector<KeyframeVector3>& keyframes, float time) {
		assert(!keyframes.empty());

		// キーフレームが1つの場合、または指定時刻が最初のキーよりも前の場合は先頭の値を返す
		if (keyframes.size() == 1 || time <= keyframes[0].time) {
			return keyframes[0].value;
		}

		// 現在時刻がどのキーフレーム間に存在するかを探索
		for (size_t index = 0; index < keyframes.size() - 1; ++index) {
			size_t nextIndex = index + 1;
			if (keyframes[index].time <= time && time <= keyframes[nextIndex].time) {
				// 2つのキーフレーム間で線形補間 (Lerp)
				float t = (time - keyframes[index].time) / (keyframes[nextIndex].time - keyframes[index].time);
				return MyMath::Lerp(keyframes[index].value, keyframes[nextIndex].value, t);
			}
		}

		// 指定時刻がすべてのキーフレームを超えている場合は最後の値を返す
		return (*keyframes.rbegin()).value;
	}

	// Quaternion（回転）の補間計算
	MyMath::Quaternion Animatior::CalculateValue(const std::vector<KeyframeQuaternion>& keyframes, float time) {
		assert(!keyframes.empty());

		// キーフレームが1つの場合、または指定時刻が最初のキーよりも前の場合は先頭の値を返す
		if (keyframes.size() == 1 || time <= keyframes[0].time) {
			return keyframes[0].value;
		}

		// 現在時刻がどのキーフレーム間に存在するかを探索
		for (size_t index = 0; index < keyframes.size() - 1; ++index) {
			size_t nextIndex = index + 1;
			if (keyframes[index].time <= time && time <= keyframes[nextIndex].time) {
				// 回転の性質を考慮し、2つのキーフレーム間で球面線形補間 (Slerp) を適用
				float t = (time - keyframes[index].time) / (keyframes[nextIndex].time - keyframes[index].time);
				return MyMath::Slerp(keyframes[index].value, keyframes[nextIndex].value, t);
			}
		}

		// 指定時刻がすべてのキーフレームを超えている場合は最後の値を返す
		return (*keyframes.rbegin()).value;
	}
}