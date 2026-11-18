#include "Skeleton.h"

#include <cassert>

#include "3D/Model.h"
#include "Animation/Animator.h" 

namespace EwanEngine {

    //=============================================================================
    // スケルトンを作る
    //=============================================================================


    // ===== ノードからジョイントを作る（再帰） =====
    /// <summary>
    /// モデルノードからジョイント構造を再帰的に抽出し、平坦なベクトル配列に登録していく内部ヘルパー関数。
    /// </summary>
    /// <param name="node">解析中の現在のモデルノード</param>
    /// <param name="parent">親ジョイントの配列インデックス</param>
    /// <param name="joints">登録先のジョイント配列バッファ</param>
    /// <returns>登録された自分自身のジョイントインデックス</returns>
    int32_t CreateJoint(const Node& node, const std::optional<int32_t>& parent, std::vector<Joint>& joints) {
        Joint joint;
        joint.name = node.name;
        joint.localMatrix = node.localMatrix;
        joint.transform = node.transform;
        joint.skeletonSpaceMatrix = MyMath::MakeIdentity4x4(); // 初期状態は単位行列
        joint.index = static_cast<int32_t>(joints.size());    // 現在の末尾要素数を自身の識別インデックスとする
        joint.parent = parent;

        // 子の構築を行う前に配列へプッシュし、自身のインデックス(index)を確定させる
        joints.push_back(joint);

        // 自身の子供たちのノードを再帰的に走査
        for (const Node& child : node.children) {
            int32_t childIndex = CreateJoint(child, joint.index, joints);
            // 親側の配列要素に対し、確定した子ジョイントのインデックスをリンク登録
            joints[joint.index].children.push_back(childIndex);
        }
        return joint.index;
    }

    // ===== ノードツリーからスケルトンを作る =====
    Skeleton CreateSkeleton(const Node& rootNode) {
        Skeleton skeleton;
        // ルートノードから順に再帰探索を開始（ルートの親は存在しないため nullopt）
        skeleton.root = CreateJoint(rootNode, std::nullopt, skeleton.joints);

        // ボーン名から配列要素番号へ即座にアクセスできるよう、高速検索用のマップを構築
        for (const Joint& joint : skeleton.joints) {
            skeleton.jointMap[joint.name] = joint.index;
        }
        return skeleton;
    }

    //=============================================================================
    // 更新
    //=============================================================================


    // ===== スケルトンのトランスフォーム行列の一括更新 =====
    void Update(Skeleton& skelton) {
        // 1. 各ジョイントごとの現在のSRT（Quaternionベース）からローカルアフィン行列を計算
        for (Joint& joint : skelton.joints) {
            joint.localMatrix = MyMath::MakeAffineMatrix(joint.transform.scale, joint.transform.rotate, joint.transform.translate);
        }

        // 2. 階層構造（Local * ParentSpace）に基づき、モデル原点からのスケルトン空間行列を確定
        // 配列は親から順に並んでいるため、ループを順方向に回すだけで親の計算完了が自動保障される
        for (Joint& joint : skelton.joints) {
            if (joint.parent) {
                // 親のスケルトン空間行列を右から乗算して連動させる (Local * Parent)
                joint.skeletonSpaceMatrix = joint.localMatrix * skelton.joints[*joint.parent].skeletonSpaceMatrix;
            } else {
                // 親を持たない最上位ルートは、ローカル行列がそのままスケルトン空間行列となる
                joint.skeletonSpaceMatrix = joint.localMatrix;
            }
        }
    }

    // ===== スキニングパレット（GPU転送行列スタック）の更新 =====
    void Update(SkinCluster& skinCluster, const Skeleton& skeleton) {
        for (size_t jointIndex = 0; jointIndex < skeleton.joints.size(); ++jointIndex) {
            // クラスター側のバッファサイズがスケルトンのボーン数に適合しているかを厳格にチェック
            assert(jointIndex < skinCluster.inverseBindPoseMatrices.size());

            // 最終変形行列の算出: InverseBindPose(初期姿勢の逆行列) * SkeletonSpaceMatrix(アニメーション後の現在の骨格行列)
            skinCluster.mappedPalette[jointIndex].skeletonSpaceMatrix =
                skinCluster.inverseBindPoseMatrices[jointIndex] * skeleton.joints[jointIndex].skeletonSpaceMatrix;

            // 法線ベクトルの正確なスキン変形を行うため、上記行列の「逆行列の転置行列」を計算して格納
            skinCluster.mappedPalette[jointIndex].skeletonSpaceInverseTransposeMatrix =
                Transpose(Inverse(skinCluster.mappedPalette[jointIndex].skeletonSpaceMatrix));
        }
    }

    //=============================================================================
    // アニメーションを当てる
    //=============================================================================


    // ===== 全身にアニメーションを当てる =====
    void ApplyAnimation(Skeleton& skeleton, const Animation& animation, float animationTime) {
        for (Joint& joint : skeleton.joints) {
            // 現在のジョイント名に一致するアニメーショントラックが存在するか連想配列から検索
            auto it = animation.nodeAnimations.find(joint.name);
            if (it != animation.nodeAnimations.end()) {
                const NodeAnimation& nodeAnimation = it->second;

                // Animatiorの静的サンプリング関数を利用し、指定時刻における補間値（Lerp/Slerp）を抽出してボーンに流し込む
                joint.transform.translate = Animatior::CalculateValue(nodeAnimation.translate.keyframes, animationTime);
                joint.transform.rotate = Animatior::CalculateValue(nodeAnimation.rotate.keyframes, animationTime);
                joint.transform.scale = Animatior::CalculateValue(nodeAnimation.scale.keyframes, animationTime);
            }
        }
    }

    // ===== 指定したジョイントから下にだけ当てる =====
    void ApplyAnimationSubtree(Skeleton& skeleton, const Animation& animation,
        float animationTime, const std::string& rootJointName) {

        auto found = skeleton.jointMap.find(rootJointName);
        if (found == skeleton.jointMap.end()) {
            return; // そのボーンを持たないモデル。上書きせずに素通りする
        }

        // 深さに依存しないよう再帰ではなくスタックで回す
        std::vector<int32_t> pending{ found->second };
        while (!pending.empty()) {
            int32_t index = pending.back();
            pending.pop_back();

            Joint& joint = skeleton.joints[index];
            auto it = animation.nodeAnimations.find(joint.name);
            if (it != animation.nodeAnimations.end()) {
                const NodeAnimation& nodeAnimation = it->second;
                joint.transform.translate = Animatior::CalculateValue(nodeAnimation.translate.keyframes, animationTime);
                joint.transform.rotate = Animatior::CalculateValue(nodeAnimation.rotate.keyframes, animationTime);
                joint.transform.scale = Animatior::CalculateValue(nodeAnimation.scale.keyframes, animationTime);
            }

            for (int32_t child : joint.children) {
                pending.push_back(child);
            }
        }
    }
}
