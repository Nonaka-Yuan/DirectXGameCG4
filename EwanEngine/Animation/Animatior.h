#pragma once
#include"Math/MyMath.h"
#include <map>
#include <string>

namespace EwanEngine {
	

		template <typename tValue>
		struct Keyframe {
			float time;
			tValue value;
		};
		using KeyframeVector3 = Keyframe<MyMath::Vector3>;
		using KeyframeQuaternion = Keyframe<MyMath::Quaternion>;

		template <typename tValue>
		struct AnimationCurve {
			std::vector<Keyframe<tValue>> keyframes;
		};

		struct NodeAnimation {
			AnimationCurve<MyMath::Vector3> translate;
			AnimationCurve<MyMath::Quaternion> rotate;
			AnimationCurve<MyMath::Vector3> scale;
		};

		struct Animation {
			float duration;	// アニメーション全体の尺
			std::map<std::string, NodeAnimation> nodeAnimations;
		};

	class Animatior {
	public:
		Animation LoadAnimationFile(const std::string& directoryPath,const std::string& filename);

		static MyMath::Vector3 CalculateValue(const std::vector<KeyframeVector3>& keyframes, float time);
		static MyMath::Quaternion CalculateValue(const std::vector<KeyframeQuaternion>& keyframes, float time);
	};
}
