#include "Particle2D.h"

#include <cassert>
#include <algorithm>

#include "base/GraphicsDevice.h"
#include "Base/FrameTimer.h"
#include "3D/PrimitiveDrawer.h"
#include "Graphics/TextureManager.h"
#include "Physics/CollisionFunction.h"

using namespace MyMath;

namespace EwanEngine {

	//=============================================================================
	// 作る・壊す
	//=============================================================================


	// ===== 壊す =====
	Particle2D::~Particle2D() {
		// 返す物は無い。インスタンスの配列（instancing_）は PerFrameBuffer が壊れるときに、
		// GPU が使い終わってから手放す（ReleaseAfterGpu / FreeSrvIndex）
		if (GraphicsDevice* graphicsDevice = GraphicsDevice::GetInstance()) {
			// インスタンスの配列（instancing_）は自分で GPU が使い終わってから手放す
		}
	}

	// ===== 作って初期化する =====
	std::unique_ptr<Particle2D> Particle2D::Create(uint32_t textureHandle) {
		auto particle = std::make_unique<Particle2D>();
		particle->Initialize(textureHandle);
		return particle;
	}

	// ===== 粒の入れ物と GPU の入れ物を作る =====
	void Particle2D::Initialize(uint32_t textureHandle) {
		textureHandle_ = textureHandle;

		// 最大発生数分のパーティクルメモリをあらかじめ確保・初期化
		particles_.assign(maxInstanceCount_, Particle{});

		// DirectX12の描画バッファおよびシェーダーリソースビュー(SRV)の生成
		CreateVertexResource();
		CreateIndexResource();
		CreateMaterialResource();
		CreateInstancingResource();
		CreateInstancingSRV();

		// オブジェクトカラー管理クラスの初期化
		objectColor_ = std::make_unique<ObjectColor>();
		objectColor_->Initialize();
	}

	//=============================================================================
	// GPU の入れ物を作る
	//=============================================================================


	// ===== 板ポリの頂点を作る =====
	void Particle2D::CreateVertexResource() {
		auto* graphicsDevice = GraphicsDevice::GetInstance();

		// 頂点バッファの生成とビュー(VBV)の設定
		vertexResource_ = graphicsDevice->CreateBufferResource(sizeof(VertexData) * vertexCount_);
		vertexBufferView_.BufferLocation = vertexResource_->GetGPUVirtualAddress();
		vertexBufferView_.SizeInBytes = sizeof(VertexData) * vertexCount_;
		vertexBufferView_.StrideInBytes = sizeof(VertexData);

		// 頂点バッファをマップして板ポリゴンのローカル座標とUV座標を書き込み
		VertexData* vertexData = nullptr;
		vertexResource_->Map(0, nullptr, reinterpret_cast<void**>(&vertexData));

		// 左上
		vertexData[0].position = { -0.5f,  0.5f, 0.0f, 1.0f };
		vertexData[0].texcoord = { 0.0f, 1.0f };

		// 左下
		vertexData[1].position = { -0.5f, -0.5f, 0.0f, 1.0f };
		vertexData[1].texcoord = { 0.0f, 0.0f };

		// 右上
		vertexData[2].position = { 0.5f,  0.5f, 0.0f, 1.0f };
		vertexData[2].texcoord = { 1.0f, 1.0f };

		// 右下
		vertexData[3].position = { 0.5f, -0.5f, 0.0f, 1.0f };
		vertexData[3].texcoord = { 1.0f, 0.0f };

		vertexResource_->Unmap(0, nullptr);
	}

	// ===== 板ポリの頂点の番号を作る =====
	void Particle2D::CreateIndexResource() {
		auto* graphicsDevice = GraphicsDevice::GetInstance();

		// インデックスバッファの生成とビュー(IBV)の設定
		indexResource_ = graphicsDevice->CreateBufferResource(sizeof(uint32_t) * indexCount_);
		indexBufferView_.BufferLocation = indexResource_->GetGPUVirtualAddress();
		indexBufferView_.SizeInBytes = sizeof(uint32_t) * indexCount_;
		indexBufferView_.Format = DXGI_FORMAT_R32_UINT;

		// インデックスデータをマップして三角形2枚分の組み合わせを書き込み(時計回り)
		uint32_t* indexData = nullptr;
		indexResource_->Map(0, nullptr, reinterpret_cast<void**>(&indexData));

		// 1枚目の三角形
		indexData[0] = 0;
		indexData[1] = 1;
		indexData[2] = 2;

		// 2枚目の三角形
		indexData[3] = 1;
		indexData[4] = 3;
		indexData[5] = 2;

		indexResource_->Unmap(0, nullptr);
	}

