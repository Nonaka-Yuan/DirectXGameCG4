#include "Skeleton.h"
#include "3D/Model.h"
#include "Animation/Animatior.h" 
#include <cassert>

namespace EwanEngine {

    int32_t CreateJoint(const Node& node, const std::optional<int32_t>& parent, std::vector<Joint>& joints) {
        Joint joint;
        joint.name = node.name;
        joint.localMatrix = node.localMatrix;
        joint.transform = node.transform;
        joint.skeletonSpaceMatrix = MyMath::MakeIdentity4x4();
        joint.index = static_cast<int32_t>(joints.size());
        joint.parent = parent;
        joints.push_back(joint); // 先に登録してindexを確定させる

        for (const Node& child : node.children) {
            int32_t childIndex = CreateJoint(child, joint.index, joints);
            joints[joint.index].children.push_back(childIndex);
        }
        return joint.index;
    }

    Skeleton CreateSkeleton(const Node& rootNode) {
        Skeleton skeleton;
        skeleton.root = CreateJoint(rootNode, std::nullopt, skeleton.joints);

        for (const Joint& joint : skeleton.joints) {
            skeleton.jointMap[joint.name] = joint.index;
        }
        return skeleton;
    }

    void Update(Skeleton& skelton) {
        for (Joint& joint : skelton.joints) {
            joint.localMatrix = MyMath::MakeAffineMatrix(joint.transform.scale, joint.transform.rotate, joint.transform.translate);
        }
        for (Joint& joint : skelton.joints) {
            if (joint.parent) {
                joint.skeletonSpaceMatrix = joint.localMatrix * skelton.joints[*joint.parent].skeletonSpaceMatrix;
            } else {
                joint.skeletonSpaceMatrix = joint.localMatrix; // rootは親なし
            }
        }
    }

    void Update(SkinCluster& skinCluster, const Skeleton& skeleton) {
        for (size_t jointIndex = 0; jointIndex < skeleton.joints.size(); ++jointIndex) {
            assert(jointIndex < skinCluster.inverseBindPoseMatrices.size());

            skinCluster.mappedPalette[jointIndex].skeletonSpaceMatrix =
                skinCluster.inverseBindPoseMatrices[jointIndex] * skeleton.joints[jointIndex].skeletonSpaceMatrix;

            skinCluster.mappedPalette[jointIndex].skeletonSpaceInverseTransposeMatrix =
                Transpose(Inverse(skinCluster.mappedPalette[jointIndex].skeletonSpaceMatrix));
        }
    }

    void ApplyAnimation(Skeleton& skeleton, const Animation& animation, float animationTime) {
        for (Joint& joint : skeleton.joints) {
			auto it = animation.nodeAnimations.find(joint.name);
			if (it != animation.nodeAnimations.end()) {
				const NodeAnimation& nodeAnimation = it->second;
				joint.transform.translate = Animatior::CalculateValue(nodeAnimation.translate.keyframes, animationTime);
				joint.transform.rotate = Animatior::CalculateValue(nodeAnimation.rotate.keyframes, animationTime);
				joint.transform.scale = Animatior::CalculateValue(nodeAnimation.scale.keyframes, animationTime);
			}
        }
    }

}
