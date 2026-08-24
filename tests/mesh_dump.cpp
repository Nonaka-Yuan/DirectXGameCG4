// .glb の中身（メッシュ名・マテリアル・ボーン・クリップ）を一覧するだけのツール。
// エンジンと同じ読み込みフラグを使うので、ゲームから見た姿がそのまま出る。
#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <algorithm>
#include <cstdio>
#include <set>
#include <string>
#include <utility>
#include <vector>

int main(int argc, char** argv) {
	if (argc < 2) {
		std::printf("usage: mesh_dump <path-to-glb>\n");
		return 1;
	}

	Assimp::Importer importer;
	// Model::LoadModelFile と同じフラグ
	const aiScene* scene = importer.ReadFile(argv[1],
		aiProcess_FlipWindingOrder | aiProcess_FlipUVs | aiProcess_Triangulate);

	if (!scene) {
		std::printf("failed: %s\n", importer.GetErrorString());
		return 1;
	}

	std::printf("=== %s ===\n\n", argv[1]);

	std::printf("meshes: %u  (エンジンはこの1つ1つをサブメッシュとして扱う)\n", scene->mNumMeshes);
	std::set<std::string> allBones;
	unsigned int maxInfluences = 0;

	for (unsigned int i = 0; i < scene->mNumMeshes; ++i) {
		const aiMesh* mesh = scene->mMeshes[i];
		std::printf("  [%u] \"%s\"  verts %u  tris %u  bones %u  material %u\n",
			i, mesh->mName.C_Str(), mesh->mNumVertices,
			mesh->mNumFaces, mesh->mNumBones, mesh->mMaterialIndex);

		if (!mesh->HasTextureCoords(0)) { std::printf("       ! UVがありません\n"); }
		if (!mesh->HasNormals()) { std::printf("       ! 法線がありません\n"); }

		// 頂点ごとの影響ボーン数を数える（4本を超えると黙って捨てられる）
		std::vector<unsigned int> influenceCount(mesh->mNumVertices, 0);
		for (unsigned int b = 0; b < mesh->mNumBones; ++b) {
			allBones.insert(mesh->mBones[b]->mName.C_Str());
			for (unsigned int w = 0; w < mesh->mBones[b]->mNumWeights; ++w) {
				++influenceCount[mesh->mBones[b]->mWeights[w].mVertexId];
			}
		}
		unsigned int over = 0;
		for (unsigned int c : influenceCount) {
			if (c > maxInfluences) { maxInfluences = c; }
			if (c > 4) { ++over; }
		}
		if (over > 0) {
			std::printf("       ! 4本を超える影響を持つ頂点が %u 個あります（超過分は捨てられます）\n", over);
		}
	}

	std::printf("\nmaterials: %u\n", scene->mNumMaterials);
	for (unsigned int i = 0; i < scene->mNumMaterials; ++i) {
		aiString name;
		scene->mMaterials[i]->Get(AI_MATKEY_NAME, name);
		aiString texPath;
		bool hasDiffuse = scene->mMaterials[i]->GetTexture(aiTextureType_DIFFUSE, 0, &texPath) == AI_SUCCESS;
		std::printf("  [%u] \"%s\"  baseColorTexture: %s\n", i, name.C_Str(),
			hasDiffuse ? texPath.C_Str() : "(なし)");
	}
	std::printf("embedded textures: %u\n", scene->mNumTextures);

	std::printf("\nbones: %zu  (頂点あたりの最大影響数 %u / 上限4)\n", allBones.size(), maxInfluences);
	for (const std::string& bone : allBones) {
		std::printf("  %s\n", bone.c_str());
	}

	// ノード階層をたどって、シーン全体をワールド空間のAABBで測る。
	// 「機体の全高」が分からないと、ロックオン中心の高さも浮かせる量も当てずっぽうになる。
	{
		aiVector3D boundsMin(1e30f, 1e30f, 1e30f);
		aiVector3D boundsMax(-1e30f, -1e30f, -1e30f);
		bool hasAny = false;

		// 再帰の代わりに (ノード, 親からの累積行列) を積んで回す
		std::vector<std::pair<const aiNode*, aiMatrix4x4>> stack;
		stack.push_back({ scene->mRootNode, aiMatrix4x4() });

		while (!stack.empty()) {
			auto [node, parentTransform] = stack.back();
			stack.pop_back();

			aiMatrix4x4 transform = parentTransform * node->mTransformation;

			for (unsigned int i = 0; i < node->mNumMeshes; ++i) {
				const aiMesh* mesh = scene->mMeshes[node->mMeshes[i]];
				for (unsigned int v = 0; v < mesh->mNumVertices; ++v) {
					aiVector3D p = transform * mesh->mVertices[v];
					boundsMin.x = (std::min)(boundsMin.x, p.x);
					boundsMin.y = (std::min)(boundsMin.y, p.y);
					boundsMin.z = (std::min)(boundsMin.z, p.z);
					boundsMax.x = (std::max)(boundsMax.x, p.x);
					boundsMax.y = (std::max)(boundsMax.y, p.y);
					boundsMax.z = (std::max)(boundsMax.z, p.z);
					hasAny = true;
				}
			}

			for (unsigned int c = 0; c < node->mNumChildren; ++c) {
				stack.push_back({ node->mChildren[c], transform });
			}
		}

		if (hasAny) {
			std::printf("\nbounds (バインドポーズ, ワールド空間):\n");
			std::printf("  min  %.3f, %.3f, %.3f\n", boundsMin.x, boundsMin.y, boundsMin.z);
			std::printf("  max  %.3f, %.3f, %.3f\n", boundsMax.x, boundsMax.y, boundsMax.z);
			std::printf("  size %.3f x %.3f x %.3f  (幅 x 高さ x 奥行き)\n",
				boundsMax.x - boundsMin.x, boundsMax.y - boundsMin.y, boundsMax.z - boundsMin.z);
			std::printf("  中心の高さ %.3f  ... Character の centerHeight の目安\n",
				(boundsMin.y + boundsMax.y) * 0.5f);
			std::printf("  最下点の高さ %.3f  ... 0でなければ root が地面から離れている\n", boundsMin.y);
		}
	}

	std::printf("\nanimations: %u\n", scene->mNumAnimations);
	for (unsigned int i = 0; i < scene->mNumAnimations; ++i) {
		const aiAnimation* anim = scene->mAnimations[i];
		std::printf("  [%u] \"%s\"  %.3f sec  channels %u\n", i, anim->mName.C_Str(),
			anim->mTicksPerSecond > 0.0 ? float(anim->mDuration / anim->mTicksPerSecond) : 0.0f,
			anim->mNumChannels);
	}

	return 0;
}