	// ===== 見た目の値の初期値 =====
	void Particle2D::CreateMaterialResource() {
		auto* graphicsDevice = GraphicsDevice::GetInstance();

		// マテリアル用定数バッファの生成と初期化
		// 専用の定数バッファは持たない。CPU 側の値を、描くときにそのフレームのリングへ写す（FrameConstant）
		materialData_ = materialConstant_.Data();

		// 初期値として白色かつ単位行列のUVトランスフォームを設定
		materialData_->color = { 1.0f, 1.0f, 1.0f, 1.0f };
		materialData_->uvTransform = MakeIdentity4x4();
	}

	// ===== インスタンスの配列を作る =====
	void Particle2D::CreateInstancingResource() {
		auto* graphicsDevice = GraphicsDevice::GetInstance();

		// 構造化バッファ(Structured Buffer)用のインスタンシングリソースを生成
		// 毎フレーム書き直すので、フレームの数だけ複製を持つ（GPU が前のフレームの分を読んでいる間に上書きしない）
		instancing_.Create(sizeof(TransformationMatrix) * maxInstanceCount_);
		instancingData_ = instancing_.As<TransformationMatrix>();

		// 全インスタンスの初期行列を単位行列、カラーを白色でリセット
		for (uint32_t i = 0; i < maxInstanceCount_; ++i) {
			instancingData_[i].WVP = MakeIdentity4x4();
			instancingData_[i].color = { 1.0f, 1.0f, 1.0f, 1.0f };
		}
	}

	// ===== インスタンスの配列を読む窓（SRV）を作る =====
	void Particle2D::CreateInstancingSRV() {
		auto* graphicsDevice = GraphicsDevice::GetInstance();

		// SRVヒープからインデックスを確保し、インスタンシング用のバッファSRVを作成
		instancing_.CreateStructuredSrv(maxInstanceCount_, sizeof(TransformationMatrix));

		// GPU側のディスクリプタハンドルを取得してキャッシュ
		(void)graphicsDevice;
	}

	//=============================================================================
	// 設定
	//=============================================================================


	// ===== 基準の色から少しずらした色 =====
	Vector4 Particle2D::GetRandomColorInRange(const Vector4& center, float range) {
		// RGBAの各値を 0.0 ～ 1.0 の範囲に収めるためのローカルラムダ式
		auto Clamp = [](float val) { return (std::max)(0.0f, (std::min)(1.0f, val)); };

		// 基準色(center)に対して、指定された範囲(range)内でRGBをランダムにブレさせる
		return {
			Clamp(center.x + (distColor_(mt_) * 2.0f - 1.0f) * range),
			Clamp(center.y + (distColor_(mt_) * 2.0f - 1.0f) * range),
			Clamp(center.z + (distColor_(mt_) * 2.0f - 1.0f) * range),
			center.w // アルファ値はばらつきの対象外とし、固定にする
		};
	}

	// ===== 同時に出せる数を変える =====
	void Particle2D::SetMaxInstanceCount(uint32_t count) {
		// 0が指定された場合はクラッシュ防止のために1に補正
		maxInstanceCount_ = (count == 0) ? 1u : count;
		particles_.assign(maxInstanceCount_, Particle{});

		// すでに初期化済みの場合は、新しい最大数に合わせてGPUリソースを再生成
		if (materialData_ != nullptr) {
			CreateInstancingResource();
			CreateInstancingSRV();
		}
	}

	// ===== 範囲の中の粒に加速度を足す =====
	void Particle2D::ApplyAccelerationField(const AccelerationField& field) {
		for (auto& particle : particles_) {
			if (!particle.isActive) continue;

			// パーティクルの現在座標がフィールドのAABB(境界ボックス)内にあるか判定
			if (CollisionFunction::IsCollisionAABBToPoint(field.area, particle.position)) {
				// 範囲内であればフィールドの加速度を速度に加算(風や重力などの表現)
				particle.velocity += field.acceleration;
			}
		}
	}

	//=============================================================================
	// デバッグの線
	//=============================================================================


