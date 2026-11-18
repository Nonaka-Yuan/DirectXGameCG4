// Model の布のシミュレーション。Model.cpp から担当ごとに分けたもの（クラスは同じ）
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
	// 作る
	//=============================================================================


	// ===== 布を作る =====
	std::unique_ptr<Model> Model::CreateCloth(const Vector2& size, uint32_t div, uint32_t textureHandle) {
		std::unique_ptr<Model> model = std::make_unique<Model>();
		if (textureHandle == 0) {
			uint32_t defaultTextureHandle = TextureManager::GetInstance()->Load(EngineAsset("resources/white1x1.png"));
			model->InitializeCloth(size, div, defaultTextureHandle);
		} else {
			model->InitializeCloth(size, div, textureHandle);
		}
		return model;
	}

	// ===== 布の質点とバネを並べる =====
	void Model::InitializeCloth(const Vector2& size, uint32_t div, uint32_t textureHandle) {
		textureHandle_ = textureHandle;
		clothDiv_ = div;
		isSimpleCape_ = false;

		clothPoints_.clear();
		clothConstraints_.clear();

		// --- 1. 各質点の初期グリッド配置（一番上の行は重み0.0で完全固定） ---
		for (uint32_t y = 0; y <= div; ++y) {
			for (uint32_t x = 0; x <= div; ++x) {
				ClothPoint p;
				p.pos = { (x / (float)div - 0.5f) * size.x, (0.5f - y / (float)div) * size.y, 0.0f };
				p.pre_pos = p.pos;
				p.weight = (y == 0) ? 0.0f : 1.0f;
				clothPoints_.push_back(p);
			}
		}

		// --- 2. 制約（バネ）を接続するラムダ関数 ---
		auto AddConstraint = [&](int x, int y, int offsetX, int offsetY, ConstraintType type) {
			int targetX = x + offsetX;
			int targetY = y + offsetY;
			if (targetX >= 0 && targetX <= (int)div && targetY >= 0 && targetY <= (int)div) {
				ClothConstraint c;
				c.p1_index = y * (div + 1) + x;
				c.p2_index = targetY * (div + 1) + targetX;
				MyMath::Vector3 diff = clothPoints_[c.p1_index].pos - clothPoints_[c.p2_index].pos;
				c.rest_length = Length(diff);
				c.type = type;
				clothConstraints_.push_back(c);
			}
			};

		// --- 3. 構成バネ、せん断バネ、曲げバネをグリッド全体に網羅 ---
		// 構成＝上下左右の隣（伸び縮み）、せん断＝斜めの隣（ゆがみ）、曲げ＝1つ飛ばしの隣（折れ曲がり）
		for (int y = 0; y <= (int)div; ++y) {
			for (int x = 0; x <= (int)div; ++x) {
				AddConstraint(x, y, -1, 0, ConstraintType::kStructural);
				AddConstraint(x, y, 0, -1, ConstraintType::kStructural);
				AddConstraint(x, y, -1, -1, ConstraintType::kShear);
				AddConstraint(x, y, 1, -1, ConstraintType::kShear);
				AddConstraint(x, y, -2, 0, ConstraintType::kBending);
				AddConstraint(x, y, 0, -2, ConstraintType::kBending);
			}
		}

		// --- 4. リソース生成とマテリアルの初期化 ---
		vertexCount = div * div * 6;
		// 布の頂点は毎更新で書き直すので CPU 側に持ち、描く直前にそのフレームのリングへ写す（DrawBound）
		clothVertices_.assign(vertexCount, VertexData{});
		vertexBufferView.SizeInBytes = sizeof(VertexData) * vertexCount;
		vertexBufferView.StrideInBytes = sizeof(VertexData);

		materialData = materialConstant.Data();
		materialData->color = { 1.0f, 1.0f, 1.0f, 1.0f };
		materialData->lightingMode = static_cast<int32_t>(LightingMode::kHalfLambert);
		materialData->shininess = 32.0f;
		UpdateUVTransform();
		static uint32_t defaultEnvironmentTextureHandle =
			TextureManager::GetInstance()->Load(DefaultEnvironmentMapPath());
		environmentTextureHandle_ = defaultEnvironmentTextureHandle;
		defaultObjectColor_ = std::make_unique<ObjectColor>();
		defaultObjectColor_->Initialize();

		// 初回頂点ビルド
		UpdateCloth(0.0f, { 0.0f, 0.0f, 0.0f });
	}

	// ===== 簡易マントを作る =====
	std::unique_ptr<Model> Model::CreateSimpleCape(const Vector2& size, uint32_t div, uint32_t textureHandle) {
		std::unique_ptr<Model> model = std::make_unique<Model>();
		if (textureHandle == 0) {
			uint32_t defaultTextureHandle = TextureManager::GetInstance()->Load(EngineAsset("resources/white1x1.png"));
			model->InitializeSimpleCape(size, div, defaultTextureHandle);
		} else {
			model->InitializeSimpleCape(size, div, textureHandle);
		}
		return model;
	}

	// ===== 簡易マントの質点と縦のバネを並べる =====
	void Model::InitializeSimpleCape(const Vector2& size, uint32_t div, uint32_t textureHandle) {
		textureHandle_ = textureHandle;
		clothDiv_ = div;
		isSimpleCape_ = true; // フラグをオン

		clothPoints_.clear();
		clothConstraints_.clear();

		// --- 1. 質点の生成（位置関係は従来のグリッドと同じ） ---
		for (uint32_t y = 0; y <= div; ++y) {
			for (uint32_t x = 0; x <= div; ++x) {
				ClothPoint p;
				p.pos = { (x / (float)div - 0.5f) * size.x, (0.5f - y / (float)div) * size.y, 0.0f };
				p.pre_pos = p.pos;
				// 一番上の行 (y == 0) は固定（肩や首に固定）
				p.weight = (y == 0) ? 0.0f : 1.0f;
				clothPoints_.push_back(p);
			}
		}

		// --- 2. 制約（バネ）の生成：【縦方向のバネのみ】追加する ---
		for (uint32_t y = 0; y < div; ++y) {
			for (uint32_t x = 0; x <= div; ++x) {
				ClothConstraint c;
				c.p1_index = y * (div + 1) + x;       // 上の点
				c.p2_index = (y + 1) * (div + 1) + x; // 下の点

				MyMath::Vector3 diff = clothPoints_[c.p1_index].pos - clothPoints_[c.p2_index].pos;
				c.rest_length = Length(diff);
				c.type = ConstraintType::kStructural; // 縦の構造維持のみ
				clothConstraints_.push_back(c);
			}
		}

		// --- 3. 描画用リソース生成処理 ---
		vertexCount = div * div * 6;
		// 布の頂点は毎更新で書き直すので CPU 側に持ち、描く直前にそのフレームのリングへ写す（DrawBound）
		clothVertices_.assign(vertexCount, VertexData{});
		vertexBufferView.SizeInBytes = sizeof(VertexData) * vertexCount;
		vertexBufferView.StrideInBytes = sizeof(VertexData);

		materialData = materialConstant.Data();
		materialData->color = { 1.0f, 1.0f, 1.0f, 1.0f };
		materialData->lightingMode = static_cast<int32_t>(LightingMode::kHalfLambert);
		materialData->shininess = 32.0f;
		UpdateUVTransform();

		defaultObjectColor_ = std::make_unique<ObjectColor>();
		defaultObjectColor_->Initialize();

		UpdateCloth(0.0f, { 0.0f, 0.0f, 0.0f });
	}

	//=============================================================================
	// 更新（シミュレーション）
	//=============================================================================


	// ===== 布を動かす（Verlet の質量バネ） =====
	void Model::UpdateCloth(float dt, const Vector3& gravity, const ClothWindField* windField, const std::function<void(MyMath::Vector3&)>& collisionResolver) {
		// PBD方式が指定されている場合はそちらへ分岐
		if (clothParams_.simType == ClothSimType::kPBD) {
			UpdateClothPBD(dt, gravity, windField, collisionResolver);
			return;
		}

		// --- 速度ベルレ（Verlet質量バネ）方式の実装 ---
		if (dt > 0.0f) {
			clothTotalTime_ += dt;

			float subDt = dt / static_cast<float>(clothParams_.subSteps);

			for (int step = 0; step < clothParams_.subSteps; ++step) {
				// 外力（重力・風力）と空気抵抗による位置更新
				for (uint32_t y = 0; y <= clothDiv_; ++y) {
					for (uint32_t x = 0; x <= clothDiv_; ++x) {
						int index = y * (clothDiv_ + 1) + x;
						auto& p = clothPoints_[index];

						if (p.weight == 0.0f) continue;

						Vector3 force = gravity;

						// 風力計算
						if (windField && windField->isActive) {
							if (p.pos.x >= windField->area.min.x && p.pos.x <= windField->area.max.x &&
								p.pos.y >= windField->area.min.y && p.pos.y <= windField->area.max.y &&
								p.pos.z >= windField->area.min.z && p.pos.z <= windField->area.max.z) {

								float dirLen = Length(windField->direction);
								if (dirLen > 0.001f) {
									Vector3 windDir = windField->direction / dirLen;

									Vector3 p_right = (x < clothDiv_) ? clothPoints_[index + 1].pos : p.pos;
									Vector3 p_left = (x > 0) ? clothPoints_[index - 1].pos : p.pos;
									Vector3 p_down = (y < clothDiv_) ? clothPoints_[index + (clothDiv_ + 1)].pos : p.pos;
									Vector3 p_up = (y > 0) ? clothPoints_[index - (clothDiv_ + 1)].pos : p.pos;

									Vector3 v_hor = p_right - p_left;
									Vector3 v_ver = p_up - p_down;
									Vector3 normal = { 0.0f, 0.0f, -1.0f };
									if (Length(v_hor) > 0.001f && Length(v_ver) > 0.001f) {
										normal = Normalize(Cross(v_hor, v_ver));
									}

									float noise = std::sin(clothTotalTime_ * windField->frequency + p.pos.x * 2.0f + p.pos.y * 2.0f);
									float currentStrength = windField->baseStrength + windField->gustiness * noise;

									float drag = std::abs(Dot(normal, windDir));

									Vector3 windForce = windDir * (currentStrength /** drag*/);
									force += windForce;
								}
							}
						}

						// ベルレ積分
						// 速度は持たず「今の位置 − 前の位置」から求める。新しい位置 = 今 + その差 × 減衰 + 力 × dt²
						Vector3 v =(p.pos - p.pre_pos) * clothParams_.damping;
						p.pre_pos = p.pos;
						p.pos += v + force * (subDt * subDt);
					}
				}

				// リラクゼーション（バネ制約の反復補正演算）
				for (int i = 0; i < clothParams_.relaxationCount; ++i) {
					for (auto& c : clothConstraints_) {
						ClothPoint& p1 = clothPoints_[c.p1_index];
						ClothPoint& p2 = clothPoints_[c.p2_index];

						Vector3 diff = p2.pos - p1.pos;
						float dist = MyMath::Length(diff);
						if (dist == 0.0f) continue;

						float offset = dist - c.rest_length;
						Vector3 dir = diff / dist;

						float totalWeight = p1.weight + p2.weight;
						if (totalWeight == 0.0f) continue;

						bool isStretch = offset > 0.0f;
						float stiffness = 1.0f;

						switch (c.type) {
						case ConstraintType::kStructural:
							stiffness = isStretch ? clothParams_.structuralStretch : clothParams_.structuralCompress;
							break;
						case ConstraintType::kShear:
							stiffness = isStretch ? clothParams_.shearStretch : clothParams_.shearCompress;
							break;
						case ConstraintType::kBending:
							stiffness = isStretch ? clothParams_.bendingStretch : clothParams_.bendingCompress;
							break;
						}

						stiffness *= clothParams_.stiffnessBase;

						Vector3 correction = dir * (offset * stiffness);

						if (p1.weight > 0.0f) p1.pos += correction * (p1.weight / totalWeight);
						if (p2.weight > 0.0f) p2.pos -= correction * (p2.weight / totalWeight);
					}

					// 外部コリジョン解決
					if (collisionResolver) {
						for (auto& p : clothPoints_) {
							if (p.weight == 0.0f) continue;
							collisionResolver(p.pos);
						}
					}
				}

				// --- 簡易マント(Simple Cape)モード時の横方向のブレンド処理 ---
				if (isSimpleCape_ && clothParams_.horizontalBlend > 0.0f) {
					for (uint32_t y = 1; y <= clothDiv_; ++y) {
						for (uint32_t x = 0; x <= clothDiv_; ++x) {
							int index = y * (clothDiv_ + 1) + x;
							if (clothPoints_[index].weight == 0.0f) continue;

							// 左右の隣接ノードへXZ軸のみブレンドして形状の広がりを制御
							Vector3& currentPos = clothPoints_[index].pos;
							Vector3 neighborSum = { 0.0f, 0.0f, 0.0f };
							float count = 0.0f;

							if (x > 0) {
								neighborSum += clothPoints_[index - 1].pos;
								count += 1.0f;
							}
							if (x < clothDiv_) {
								neighborSum += clothPoints_[index + 1].pos;
								count += 1.0f;
							}

							if (count > 0.0f) {
								Vector3 targetPos = neighborSum / count;
								currentPos.x = currentPos.x + (targetPos.x - currentPos.x) * clothParams_.horizontalBlend;
								currentPos.z = currentPos.z + (targetPos.z - currentPos.z) * clothParams_.horizontalBlend;
							}
						}
					}
				}
			}
		}

		// --- 頂点を作り直す ---
		// 計算された質点座標から描画用の三角形頂点バッファを再構築する
		VertexData* mapped = clothVertices_.data();

		int index = 0;
		for (uint32_t y = 0; y < clothDiv_; ++y) {
			for (uint32_t x = 0; x < clothDiv_; ++x) {
				int i0 = y * (clothDiv_ + 1) + x;
				int i1 = y * (clothDiv_ + 1) + (x + 1);
				int i2 = (y + 1) * (clothDiv_ + 1) + x;
				int i3 = (y + 1) * (clothDiv_ + 1) + (x + 1);

				auto setVertex = [&](int mappedIdx, int pointIdx, float u, float v) {
					mapped[mappedIdx].position = { clothPoints_[pointIdx].pos.x, clothPoints_[pointIdx].pos.y, clothPoints_[pointIdx].pos.z, 1.0f };
					mapped[mappedIdx].texcoord = { u, v };
					};

				float u0 = x / (float)clothDiv_, v0 = y / (float)clothDiv_;
				float u1 = (x + 1) / (float)clothDiv_, v1 = y / (float)clothDiv_;
				float u2 = x / (float)clothDiv_, v2 = (y + 1) / (float)clothDiv_;
				float u3 = (x + 1) / (float)clothDiv_, v3 = (y + 1) / (float)clothDiv_;

				setVertex(index++, i0, u0, v0);
				setVertex(index++, i1, u1, v1);
				setVertex(index++, i2, u2, v2);

				setVertex(index++, i1, u1, v1);
				setVertex(index++, i3, u3, v3);
				setVertex(index++, i2, u2, v2);
			}
		}

		// --- 面の法線 ---
		// 面法線の自動再計算
		for (uint32_t i = 0; i < vertexCount; i += 3) {
			Vector3 v0 = { mapped[i].position.x, mapped[i].position.y, mapped[i].position.z };
			Vector3 v1 = { mapped[i + 1].position.x, mapped[i + 1].position.y, mapped[i + 1].position.z };
			Vector3 v2 = { mapped[i + 2].position.x, mapped[i + 2].position.y, mapped[i + 2].position.z };

			Vector3 normal = Normalize(Cross(v1 - v0, v2 - v0));

			mapped[i].normal = normal;
			mapped[i + 1].normal = normal;
			mapped[i + 2].normal = normal;
		}
	}

	// ===== 布を動かす（PBD：位置の制約を解いてから速度を求める） =====
	void Model::UpdateClothPBD(float dt, const Vector3& gravity, const ClothWindField* windField,
		const std::function<void(Vector3&)>& collisionResolver) {

		if (dt > 0.0f) {
			clothTotalTime_ += dt;
			float subDt = dt / static_cast<float>(clothParams_.subSteps);

			for (int step = 0; step < clothParams_.subSteps; ++step) {

				// --- Step 1: 外力を速度に加算 → 速度を減衰 → 予測位置を計算 ---
				for (uint32_t y = 0; y <= clothDiv_; ++y) {
					for (uint32_t x = 0; x <= clothDiv_; ++x) {
						int index = y * (clothDiv_ + 1) + x;
						auto& p = clothPoints_[index];
						if (p.weight == 0.0f) continue;

						Vector3 force = gravity;

						// 風力計算
						if (windField && windField->isActive) {
							if (p.pos.x >= windField->area.min.x && p.pos.x <= windField->area.max.x &&
								p.pos.y >= windField->area.min.y && p.pos.y <= windField->area.max.y &&
								p.pos.z >= windField->area.min.z && p.pos.z <= windField->area.max.z) {

								float dirLen = Length(windField->direction);
								if (dirLen > 0.001f) {
									Vector3 windDir = windField->direction / dirLen;

									Vector3 p_right = (x < clothDiv_) ? clothPoints_[index + 1].pos : p.pos;
									Vector3 p_left = (x > 0) ? clothPoints_[index - 1].pos : p.pos;
									Vector3 p_down = (y < clothDiv_) ? clothPoints_[index + (clothDiv_ + 1)].pos : p.pos;
									Vector3 p_up = (y > 0) ? clothPoints_[index - (clothDiv_ + 1)].pos : p.pos;

									Vector3 v_hor = p_right - p_left;
									Vector3 v_ver = p_up - p_down;
									Vector3 normal = { 0.0f, 0.0f, -1.0f };
									if (Length(v_hor) > 0.001f && Length(v_ver) > 0.001f) {
										normal = Normalize(Cross(v_hor, v_ver));
									}

									float noise = std::sin(clothTotalTime_ * windField->frequency + p.pos.x * 2.0f + p.pos.y * 2.0f);
									float currentStrength = windField->baseStrength + windField->gustiness * noise;
									float drag = std::abs(Dot(normal, windDir));
									force += windDir * (currentStrength * drag);
								}
							}
						}

						// 速度に直接外力を乗算
						p.velocity += force * subDt;
						p.velocity = p.velocity * clothParams_.damping;

						// 予測位置を計算。制約射影前に位置をpre_posに退避
						p.pre_pos = p.pos;
						p.pos += p.velocity * subDt;
					}
				}

				// --- Step 2: 距離制約を反復的に射影 ---
				for (int i = 0; i < clothParams_.relaxationCount; ++i) {
					for (auto& c : clothConstraints_) {
						ClothPoint& p1 = clothPoints_[c.p1_index];
						ClothPoint& p2 = clothPoints_[c.p2_index];

						Vector3 diff = p2.pos - p1.pos;
						float dist = MyMath::Length(diff);
						if (dist == 0.0f) continue;

						float offset = dist - c.rest_length;
						Vector3 dir = diff / dist;

						float totalWeight = p1.weight + p2.weight;
						if (totalWeight == 0.0f) continue;

						bool isStretch = offset > 0.0f;
						float stiffness = 1.0f;
						switch (c.type) {
						case ConstraintType::kStructural:
							stiffness = isStretch ? clothParams_.structuralStretch : clothParams_.structuralCompress; break;
						case ConstraintType::kShear:
							stiffness = isStretch ? clothParams_.shearStretch : clothParams_.shearCompress; break;
						case ConstraintType::kBending:
							stiffness = isStretch ? clothParams_.bendingStretch : clothParams_.bendingCompress; break;
						}
						stiffness *= clothParams_.stiffnessBase;

						Vector3 correction = dir * (offset * stiffness);
						if (p1.weight > 0.0f) p1.pos += correction * (p1.weight / totalWeight);
						if (p2.weight > 0.0f) p2.pos -= correction * (p2.weight / totalWeight);
					}

					if (collisionResolver) {
						for (auto& p : clothPoints_) {
							if (p.weight == 0.0f) continue;
							collisionResolver(p.pos);
						}
					}
				}

				// --- Step 3: 制約射影後の位置変化から速度を再計算（PBDの核心） ---
				for (auto& p : clothPoints_) {
					if (p.weight == 0.0f) continue;
					p.velocity = (p.pos - p.pre_pos) / subDt;
				}

				// --- 簡易マントモードの横方向ブレンド ---
				if (isSimpleCape_ && clothParams_.horizontalBlend > 0.0f) {
					for (uint32_t y = 1; y <= clothDiv_; ++y) {
						for (uint32_t x = 0; x <= clothDiv_; ++x) {
							int index = y * (clothDiv_ + 1) + x;
							if (clothPoints_[index].weight == 0.0f) continue;

							Vector3& currentPos = clothPoints_[index].pos;
							Vector3 neighborSum = { 0.0f, 0.0f, 0.0f };
							float count = 0.0f;

							if (x > 0) { neighborSum += clothPoints_[index - 1].pos; count += 1.0f; }
							if (x < clothDiv_) { neighborSum += clothPoints_[index + 1].pos; count += 1.0f; }

							if (count > 0.0f) {
								Vector3 targetPos = neighborSum / count;
								currentPos.x += (targetPos.x - currentPos.x) * clothParams_.horizontalBlend;
								currentPos.z += (targetPos.z - currentPos.z) * clothParams_.horizontalBlend;
							}
						}
					}
				}
			}
		}

		// --- 頂点バッファの更新 ---
		VertexData* mapped = clothVertices_.data();

		int index = 0;
		for (uint32_t y = 0; y < clothDiv_; ++y) {
			for (uint32_t x = 0; x < clothDiv_; ++x) {
				int i0 = y * (clothDiv_ + 1) + x;
				int i1 = y * (clothDiv_ + 1) + (x + 1);
				int i2 = (y + 1) * (clothDiv_ + 1) + x;
				int i3 = (y + 1) * (clothDiv_ + 1) + (x + 1);

				auto setVertex = [&](int mappedIdx, int pointIdx, float u, float v) {
					mapped[mappedIdx].position = { clothPoints_[pointIdx].pos.x, clothPoints_[pointIdx].pos.y, clothPoints_[pointIdx].pos.z, 1.0f };
					mapped[mappedIdx].texcoord = { u, v };
					};

				float u0 = x / (float)clothDiv_, v0 = y / (float)clothDiv_;
				float u1 = (x + 1) / (float)clothDiv_, v1 = y / (float)clothDiv_;
				float u2 = x / (float)clothDiv_, v2 = (y + 1) / (float)clothDiv_;
				float u3 = (x + 1) / (float)clothDiv_, v3 = (y + 1) / (float)clothDiv_;

				setVertex(index++, i0, u0, v0); setVertex(index++, i1, u1, v1); setVertex(index++, i2, u2, v2);
				setVertex(index++, i1, u1, v1); setVertex(index++, i3, u3, v3); setVertex(index++, i2, u2, v2);
			}
		}

		// --- 面の法線 ---
		for (uint32_t i = 0; i < vertexCount; i += 3) {
			Vector3 v0 = { mapped[i].position.x, mapped[i].position.y, mapped[i].position.z };
			Vector3 v1 = { mapped[i + 1].position.x, mapped[i + 1].position.y, mapped[i + 1].position.z };
			Vector3 v2 = { mapped[i + 2].position.x, mapped[i + 2].position.y, mapped[i + 2].position.z };

			Vector3 normal = Normalize(Cross(v1 - v0, v2 - v0));
			mapped[i].normal = normal;
			mapped[i + 1].normal = normal;
			mapped[i + 2].normal = normal;
		}
	}

	//=============================================================================
	// デバッグ表示
	//=============================================================================


	// ===== バネを種類ごとの色の線で描く =====
	void Model::DrawWireframe(const WorldTransform& worldTransform, bool drawStructural, bool drawShear, bool drawBending) {
		auto primitiveDrawer = PrimitiveDrawer::GetInstance();

		// ローカル座標をワールド座標へ変換するラムダ関数
		auto TransformPosition = [](const MyMath::Vector3& v, const MyMath::Matrix4x4& m) {
			MyMath::Vector3 result;
			result.x = v.x * m.m[0][0] + v.y * m.m[1][0] + v.z * m.m[2][0] + m.m[3][0];
			result.y = v.x * m.m[0][1] + v.y * m.m[1][1] + v.z * m.m[2][1] + m.m[3][1];
			result.z = v.x * m.m[0][2] + v.y * m.m[1][2] + v.z * m.m[2][2] + m.m[3][2];
			return result;
			};

		// 制約の種類（Structural / Shear / Bending）に応じて色を切り替えてデバッグ線を描画
		for (const auto& c : clothConstraints_) {
			MyMath::Vector4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
			bool shouldDraw = false;

			if (c.type == ConstraintType::kStructural && drawStructural) {
				color = { 1.0f, 1.0f, 1.0f, 1.0f };
				shouldDraw = true;
			} else if (c.type == ConstraintType::kShear && drawShear) {
				color = { 1.0f, 1.0f, 0.0f, 1.0f };
				shouldDraw = true;
			} else if (c.type == ConstraintType::kBending && drawBending) {
				color = { 0.0f, 1.0f, 1.0f, 1.0f };
				shouldDraw = true;
			}

			if (shouldDraw) {
				MyMath::Vector3 p1_world = TransformPosition(clothPoints_[c.p1_index].pos, worldTransform.matWorld_);
				MyMath::Vector3 p2_world = TransformPosition(clothPoints_[c.p2_index].pos, worldTransform.matWorld_);

				primitiveDrawer->DrawLine3d(p1_world, p2_world, color);
			}
		}
	}

}
