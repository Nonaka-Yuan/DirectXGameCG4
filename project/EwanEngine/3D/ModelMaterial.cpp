// Model のマテリアル・サブメッシュの設定。Model.cpp から担当ごとに分けたもの（クラスは同じ）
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
	// モデル全体の色と光の当たり方
	//=============================================================================


	// ===== 掛ける色を決める =====
	void Model::SetColor(const MyMath::Vector4& color) {
		if (!defaultObjectColor_) {
			defaultObjectColor_ = std::make_unique<ObjectColor>();
			defaultObjectColor_->Initialize();
		}
		defaultObjectColor_->SetColor(color);
	}

	// ===== 光沢の鋭さを決める =====
	void Model::SetShininess(float shininess) {
		if (materialData) {
			materialData->shininess = shininess;
		}
	}

	// ===== 光の当て方を決める =====
	void Model::SetLightingMode(LightingMode mode) {
		if (materialData) {
			materialData->lightingMode = static_cast<int32_t>(mode);
		}
	}

	// ===== 映り込みの強さを決める =====
	void Model::SetEnvironmentCoefficient(float coefficient) {
		if (materialData) {
			materialData->environmentCoefficient = coefficient;
		}
	}

	//=============================================================================
	// サブメッシュを探す・見せる
	//=============================================================================


	// ===== 番号から名前を聞く =====
	const std::string& Model::GetSubMeshName(size_t index) const {
		static const std::string kEmpty;
		return (index < subMeshes_.size()) ? subMeshes_[index].name : kEmpty;
	}

	// ===== 名前から番号を探す =====
	int Model::FindSubMeshIndex(const std::string& name) const {
		for (size_t i = 0; i < subMeshes_.size(); ++i) {
			if (subMeshes_[i].name == name) {
				return static_cast<int>(i);
			}
		}

		// glTFは1つのオブジェクトがマテリアルの数だけ分割され、名前に "-0" "-1" が付く。
		// 呼ぶ側にその事情を押し付けたくないので、"Rifle" で "Rifle-0" も拾えるようにする
		const std::string prefix = name + "-";
		for (size_t i = 0; i < subMeshes_.size(); ++i) {
			if (subMeshes_[i].name.compare(0, prefix.size(), prefix) == 0) {
				return static_cast<int>(i);
			}
		}
		return -1;
	}

	// ===== 番号で見せる・隠す =====
	void Model::SetSubMeshVisible(size_t index, bool visible) {
		if (index < subMeshes_.size()) {
			subMeshes_[index].visible = visible;
		}
	}

	// ===== 見えているか =====
	bool Model::IsSubMeshVisible(size_t index) const {
		return (index < subMeshes_.size()) && subMeshes_[index].visible;
	}

	// ===== 名前で見せる・隠す =====
	bool Model::SetSubMeshVisible(const std::string& name, bool visible) {
		// 1つのオブジェクトがマテリアルの数だけ分割されるので、該当する全部に効かせる。
		// 1つ目だけ消すと、武器の一部が宙に浮いたまま残る
		const std::string prefix = name + "-";
		bool found = false;

		for (SubMesh& subMesh : subMeshes_) {
			if (subMesh.name == name || subMesh.name.compare(0, prefix.size(), prefix) == 0) {
				subMesh.visible = visible;
				found = true;
			}
		}

		if (!found) {
			// 名前の付け間違いは黙って無視されると原因が分からないので残しておく
			OutputDebugStringA(("[Model] sub-mesh not found: " + name + "\n").c_str());
		}
		return found;
	}

	// ===== 全部見せる =====
	void Model::ShowAllSubMeshes() {
		for (SubMesh& subMesh : subMeshes_) {
			subMesh.visible = true;
		}
	}

	//=============================================================================
	// サブメッシュの見た目
	//=============================================================================


	// ===== テクスチャを差し替える =====
	void Model::SetSubMeshTexture(size_t index, uint32_t textureHandle) {
		if (index < subMeshes_.size()) {
			subMeshes_[index].textureHandle = textureHandle;
		}
	}

	// ===== 光沢の鋭さを決める =====
	void Model::SetSubMeshShininess(size_t index, float shininess) {
		if (index < subMeshes_.size() && subMeshes_[index].materialData) {
			subMeshes_[index].materialData->shininess = shininess;
		}
	}

	// ===== 光の当て方を決める =====
	void Model::SetSubMeshLightingMode(size_t index, LightingMode mode) {
		if (index < subMeshes_.size() && subMeshes_[index].materialData) {
			subMeshes_[index].materialData->lightingMode = static_cast<int32_t>(mode);
		}
	}

	// ===== 色を決める =====
	void Model::SetSubMeshColor(size_t index, const MyMath::Vector4& color) {
		if (index < subMeshes_.size() && subMeshes_[index].materialData) {
			subMeshes_[index].materialData->color = color;
		}
	}

	// ===== UV をずらす =====
	void Model::SetSubMeshUVTranslate(size_t index, const MyMath::Vector3& translate) {
		if (index < subMeshes_.size()) {
			subMeshes_[index].uvTranslate = translate;
			UpdateSubMeshUVTransform(index);
		}
	}

	// ===== UV を伸ばす =====
	void Model::SetSubMeshUVScale(size_t index, const MyMath::Vector3& scale) {
		if (index < subMeshes_.size()) {
			subMeshes_[index].uvScale = scale;
			UpdateSubMeshUVTransform(index);
		}
	}

	// ===== UV を回す =====
	void Model::SetSubMeshUVRotate(size_t index, const MyMath::Vector3& rotate) {
		if (index < subMeshes_.size()) {
			subMeshes_[index].uvRotate = rotate;
			UpdateSubMeshUVTransform(index);
		}
	}

	//=============================================================================
	// UV の行列
	//=============================================================================


	// ===== サブメッシュの UV の行列を作り直す =====
	void Model::UpdateSubMeshUVTransform(size_t index) {
		if (index < subMeshes_.size() && subMeshes_[index].materialData) {
			SubMesh& subMesh = subMeshes_[index];
			subMesh.materialData->uvTransform = MyMath::MakeAffineMatrix(subMesh.uvScale, subMesh.uvRotate, subMesh.uvTranslate);
		}
	}

	// ===== モデル全体の UV の行列を作り直す =====
	void Model::UpdateUVTransform() {
		if (materialData) {
			materialData->uvTransform = MyMath::MakeAffineMatrix(uvScale_, uvRotate_, uvTranslate_);
		}
	}

}