	// ===== 発生位置に十字を描く =====
	void Particle2D::DrawDebugEmitter(const Emitter& emitter) {
		auto* drawer = PrimitiveDrawer::GetInstance();
		Vector3 pos = emitter.position;

		// エミッターの位置を分かりやすくするために、XYZ軸方向の短い線（クロスヘア）を描画
		float size = 0.5f;
		Vector4 colorRed = { 1.0f, 0.0f, 0.0f, 1.0f };   // X軸のカラー
		Vector4 colorGreen = { 0.0f, 1.0f, 0.0f, 1.0f }; // Y軸のカラー
		Vector4 colorBlue = { 0.0f, 0.0f, 1.0f, 1.0f };  // Z軸のカラー

		// 各軸に対応するデバッグ用の線分を描画
		drawer->DrawLine3d({ pos.x - size, pos.y, pos.z }, { pos.x + size, pos.y, pos.z }, colorRed);
		drawer->DrawLine3d({ pos.x, pos.y - size, pos.z }, { pos.x, pos.y + size, pos.z }, colorGreen);
		drawer->DrawLine3d({ pos.x, pos.y, pos.z - size }, { pos.x, pos.y, pos.z + size }, colorBlue);
	}

	// ===== 加速度の範囲と向きを描く =====
	void Particle2D::DrawDebugAccelerationField(const AccelerationField& field) {
		auto* drawer = PrimitiveDrawer::GetInstance();
		Vector3 min = field.area.min;
		Vector3 max = field.area.max;

		// フィールドの範囲を黄色のワイヤーフレームで描画
		Vector4 color = { 1.0f, 1.0f, 0.0f, 1.0f };

		// 1. 底面 (Bottom face) の4辺を描画
		drawer->DrawLine3d({ min.x, min.y, min.z }, { max.x, min.y, min.z }, color);
		drawer->DrawLine3d({ max.x, min.y, min.z }, { max.x, min.y, max.z }, color);
		drawer->DrawLine3d({ max.x, min.y, max.z }, { min.x, min.y, max.z }, color);
		drawer->DrawLine3d({ min.x, min.y, max.z }, { min.x, min.y, min.z }, color);

		// 2. 天面 (Top face) の4辺を描画
		drawer->DrawLine3d({ min.x, max.y, min.z }, { max.x, max.y, min.z }, color);
		drawer->DrawLine3d({ max.x, max.y, min.z }, { max.x, max.y, max.z }, color);
		drawer->DrawLine3d({ max.x, max.y, max.z }, { min.x, max.y, max.z }, color);
		drawer->DrawLine3d({ min.x, max.y, max.z }, { min.x, max.y, min.z }, color);

		// 3. 底面と天面を繋ぐ縦の接続線 (Vertical lines) 4本を描画
		drawer->DrawLine3d({ min.x, min.y, min.z }, { min.x, max.y, min.z }, color);
		drawer->DrawLine3d({ max.x, min.y, min.z }, { max.x, max.y, min.z }, color);
		drawer->DrawLine3d({ max.x, min.y, max.z }, { max.x, max.y, max.z }, color);
		drawer->DrawLine3d({ min.x, min.y, max.z }, { min.x, max.y, max.z }, color);

		// 4. 加速度の方向を示す線を中央から生やす処理
		Vector3 center = {
			(min.x + max.x) * 0.5f,
			(min.y + max.y) * 0.5f,
			(min.z + max.z) * 0.5f
		};
		// 加速度の大きさに応じて線の長さを調整（10.0fの倍率で可視化）
		Vector3 accEnd = center + field.acceleration * 10.0f;
		Vector4 accColor = { 1.0f, 0.5f, 0.0f, 1.0f }; // 方向線は目立つオレンジ色
		drawer->DrawLine3d(center, accEnd, accColor);
	}

	//=============================================================================
	// 粒を出す・消す
	//=============================================================================


	// ===== 空いている粒を1つ出す =====
	void Particle2D::EmitParticle(const Vector3& position, const Vector3& velocity, const Vector2& scale, float rotation, float rotationSpeed, int lifeFrames, const Vector4& color, EasingType easingType) {
		// パーティクルプールから非アクティブな(空いている)要素を探索
		for (auto& p : particles_) {
			if (!p.isActive) {
				// パラメータを書き込んでアクティブ化
				p.position = position;
				p.velocity = velocity;
				p.scale = scale;
				p.rotation = rotation;
				p.rotationSpeed = rotationSpeed;
				p.lifeFrames = (std::max)(1, lifeFrames);
				p.ageFrames = 0; // 経過フレームをリセット
				p.color = color;
				p.easingType = easingType;
				p.isActive = true;
				break; // 1つ生成したらループを抜ける
			}
		}
	}

