#include "Animator.h"

#include <cassert>
#include <fstream>
#include <memory>
#include <unordered_map>

#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>
#include <Windows.h>

namespace EwanEngine {
	//=============================================================================
	// キャッシュから取る
	//=============================================================================


	namespace {
		// ===== 読んだクリップの置き場 =====
		// パス → 解析済みクリップ集合。unique_ptr なのは、要素追加でリハッシュが起きても
		// AcquireSet が返した参照が生き残るようにするため
		std::unordered_map<std::string, std::unique_ptr<AnimationSet>>& AnimationCache() {
			static std::unordered_map<std::string, std::unique_ptr<AnimationSet>> cache;
			return cache;
		}
	}

	// ===== ファイルの全クリップを取る（1回だけ読む） =====
	const AnimationSet& Animatior::AcquireSet(const std::string& directoryPath, const std::string& filename) {
		std::string key = directoryPath + "/" + filename;

		auto& cache = AnimationCache();
		auto found = cache.find(key);
		if (found != cache.end()) {
			return *found->second;
		}

		Animatior animatior;
		auto set = std::make_unique<AnimationSet>(animatior.LoadAnimationSet(directoryPath, filename));
		const AnimationSet& result = *set;
		cache.emplace(std::move(key), std::move(set));
		return result;
	}

	// ===== クリップを1つ取る =====
	const Animation* Animatior::Acquire(const std::string& directoryPath, const std::string& filename,
		const std::string& clipName) {

		const AnimationSet& set = AcquireSet(directoryPath, filename);
		if (set.empty()) {
			return nullptr;
		}

		// 名前を省略された場合はファイル内の最初のクリップ。
		// 1ファイル1クリップの運用ならこれで足ります
		if (clipName.empty()) {
			return &set.begin()->second;
		}

		auto found = set.find(clipName);
		if (found == set.end()) {
			OutputDebugStringA(("Animation clip not found: " + clipName + " in "
				+ directoryPath + "/" + filename + "\n").c_str());
			return nullptr;
		}
		return &found->second;
	}

	// ===== キャッシュを捨てる =====
	void Animatior::Finalize() {
		AnimationCache().clear();
	}

	//=============================================================================
	// 読み込み
	//=============================================================================


	// ===== 最初のクリップを読む =====
	Animation Animatior::LoadAnimationFile(const std::string& directoryPath, const std::string& filename) {
		AnimationSet set = LoadAnimationSet(directoryPath, filename);
		assert(!set.empty());
		return set.begin()->second;
	}

	// ===== アニメーションファイルの全クリップを読む =====
	AnimationSet Animatior::LoadAnimationSet(const std::string& directoryPath, const std::string& filename) {
		// --- ファイルを開く ---
		AnimationSet result;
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

		// --- 読めない・クリップが無いときは空で返す ---
		// 読めない・アニメーションが入っていないファイルでも落とさず空で返す。
		// モーションを追加していく段階では、書き出し設定のミスでクリップが
		// 入っていない.glbが混ざるのが普通で、そのたびにクラッシュしていると原因を追えない。
		// 呼び出し側（Model::PlayAnimation）は空なら今の再生を続けるようにしてある
		if (!scene) {
			OutputDebugStringA(("[Animator] failed to load: " + filePath + "\n").c_str());
			OutputDebugStringA(importer.GetErrorString());
			OutputDebugStringA("\n");
			return result;
		}

		if (scene->mNumAnimations == 0) {
			OutputDebugStringA(("[Animator] no animation clips in: " + filePath + "\n").c_str());
			return result;
		}

		// --- クリップごとに読む ---
		// ファイル内の全クリップを読む。1つしか無ければそれだけが入る
		for (uint32_t animationIndex = 0; animationIndex < scene->mNumAnimations; ++animationIndex) {
		aiAnimation* animationAssimp = scene->mAnimations[animationIndex];

		// 名前が空のクリップもあるので、その場合は連番で代用する
		std::string clipName = animationAssimp->mName.C_Str();
		if (clipName.empty()) {
			clipName = "clip" + std::to_string(animationIndex);
		}

		Animation& animation = result[clipName];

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
		} // クリップのループ

		return result;
	}

	//=============================================================================
	// 補間
	//=============================================================================


	// ===== Vector3（位置・スケール）の補間 =====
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

	// ===== Quaternion（回転）の補間 =====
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