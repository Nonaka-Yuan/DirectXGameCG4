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

    /// <summary>
    /// スケルトン（骨格）を構成する単一の骨（ジョイント/ボーン）データを表す構造体。
    /// </summary>
    struct Joint {
        MyMath::QuaternionTransform transform; /// <summary>クォータニオンベースのローカルSRTトランスフォーム</summary>
        MyMath::Matrix4x4 localMatrix;          /// <summary>自身のトランスフォームから生成されたローカル変換行列</summary>
        MyMath::Matrix4x4 skeletonSpaceMatrix; /// <summary>モデルのルート（スケルトン空間）から計算された最終的なワールドボーン行列</summary>
        std::string name;                      /// <summary>ボーンの識別用名称（3Dモデル内のノード名と一致）</summary>
        std::vector<int32_t> children;         /// <summary>直下の子ジョイントのインデックスリスト（階層構造）</summary>
        int32_t index;                         /// <summary>Skeleton内での自身の登録配列インデックス</summary>
        std::optional<int32_t> parent;         /// <summary>親ジョイントのインデックス（親がいないルートボーンの場合は std::nullopt）</summary>
    };

    /// <summary>
    /// 複数のジョイントを配列として一括管理し、モデルの骨格全体の階層ツリーを表現する構造体。
    /// </summary>
    struct Skeleton {
        int32_t root;                            /// <summary>ルートジョイントのインデックス</summary>
        std::map<std::string, int32_t> jointMap; /// <summary>ボーン名からインデックスを高速検索するための連想配列</summary>
        std::vector<Joint> joints;               /// <summary>フラットに配置された全ジョイントの動的配列（親から順に格納）</summary>
    };

    /// <summary>
    /// モデルリソースのノード階層データ（Node）を再帰的に解析し、アニメーション計算に最適化された Skeleton を構築します。
    /// </summary>
    /// <param name="rootNode">解析対象となるモデルのルートノード</param>
    /// <returns>生成された Skeleton オブジェクト</returns>
    Skeleton CreateSkeleton(const Node& rootNode);

    /// <summary>
    /// 各ジョイントのSRT情報からローカル行列を再生成し、親から子へのトポロジー順にスケルトン空間（モデル空間）の最終行列を構築・更新します。
    /// </summary>
    /// <param name="skelton">更新対象のスケルトン構造体参照</param>
    void Update(Skeleton& skelton);

    /// <summary>
    /// スケルトンの最新の骨格行列と、モデル固有のバインドポーズ逆行列（Inverse Bind Pose）を掛け合わせ、
    /// シェーダーへ転送するためのマトリクスパレット（SkiningPalette）を最新状態に更新します。
    /// </summary>
    /// <param name="skinCluster">GPUリソース等と紐づくスキニングクラスタ参照</param>
    /// <param name="skeleton">計算の基準となる更新済みのスケルトン構造体参照</param>
    void Update(SkinCluster& skinCluster, const Skeleton& skeleton);

    /// <summary>
    /// 指定されたアニメーションリソースから、現在の再生時間に対応するキーフレームデータをサンプリングし、対応するジョイント群のSRTに一括適用します。
    /// </summary>
    /// <param name="skeleton">適用対象のスケルトン構造体参照</param>
    /// <param name="animation">参照先のアニメーションデータ</param>
    /// <param name="animationTime">現在のアニメーション経過時間（秒）</param>
    void ApplyAnimation(Skeleton& skeleton, const Animation& animation, float animationTime);

    /// <summary>
    /// 指定したジョイント以下の部分木にだけアニメーションを適用します。
    /// </summary>
    /// <param name="skeleton">適用対象のスケルトン構造体参照</param>
    /// <param name="animation">参照先のアニメーションデータ</param>
    /// <param name="animationTime">現在のアニメーション経過時間（秒）</param>
    /// <param name="rootJointName">部分木の起点になるジョイント名。持っていなければ何もしません</param>
    /// <remarks>
    /// 「下半身は走り、上半身は射撃」のような上書きに使います。
    /// 全身に ApplyAnimation を掛けた後にこれを呼ぶと、指定した部分木だけが差し替わります。
    /// 重みは持たないので、境目のジョイントは1フレームで切り替わります。
    /// </remarks>
    void ApplyAnimationSubtree(Skeleton& skeleton, const Animation& animation,
        float animationTime, const std::string& rootJointName);

}