	// ===== 2D の粒を1つ出す =====
	void Particle2D::Emit2D(const Vector2& position, const Vector2& velocity, const Vector2& scale, int lifeFrames, const Vector4& color) {
		// 2D座標をZ=0の3Dベクトルに変換して単発生成関数を呼び出し
		EmitParticle(
			{ position.x, position.y, 0.0f },
			{ velocity.x, velocity.y, 0.0f },
			scale, 0.0f, 0.0f, lifeFrames, color
		);
	}

	// ===== 3D の粒を1つ出す =====
	void Particle2D::Emit3D(const Vector3& position, const Vector3& velocity, const Vector2& scale, int lifeFrames, const Vector4& color) {
		// 回転なしのパラメータで3D空間用のパーティクルを単発生成
		EmitParticle(
			position, velocity, scale, 0.0f, 0.0f, lifeFrames, color
		);
	}

	// ===== 発生源から決まった間隔で出す =====
	void Particle2D::UpdateEmitter(Emitter& emitter) {
		// 決めたフレーム数ごとに出す（整数で数えるので、何フレーム目に出るかがぶれない）
		if (++emitter.frameCounter >= (std::max)(1, emitter.intervalFrames)) {
			emitter.frameCounter = 0;

			// --- 範囲から値を選ぶ道具 ---
			// 指定範囲のランダムなfloatを返すラムダ式
			auto GetRandomFloat = [this](float minVal, float maxVal) {
				return minVal + distColor_(mt_) * (maxVal - minVal);
				};

			// 各種ベクトルの最小・最大値間をランダム補間するラムダ式群
			auto GetRandomVector3 = [&](const Vector3& minVec, const Vector3& maxVec) -> Vector3 {
				return {
					GetRandomFloat(minVec.x, maxVec.x),
					GetRandomFloat(minVec.y, maxVec.y),
					GetRandomFloat(minVec.z, maxVec.z)
				};
				};

			auto GetRandomVector2 = [&](const Vector2& minVec, const Vector2& maxVec) -> Vector2 {
				return {
					GetRandomFloat(minVec.x, maxVec.x),
					GetRandomFloat(minVec.y, maxVec.y)
				};
				};

			auto GetRandomVector4 = [&](const Vector4& minVec, const Vector4& maxVec) -> Vector4 {
				return {
					GetRandomFloat(minVec.x, maxVec.x),
					GetRandomFloat(minVec.y, maxVec.y),
					GetRandomFloat(minVec.z, maxVec.z),
					GetRandomFloat(minVec.w, maxVec.w)
				};
				};

			// --- count 個出す ---
			// エミッターで指定された個数(count)分、ランダムなパラメータで連続生成
			for (uint32_t i = 0; i < emitter.count; ++i) {
				Vector3 velocity = GetRandomVector3(emitter.minVelocity, emitter.maxVelocity);
				Vector2 scale = GetRandomVector2(emitter.minScale, emitter.maxScale);
				float rotation = GetRandomFloat(emitter.minRotation, emitter.maxRotation);
				float rotSpeed = GetRandomFloat(emitter.minRotationSpeed, emitter.maxRotationSpeed);
				// 寿命はフレーム数。最小〜最大の間を一様に（両端を含む）
				const int lifeSpan = (std::max)(0, emitter.maxLifeFrames - emitter.minLifeFrames);
				const int lifeFrames = emitter.minLifeFrames + (std::min)(lifeSpan, static_cast<int>(distColor_(mt_) * static_cast<float>(lifeSpan + 1)));
				Vector4 color = GetRandomVector4(emitter.minColor, emitter.maxColor);

				EmitParticle(
					emitter.position,
					velocity,
					scale,
					rotation,
					rotSpeed,
					lifeFrames,
					color,
					emitter.easingType
				);
			}
		}
	}

	// ===== 出ている粒を全部消す =====
	void Particle2D::Clear() {
		// 全パーティクルのフラグを非アクティブにして一括消去
		for (auto& p : particles_) {
			p.isActive = false;
		}
	}

	//=============================================================================
	// 色
	//=============================================================================


	// ===== 全体の色を ObjectColor で決める =====
	void Particle2D::SetColor(const EwanEngine::ObjectColor& objectColor) {
		if (!objectColor_) {
			objectColor_ = std::make_unique<ObjectColor>();
			objectColor_->Initialize();
		}
		objectColor_->SetColor(objectColor.GetColor());

		// マテリアルの定数バッファデータ側にも即座にカラーを同期
		if (materialData_) {
			materialData_->color = objectColor_->GetColor();
		}
	}

