#pragma once
#include "Math/MyMath.h"
#include <string>
#include <vector>
#include <map>
#include <optional>

namespace EwanEngine {
    // 前方宣言
    struct Node;
    struct Animation;
    struct SkinCluster;

    struct Joint {
        MyMath::QuaternionTransform transform;
        MyMath::Matrix4x4 localMatrix;
        MyMath::Matrix4x4 skeletonSpaceMatrix; // skeletonSpaceでの変換行列
        std::string name;
        std::vector<int32_t> children;
        int32_t index;
        std::optional<int32_t> parent;
    };

    struct Skeleton {
        int32_t root;
        std::map<std::string, int32_t> jointMap;
        std::vector<Joint> joints;
    };

    // Nodeの階層からSkeletonを構築する
    Skeleton CreateSkeleton(const Node& rootNode);

    void Update(Skeleton& skelton);
    void Update(SkinCluster& skinCluster, const Skeleton& skeleton);
	void ApplyAnimation(Skeleton& skeleton, const Animation& animation, float animationTime);

}