	// ===== 全体の色を RGBA で決める =====
	void Particle2D::SetColor(const MyMath::Vector4& color) {
		if (!objectColor_) {
			objectColor_ = std::make_unique<ObjectColor>();
			objectColor_->Initialize();
		}
		objectColor_->SetColor(color);

		// マテリアルの定数バッファデータ側にも即座にカラーを同期
		if (materialData_) {
			materialData_->color = color;
		}
	}

	//=============================================================================
	// 更新
	//=============================================================================


	// ===== 粒を1フレーム進める =====
	void Particle2D::Update() {
		for (auto& p : particles_) {
			if (!p.isActive) {
				continue;
			}

			// 経過はフレームで数える（秒の float を足し続けると、何フレーム目に消えるかがぶれる）
			++p.ageFrames;

			// 寿命を迎えたパーティクルは非アクティブ化してスキップ
			if (p.ageFrames >= p.lifeFrames) {
				p.isActive = false;
				continue;
			}

			// イージングを利用したアルファフェードアウトの計算
			const float t = static_cast<float>(p.ageFrames) / static_cast<float>(p.lifeFrames);
			float alphaRate = CalculateEasing(t, p.easingType);
			p.color.w = 1.0f - alphaRate; // 時間経過とともに透明化していく

			// 速度と回転速度は「1フレームあたり」
			p.position += p.velocity;
			p.rotation += p.rotationSpeed;
		}

		// 定数バッファ等の定型データをマテリアルへ同期
		UpdateMaterialData();
	}

	// ===== 見た目の値を戻す =====
	void Particle2D::UpdateMaterialData() {
		if (materialData_ == nullptr) {
			return;
		}

		// UVトランスフォーム行列を単位行列でリセット(テクスチャの等倍表示)
		materialData_->uvTransform = MakeIdentity4x4();
	}

	//=============================================================================
	// 行列とインスタンスの配列
	//=============================================================================


	// ===== 2D のワールド行列 =====
	MyMath::Matrix4x4 Particle2D::MakeWorldMatrix(const Particle& particle) const {
		// 2D描画用のSRT(スケール・回転・平行移動)行列を作成して乗算合成
		Matrix4x4 scale = MakeScaleMatrix(Vector3(particle.scale.x, particle.scale.y, 1.0f));
		Matrix4x4 rotate = MakeRotateZMatrix(particle.rotation);
		Matrix4x4 translate = MakeTranslateMatrix(Vector3(particle.position.x, particle.position.y, 0.0f));
		return Multiply(scale, Multiply(rotate, translate));
	}

	// ===== 粒1つの WVP 行列（2D か 3D ビルボード） =====
	MyMath::Matrix4x4 Particle2D::MakeWVP(const Particle& particle, const Camera& camera) const {

		// 1. スケール行列の作成
		Matrix4x4 matScale = MakeScaleMatrix({ particle.scale.x, particle.scale.y, 1.0f });

		// 2. パーティクルのZ軸回転行列の作成
		Matrix4x4 matRotate = MakeRotateZMatrix(particle.rotation);

		// 3. 平行移動行列の作成
		Matrix4x4 matTranslate = MakeTranslateMatrix(particle.position);

		if (spaceMode_ == ParticleSpace::k3D_Billboard) {
			// --- 3Dビルボードモードの行列計算 ---
			// カメラのビュー行列の回転成分を反転（転置）させてビルボード行列を構築
			Matrix4x4 matBillboard = MakeIdentity4x4();
			matBillboard.m[0][0] = camera.matView.m[0][0];
			matBillboard.m[0][1] = camera.matView.m[1][0];
			matBillboard.m[0][2] = camera.matView.m[2][0];

			matBillboard.m[1][0] = camera.matView.m[0][1];
			matBillboard.m[1][1] = camera.matView.m[1][1];
			matBillboard.m[1][2] = camera.matView.m[2][1];

			matBillboard.m[2][0] = camera.matView.m[0][2];
			matBillboard.m[2][1] = camera.matView.m[1][2];
			matBillboard.m[2][2] = camera.matView.m[2][2];

			// ワールド行列 = スケール * ビルボード回転 * 平行移動 の順で合成
			Matrix4x4 matWorld = Multiply(matScale, Multiply(matRotate, Multiply(matBillboard, matTranslate)));

			// WVP = World * View * Projection 行列を計算して返す
			Matrix4x4 matWVP = Multiply(matWorld, Multiply(camera.matView, camera.matProjection));
			return matWVP;

		} else {
			// --- 2Dモードの行列計算 ---
			// ビュー行列は単位行列とし、プロジェクション行列には正射影(Orthographic)行列を適用
			Matrix4x4 world = MakeWorldMatrix(particle);
			Matrix4x4 view = MakeIdentity4x4();
			Matrix4x4 projection = MakeOrthographicMatrix(0.0f, 0.0f, 1280.0f, 720.0f, 0.0f, 1.0f);
			return Multiply(world, Multiply(view, projection));
		}
	}

	// ===== 生きている粒をインスタンスの配列に詰める =====
	void Particle2D::UpdateInstancingData(const Camera& camera) {
		// 今のフレームの複製に書く
		instancingData_ = instancing_.As<TransformationMatrix>();
		uint32_t writeIndex = 0;

		// アクティブなパーティクルのみ抽出し、VRAM転送用のインスタンシング構造体配列へデータを詰める
		for (const auto& p : particles_) {
			if (!p.isActive) {
				continue;
			}
			// 最大発生数を超えて書き込まないように安全ガード
			if (writeIndex >= maxInstanceCount_) {
				break;
			}

			// 空間モードに応じたWVP行列とカラーを転送データに格納
			instancingData_[writeIndex].WVP = MakeWVP(p, camera);
			instancingData_[writeIndex].color = p.color;
			++writeIndex;
		}

		// 後半のループで writeIndex がダミー充填で増える前に、今回描画するアクティブ数を保存する
		activeInstanceCount_ = writeIndex;

		// バッファ内の残りの余剰領域は、バグ抑止のために単位行列と白色カラーの初期値で埋める
		for (; writeIndex < maxInstanceCount_; ++writeIndex) {
			instancingData_[writeIndex].WVP = MakeIdentity4x4();
			instancingData_[writeIndex].color = { 1.0f, 1.0f, 1.0f, 1.0f };
		}
	}

	// ===== 経過の割合をイージングで曲げる =====
	float Particle2D::CalculateEasing(float t, EasingType type) {
		// 指定されたイージングタイプに応じた時間補間率の計算
		switch (type) {
		case EasingType::EaseIn:  return t * t;                          // 2次関数で徐々に加速
		case EasingType::EaseOut: return 1.0f - (1.0f - t) * (1.0f - t); // 2次関数で徐々に減速
		case EasingType::Linear:  return t;                              // 等速直線補間
		default: return t;
		}
	}

	//=============================================================================
	// 描画
	//=============================================================================


	// ===== 生きている粒をまとめて描く =====
	void Particle2D::Draw(const Camera& camera) {
		// 最新のカメラ情報を基にインスタンシングバッファを構築
		UpdateInstancingData(camera);

		// 現在画面上にアクティブなパーティクルが1つも無ければ描画をスキップ
		if (activeInstanceCount_ == 0) {
			return;
		}

		auto* commandList = GraphicsDevice::GetInstance()->GetCommandList();

		// --- パイプラインと頂点 ---
		// パイプライン状態(ルートシグネチャ、グラフィックスパイプライン)の設定
		commandList->SetGraphicsRootSignature(
			GraphicsPipeline::GetInstance()->GetRootSignature(PipelineType::kParticle2D)
		);
		commandList->SetPipelineState(
			GraphicsPipeline::GetInstance()->GetPipelineState(PipelineType::kParticle2D, blendMode_)
		);

		// トポロジ(プリミティブトポロジ)と頂点/インデックスバッファビューの設定
		commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		commandList->IASetVertexBuffers(0, 1, &vertexBufferView_);
		commandList->IASetIndexBuffer(&indexBufferView_);

		// --- シェーダに渡す物 ---
		// 各種パラメータ（ルートパラメータ）の関連付け
		// RootParameterIndex 0: マテリアル定数バッファ
		commandList->SetGraphicsRootConstantBufferView(0, materialConstant_.GpuAddress());
		// RootParameterIndex 1: インスタンシング用の構造化バッファSRV表
		commandList->SetGraphicsRootDescriptorTable(1, instancing_.SrvGpu());

		// RootParameterIndex 2: 使用するテクスチャのGPUハンドル
		D3D12_GPU_DESCRIPTOR_HANDLE textureHandle = TextureManager::GetInstance()->GetSrvHandleGPU(textureHandle_);
		commandList->SetGraphicsRootDescriptorTable(2, textureHandle);

		// --- 描く ---
		// DirectX12のインスタンシング描画命令を発行
		commandList->DrawIndexedInstanced(indexCount_, activeInstanceCount_, 0, 0, 0);
	}
}