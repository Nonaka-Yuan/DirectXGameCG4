#include "Systems.h"
#include "Components.h"
#include "SkyComponent.h"
#include "World.h"
#include "3D/Camera.h"
#include "3D/DirectionalLight.h"
#include "3D/Model.h"
#include "3D/ObjectColor.h"
#include "3D/PrimitiveDrawer.h"
#include "EditorView.h"
#include "3D/WorldTransform.h"
#include "Base/AssetPath.h"
#include "Base/DirectXCommon.h"
#include "Base/Logger.h"
#include "Graphics/GraphicsPipeline.h"
#include "Graphics/RaytracingScene.h"
#include "Graphics/RenderQueue.h"
#include <algorithm>
#include <filesystem>
#include <numbers>
#include <unordered_set>

using MyMath::Vector3;

namespace EwanEngine {

	// ---------------- Transform ----------------

	namespace {
		/// <summary>親を先に計算してから自分。`done` に入っているものは今回もう計算済み</summary>
		void UpdateTransform(World& world, Entity& entity, TransformComponent& transform,
			std::unordered_set<EntityId>& done, std::unordered_set<EntityId>& visiting) {
			if (done.contains(entity.GetId())) { return; }
			// 親子が輪になっていたら、そこで切って親なし扱いにする（無限再帰を防ぐ）
			if (!visiting.insert(entity.GetId()).second) { return; }

			// 親は名前で書いてある。前回見つけた番号がまだ同じ名前なら探し直さない
			const TransformComponent* parentTransform = nullptr;
			if (!transform.parent.empty()) {
				Entity* parent = world.Find(transform.runtime.parentId);
				if (!parent || parent->GetName() != transform.parent) {
					parent = world.FindByName(transform.parent);
				}
				transform.runtime.parentId = parent ? parent->GetId() : kInvalidEntity;
				if (parent && parent != &entity) {
					if (TransformComponent* p = parent->Get<TransformComponent>()) {
						UpdateTransform(world, *parent, *p, done, visiting);
						if (p->runtime.computed) { parentTransform = p; }
					}
				}
			}

			// 子のワールド = 自分のローカル × 親のワールド（行ベクトルの流儀）
			const MyMath::Matrix4x4 local = MyMath::MakeAffineMatrix(transform.scale, transform.rotation, transform.position);
			transform.runtime.world = parentTransform ? MyMath::Multiply(local, parentTransform->runtime.world) : local;
			transform.runtime.computed = true;

			visiting.erase(entity.GetId());
			done.insert(entity.GetId());
		}
	}

	void TransformSystem::Update(World& world) {
		std::unordered_set<EntityId> done;
		std::unordered_set<EntityId> visiting;
		world.ForEach<TransformComponent>([&](Entity& entity, TransformComponent& transform) {
			UpdateTransform(world, entity, transform, done, visiting);
		});
	}

	// ---------------- Camera ----------------

	void CameraSystem::Update(World& world) {
		world.ForEach<TransformComponent, CameraComponent>(
			[&](Entity&, TransformComponent& transform, CameraComponent& camera) {
				if (!transform.runtime.computed) { camera.runtime.valid = false; return; }
				// 親に付いたカメラ（追いかけるカメラ）も動くよう、ワールド行列の逆をそのままビューにする
				camera.runtime.view = MyMath::Inverse(transform.runtime.world);
				camera.runtime.position = transform.GetWorldPosition();
				camera.runtime.valid = true;
			});
	}

	// ---------------- Render ----------------

	/// <summary>エンティティ1つぶんの描画用の分身。描画側の持ち物</summary>
	struct RenderSystem::Proxy {
		std::unique_ptr<Model> model;
		/// <summary>今読んであるもの。部品の model と違えば読み直す</summary>
		std::string loadedName;
		/// <summary>読んだファイルの場所（アニメーションも同じファイルから引く）</summary>
		std::string directory;
		std::string file;
		WorldTransform transform;
		ObjectColor color;
		MyMath::Vector4 sentColor = { -1.0f, -1.0f, -1.0f, -1.0f };
		/// <summary>モデルを囲む箱（モデルのローカル）。エディタのクリックで初めて要るときに作る</summary>
		const ModelData* boundsSource = nullptr;
		MyMath::AABB bounds{};
	};

	/// <summary>カメラと光の GPU 側</summary>
	struct RenderSystem::GpuState {
		Camera camera;
		DirectionalLight light;
		/// <summary>影の光線を当てる木（BLAS / TLAS）。DXR 1.1 が使えなければ何も作らない</summary>
		RaytracingScene raytracing;
		bool reportedRaytracing = false;
	};

	namespace {
		/// <summary>ProceduralSky.PS.hlsl の SkyParams と同じ並び（16 バイトずつ）。**片方を変えたらもう片方も**</summary>
		struct SkyParams {
			MyMath::Matrix4x4 inverseViewProjection;
			Vector3 cameraPosition; int32_t mode;
			Vector3 sunDirection; float sunIntensity;
			Vector3 sunColor; float sunCosRadius;
			Vector3 zenithColor; float exposure;
			Vector3 horizonColor; float cloudCoverage;
			Vector3 groundColor; float cloudHeight;
			MyMath::Vector2 cloudOffset; float cloudScale; float cloudDensity;
			Vector3 cloudColor; int32_t cloudsEnabled;
		};
		static_assert(sizeof(SkyParams) == 64 + 16 * 8, "SkyParams の並びが HLSL とずれています");

		Vector3 Mul(const Vector3& a, const Vector3& b) { return { a.x * b.x, a.y * b.y, a.z * b.z }; }
		Vector3 Mix(const Vector3& a, const Vector3& b, float t) { return a + (b - a) * t; }
		float Saturate(float v) { return (std::clamp)(v, 0.0f, 1.0f); }

		/// <summary>
		/// 太陽の高さで、光が通る大気の量から光の色を作る（大気のとき）。真昼で白、低いと赤く、沈むと 0。
		/// 空のシェーダの散乱と同じ係数の比（青ほど散って減る）を、軽い式で近づけたもの
		/// </summary>
		Vector3 SunTransmittance(float sunY) {
			const float airMass = 1.0f / (std::max)(sunY + 0.15f, 0.05f);
			const Vector3 k = { 0.06f, 0.14f, 0.33f };
			const float above = Saturate(sunY * 12.0f + 0.5f);
			return Vector3{ std::exp(-k.x * (airMass - 1.0f)), std::exp(-k.y * (airMass - 1.0f)), std::exp(-k.z * (airMass - 1.0f)) } * above;
		}

		/// <summary>空からの環境光（上の面）と地面からの照り返し（下の面）。空の見た目に合わせる</summary>
		void SkyAmbient(const SkyComponent& sky, float sunY, Vector3& outSky, Vector3& outGround) {
			if (sky.IsGradient()) {
				outSky = Mix(sky.horizonColor, sky.zenithColor, 0.5f);
				outGround = sky.groundColor;
			} else {
				// 昼は青い空の光、夕方は橙、夜はほとんど暗い
				const float day = Saturate(sunY * 3.0f + 0.1f);
				const Vector3 night = { 0.015f, 0.02f, 0.04f };
				const Vector3 noon = { 0.32f, 0.45f, 0.7f };
				const Vector3 dusk = { 0.45f, 0.3f, 0.25f };
				outSky = Mix(night, Mix(dusk, noon, Saturate(sunY * 4.0f)), day);
				outGround = Mul(outSky, Vector3{ 0.45f, 0.42f, 0.38f });
			}
			outSky = outSky * sky.ambientIntensity;
			outGround = outGround * sky.ambientIntensity;
		}
	}

	namespace {
		/// <summary>"engine:cube" → エンジンの resources/cube/cube.obj、"Name" → ゲームの resources/Name/Name.glb か .obj</summary>
		std::unique_ptr<Model> LoadModelByName(const std::string& name, std::string& outDirectory, std::string& outFile) {
			constexpr std::string_view kEnginePrefix = "engine:";
			if (name.starts_with(kEnginePrefix)) {
				const std::string base = name.substr(kEnginePrefix.size());
				const std::string dir = EngineAsset("resources/" + base);
				for (const char* ext : { ".obj", ".glb", ".gltf" }) {
					if (std::filesystem::exists(dir + "/" + base + ext)) {
						outDirectory = dir;
						outFile = base + ext;
						return Model::CreateFromFile(dir, base + ext);
					}
				}
				return nullptr;
			}
			const std::string dir = "resources/" + name;
			for (const char* ext : { ".glb", ".gltf", ".obj" }) {
				if (std::filesystem::exists(dir + "/" + name + ext)) {
					outDirectory = dir;
					outFile = name + ext;
					return Model::CreateFromFile(dir, name + ext);
				}
			}
			return nullptr;
		}

		BlendMode ParseBlend(const std::string& name) {
			if (name == "none") { return BlendMode::kNone; }
			if (name == "add") { return BlendMode::kAdd; }
			if (name == "subtract") { return BlendMode::kSubtract; }
			if (name == "multiply") { return BlendMode::kMultiply; }
			if (name == "screen") { return BlendMode::kScreen; }
			return BlendMode::kNormal;
		}
	}

	RenderSystem::RenderSystem() = default;
	RenderSystem::~RenderSystem() {
		// シーンの読み直しやスクリプトの入れ替えで壊されるとき、前のフレームはまだ GPU が描いているかもしれない。
		// 分身とカメラ・光は GPU が使い終わってから捨てる
		DirectXCommon* dx = DirectXCommon::GetInstance();
		for (auto& [id, proxy] : proxies_) { dx->DeferDelete(std::move(proxy)); }
		dx->DeferDelete(std::move(gpu_));
	}

	void RenderSystem::Update(World& world) {
		// 前のフレームはまだ GPU が描いているかもしれないので、分身やモデルはすぐ捨てずに DeferDelete に渡す
		std::unordered_set<EntityId> alive;
		world.ForEach<MeshRendererComponent>([&](Entity& entity, MeshRendererComponent& mesh) {
			alive.insert(entity.GetId());
			std::unique_ptr<Proxy>& proxy = proxies_[entity.GetId()];
			if (!proxy) {
				proxy = std::make_unique<Proxy>();
				proxy->transform.Initialize();
				proxy->color.Initialize();
			}
			if (proxy->loadedName != mesh.model) {
				// 読めなくても同じ名前で毎フレーム探し直さないよう、名前は覚えておく
				proxy->loadedName = mesh.model;
				DirectXCommon::GetInstance()->DeferDelete(std::move(proxy->model));
				proxy->model = LoadModelByName(mesh.model, proxy->directory, proxy->file);
				if (!proxy->model) {
					ReportProblem("[ECS] model not found: " + mesh.model + " (entity " + entity.GetName() + ")\n");
				}
			}
		});
		for (auto it = proxies_.begin(); it != proxies_.end();) {
			if (alive.contains(it->first)) { ++it; continue; }
			DirectXCommon::GetInstance()->DeferDelete(std::move(it->second));
			it = proxies_.erase(it);
		}

		// アニメーションの時間は、ロジックの更新1回につき1フレームぶん進める（描画の回数に左右されない）
		world.ForEach<MeshRendererComponent, AnimationComponent>([&](Entity& entity, MeshRendererComponent&, AnimationComponent& animation) {
			auto it = proxies_.find(entity.GetId());
			if (it == proxies_.end() || !it->second->model) { return; }
			Proxy& proxy = *it->second;
			// 同じクリップ・同じ再生方法なら何もしない（毎フレーム呼んでよい作りになっている）
			proxy.model->PlayAnimation(proxy.directory, proxy.file, animation.clip,
				animation.loop ? Model::AnimationPlayback::Loop : Model::AnimationPlayback::Once);
			proxy.model->SetAnimationSpeed(animation.speed);
			proxy.model->AdvanceAnimation();
		});

		// 雲を流す時間も、ロジックの更新1回につき1フレーム
		world.ForEach<SkyComponent>([&](Entity& entity, SkyComponent& sky) {
			++sky.runtime.frame;
			if (!sky.runtime.reported && sky.mode != "atmosphere" && sky.mode != "gradient") {
				sky.runtime.reported = true;
				ReportProblem("[ECS] Sky.mode must be \"atmosphere\" or \"gradient\": " + sky.mode + " (entity " + entity.GetName() + ")\n");
			}
		});

		if (!gpu_) {
			gpu_ = std::make_unique<GpuState>();
			gpu_->camera.Initialize();
			gpu_->light.Initialize(DirectXCommon::GetInstance()->GetDevice().Get());
		}
	}

	void RenderSystem::Draw(World& world) {
		if (!gpu_) { return; } // まだ一度も Update が回っていない（起動直後の1回目の描画）

		// --- カメラ: 最初の active なもの。射影は今の画面の縦横比で作る ---
		// エディタの Debug ビューなら、ゲームのカメラではなくエディタの自由なカメラで見る（部品の値は変えない）
		const CameraComponent* camera = nullptr;
		world.ForEach<CameraComponent>([&](Entity&, CameraComponent& c) {
			if (!camera && c.active && c.runtime.valid) { camera = &c; }
		});
		const bool debugView = EditorView::IsDebug();
		if (!camera && !debugView) { return; }
		EditorView::FreeCamera& free = EditorView::GetCamera();
		if (debugView && !free.initialized && camera) {
			// 初めて Debug ビューにしたときは、ゲームのカメラの所から始める
			EditorView::CopyFromWorld(MyMath::Inverse(camera->runtime.view), camera->fovDegrees);
		}
		DirectXCommon* dx = DirectXCommon::GetInstance();
		Camera& cam = gpu_->camera;
		constexpr float kDegToRad = std::numbers::pi_v<float> / 180.0f;
		cam.fovAngleY = (debugView ? free.fovDegrees : camera->fovDegrees) * kDegToRad;
		cam.nearZ = debugView ? free.nearZ : camera->nearZ;
		cam.farZ = debugView ? free.farZ : camera->farZ;
		cam.aspectRatio = dx->GetHeight() > 0 ? static_cast<float>(dx->GetWidth()) / static_cast<float>(dx->GetHeight()) : 16.0f / 9.0f;
		cam.matView = debugView ? EditorView::CameraView() : camera->runtime.view;
		cam.translation_ = debugView ? free.position : camera->runtime.position;
		cam.UpdateProjectionMatrix();
		cam.TransferMatrix();
		// クリックの光線とギズモは、いま描いたのと同じ行列を使う
		EditorView::SetLastMatrices(cam.matView, cam.matProjection);
		// デバッグの線（当たり判定の形など）も同じカメラで描く。線そのものはエンジンがゲームの描画のあとにまとめて描く
		PrimitiveDrawer::GetInstance()->SetViewProjection(MyMath::Multiply(cam.matView, cam.matProjection));

		// --- 光: 最初の1つ。無ければ既定の光 ---
		const DirectionalLightComponent* lightComponent = nullptr;
		world.ForEach<DirectionalLightComponent>([&](Entity&, DirectionalLightComponent& l) {
			if (!lightComponent) { lightComponent = &l; }
		});
		DirectionalLight& light = gpu_->light;
		light.data->color = lightComponent ? lightComponent->color : MyMath::Vector4{ 1.0f, 1.0f, 1.0f, 1.0f };
		light.data->direction = MyMath::Normalize(lightComponent ? lightComponent->direction : Vector3{ 0.3f, -1.0f, 0.5f });
		light.data->intensity = lightComponent ? lightComponent->intensity : 1.0f;
		light.data->ambientSky = {};
		light.data->ambientGround = {};
		light.data->shadowSoftness = (lightComponent ? lightComponent->shadowSoftness : 0.0f) * kDegToRad;
		light.data->shadowMode = 0;

		// --- 空: 最初の1つ。物より先に、画面全体へ描く（深さは見ない・書かない） ---
		const SkyComponent* sky = nullptr;
		world.ForEach<SkyComponent>([&](Entity&, SkyComponent& s) { if (!sky) { sky = &s; } });
		if (sky) {
			const Vector3 sunDir = light.data->direction * -1.0f; // 光が進む向きの逆に太陽がある
			if (!sky->IsGradient() && sky->tintSunLight) {
				// 夕方は太陽の光が大気を長く通るので赤く・弱くなる。空の見た目と光を合わせる
				const Vector3 t = SunTransmittance(sunDir.y);
				light.data->color = { light.data->color.x * t.x, light.data->color.y * t.y, light.data->color.z * t.z, light.data->color.w };
			}
			SkyAmbient(*sky, sunDir.y, light.data->ambientSky, light.data->ambientGround);

			const auto upload = dx->AllocateUpload(sizeof(SkyParams));
			SkyParams& p = *static_cast<SkyParams*>(upload.cpu);
			p.inverseViewProjection = MyMath::Inverse(MyMath::Multiply(cam.matView, cam.matProjection));
			p.cameraPosition = cam.translation_;
			p.mode = sky->IsGradient() ? 1 : 0;
			p.sunDirection = sunDir;
			p.sunIntensity = sky->sunIntensity;
			p.sunColor = sky->sunColor;
			p.sunCosRadius = std::cos(sky->sunSizeDegrees * kDegToRad);
			p.zenithColor = sky->zenithColor;
			p.exposure = sky->exposure;
			p.horizonColor = sky->horizonColor;
			p.cloudCoverage = Saturate(sky->cloudCoverage);
			p.groundColor = sky->groundColor;
			p.cloudHeight = sky->cloudHeight;
			// 小数の桁が足りなくならないよう、流れた量は 1 周（ノイズの模様には周期が無いので、十分大きい所）で折り返す
			const float frames = static_cast<float>(sky->runtime.frame % 1000000);
			p.cloudOffset = { std::fmod(sky->cloudWind.x * frames, 1000.0f), std::fmod(sky->cloudWind.y * frames, 1000.0f) };
			p.cloudScale = sky->cloudScale;
			p.cloudDensity = Saturate(sky->cloudDensity);
			p.cloudColor = sky->cloudColor;
			p.cloudsEnabled = sky->clouds ? 1 : 0;

			GraphicsPipeline* pipelines = GraphicsPipeline::GetInstance();
			ID3D12GraphicsCommandList* commandList = dx->GetCommandList();
			commandList->SetGraphicsRootSignature(pipelines->GetRootSignature("Sky"));
			commandList->SetPipelineState(pipelines->GetPipelineState("Sky", BlendMode::kNone));
			commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
			commandList->SetGraphicsRootConstantBufferView(0, upload.gpu);
			commandList->DrawInstanced(3, 1, 0, 0); // 画面を覆う大きな三角形1枚（頂点は VS が番号から作る）
		}

		// --- 集める。キーは「不透明/半透明 → パイプライン → 共有メッシュ → 深度」 ---
		struct Item {
			Proxy* proxy;
			const MyMath::Matrix4x4* world;
			const MeshRendererComponent* mesh;
		};
		RenderQueue<Item> queue;
		world.ForEach<TransformComponent, MeshRendererComponent>(
			[&](Entity& entity, TransformComponent& transform, MeshRendererComponent& mesh) {
				auto it = proxies_.find(entity.GetId());
				if (it == proxies_.end() || !it->second->model || !transform.runtime.computed) { return; }
				Proxy& proxy = *it->second;

				const BlendMode blend = ParseBlend(mesh.blend);
				proxy.model->SetBlendMode(blend);
				const bool transparent = mesh.color.w < 1.0f || (blend != BlendMode::kNone && blend != BlendMode::kNormal);
				const uint32_t pipeline = static_cast<uint32_t>(proxy.model->GetPipelineType()) * static_cast<uint32_t>(BlendMode::kCount)
					+ static_cast<uint32_t>(blend);
				auto [meshIt, added] = meshIds_.try_emplace(proxy.model->GetSharedResourceKey(), static_cast<uint32_t>(meshIds_.size()));
				// ビュー空間の Z（カメラからの奥行き）
				const Vector3 p = transform.GetWorldPosition();
				const auto& v = cam.matView.m;
				const float viewZ = p.x * v[0][2] + p.y * v[1][2] + p.z * v[2][2] + v[3][2];

				queue.Push(RenderQueue<Item>::MakeKey(transparent, pipeline, meshIt->second, viewZ, cam.farZ),
					Item{ &proxy, &transform.runtime.world, &mesh });
			});
		queue.Sort();

		// --- 描く前の準備をまとめて。行列を GPU へ送り、スキニングならコンピュートで頂点を変形する ---
		// コンピュートは PSO を差し替えるので、描き始める前に全部済ませる（途中に挟むと、まとめた PSO の設定が崩れる）
		for (const auto& entry : queue.Items()) {
			Proxy& proxy = *entry.payload.proxy;
			proxy.transform.matWorld_ = *entry.payload.world;
			proxy.model->PrepareDraw(proxy.transform);
		}

		// --- 影: 不透明な物だけで光線を当てる木を作る（半透明の物は影を落とさない） ---
		// スキニングの頂点は上の PrepareDraw で作り終えているので、その形で作れる
		D3D12_GPU_VIRTUAL_ADDRESS tlas = 0;
		const bool wantShadows = lightComponent && lightComponent->shadows;
		if (wantShadows && dx->IsRaytracingSupported()) {
			std::vector<RaytracingScene::Instance> instances;
			instances.reserve(queue.Items().size());
			for (const auto& entry : queue.Items()) {
				if (RenderQueue<Item>::IsTransparent(entry.key)) { continue; }
				instances.push_back({ entry.payload.proxy->model.get(), entry.payload.world });
			}
			tlas = gpu_->raytracing.Build(instances);
		}
		if (wantShadows && !gpu_->reportedRaytracing) {
			gpu_->reportedRaytracing = true;
			Log(std::string("[Render] shadows: ") + (tlas ? "ray traced (DXR 1.1 inline)" : "off (this GPU has no DXR 1.1)") + "\n");
		}
		light.data->shadowMode = tlas ? 1 : 0;
		Model::SetRaytracingScene(tlas);

		// --- 描く。パイプラインが変わった所だけ設定し直す ---
		Model::PreDraw();
		uint32_t boundPipeline = UINT32_MAX;
		int pipelineChanges = 0;
		for (const auto& entry : queue.Items()) {
			Proxy& proxy = *entry.payload.proxy;
			const uint32_t pipeline = RenderQueue<Item>::PipelineOf(entry.key);
			if (pipeline != boundPipeline) {
				proxy.model->BindPipeline();
				boundPipeline = pipeline;
				++pipelineChanges;
			}
			// 色を GPU へ送るのも描画側の仕事（Update は GPU を知らない）
			const MyMath::Vector4& c = entry.payload.mesh->color;
			const MyMath::Vector4& s = proxy.sentColor;
			if (c.x != s.x || c.y != s.y || c.z != s.z || c.w != s.w) {
				proxy.color.SetColor(c);
				proxy.sentColor = c;
			}
			proxy.model->SetDirectionalLight(&light);
			proxy.model->DrawBound(proxy.transform, cam, &proxy.color);
		}
		Model::PostDraw();
		Model::SetRaytracingScene(0);

		// 描いた数とパイプラインの設定し直しの回数が変わったときだけログに出す（画面を見ずに描けているか確かめる手がかり）
		const int drawn = static_cast<int>(queue.Items().size());
		if (drawn != lastDrawn_ || pipelineChanges != lastPipelineChanges_) {
			lastDrawn_ = drawn;
			lastPipelineChanges_ = pipelineChanges;
			Log("[Render] drawing " + std::to_string(drawn) + " mesh(es), " + std::to_string(pipelineChanges) + " pipeline bind(s)\n");
		}
	}

	// ---------------- エディタのクリックで選ぶ ----------------

	namespace {
		/// <summary>光線と箱（スラブ法）。当たれば入る所の t（始まりの中なら 0）</summary>
		bool RayBox(const Vector3& o, const Vector3& d, const MyMath::AABB& box, float& tEnter) {
			float tMin = 0.0f;
			float tMax = 1e30f;
			const float* origin = &o.x;
			const float* dir = &d.x;
			const float* lo = &box.min.x;
			const float* hi = &box.max.x;
			for (int i = 0; i < 3; ++i) {
				if (std::abs(dir[i]) < 1e-12f) {
					if (origin[i] < lo[i] || origin[i] > hi[i]) { return false; }
					continue;
				}
				float t1 = (lo[i] - origin[i]) / dir[i];
				float t2 = (hi[i] - origin[i]) / dir[i];
				if (t1 > t2) { std::swap(t1, t2); }
				tMin = (std::max)(tMin, t1);
				tMax = (std::min)(tMax, t2);
				if (tMin > tMax) { return false; }
			}
			tEnter = tMin;
			return true;
		}

		/// <summary>光線と三角形（Möller–Trumbore。裏からも当たる）。当たれば t</summary>
		bool RayTriangle(const Vector3& o, const Vector3& d, const Vector3& a, const Vector3& b, const Vector3& c, float& t) {
			const Vector3 e1 = b - a;
			const Vector3 e2 = c - a;
			const Vector3 p = MyMath::Cross(d, e2);
			const float det = MyMath::Dot(e1, p);
			if (std::abs(det) < 1e-12f) { return false; }
			const float inv = 1.0f / det;
			const Vector3 s = o - a;
			const float u = MyMath::Dot(s, p) * inv;
			if (u < 0.0f || u > 1.0f) { return false; }
			const Vector3 q = MyMath::Cross(s, e1);
			const float v = MyMath::Dot(d, q) * inv;
			if (v < 0.0f || u + v > 1.0f) { return false; }
			t = MyMath::Dot(e2, q) * inv;
			return t >= 0.0f;
		}

		Vector3 Position(const ModelData::VertexData& v) { return { v.position.x, v.position.y, v.position.z }; }

		MyMath::AABB ComputeBounds(const ModelData& data) {
			MyMath::AABB bounds = { Position(data.vertices[0]), Position(data.vertices[0]) };
			for (const auto& v : data.vertices) {
				const Vector3 p = Position(v);
				bounds.min = { (std::min)(bounds.min.x, p.x), (std::min)(bounds.min.y, p.y), (std::min)(bounds.min.z, p.z) };
				bounds.max = { (std::max)(bounds.max.x, p.x), (std::max)(bounds.max.y, p.y), (std::max)(bounds.max.z, p.z) };
			}
			return bounds;
		}
	}

	bool RenderSystem::GetLocalBounds(EntityId entity, MyMath::AABB& out) {
		auto it = proxies_.find(entity);
		if (it == proxies_.end() || !it->second->model) { return false; }
		Proxy& proxy = *it->second;
		const ModelData* data = proxy.model->GetModelData();
		if (!data || data->vertices.empty()) { return false; }
		// 囲む箱はモデルを読み直したときだけ作り直す
		if (proxy.boundsSource != data) {
			proxy.bounds = ComputeBounds(*data);
			proxy.boundsSource = data;
		}
		out = proxy.bounds;
		return true;
	}

	std::vector<RenderSystem::PickHit> RenderSystem::Pick(World& world, const Vector3& origin, const Vector3& direction) {
		std::vector<PickHit> hits;
		for (auto& [id, proxy] : proxies_) {
			Entity* entity = world.Find(id);
			const TransformComponent* transform = entity ? entity->Get<TransformComponent>() : nullptr;
			const ModelData* data = proxy->model ? proxy->model->GetModelData() : nullptr;
			MyMath::AABB bounds{};
			if (!transform || !transform->runtime.computed || !data || !GetLocalBounds(id, bounds)) { continue; }

			// 光線をモデルのローカルへ。向きは長さをそろえない（ローカルの t がそのままワールドの距離になる）
			const MyMath::Matrix4x4 toLocal = MyMath::Inverse(transform->runtime.world);
			const Vector3 o = MyMath::TransformVectorByMatrix(origin, toLocal);
			const Vector3 d = MyMath::TransformNormal(direction, toLocal);
			float tBox = 0.0f;
			if (!RayBox(o, d, bounds, tBox)) { continue; }

			float best = 1e30f;
			const auto& vertices = data->vertices;
			const auto& indices = data->indices;
			const size_t triangleCount = indices.empty() ? vertices.size() / 3 : indices.size() / 3;
			for (size_t i = 0; i < triangleCount; ++i) {
				const size_t i0 = indices.empty() ? i * 3 : indices[i * 3];
				const size_t i1 = indices.empty() ? i * 3 + 1 : indices[i * 3 + 1];
				const size_t i2 = indices.empty() ? i * 3 + 2 : indices[i * 3 + 2];
				if (i0 >= vertices.size() || i1 >= vertices.size() || i2 >= vertices.size()) { continue; }
				float t = 0.0f;
				if (RayTriangle(o, d, Position(vertices[i0]), Position(vertices[i1]), Position(vertices[i2]), t) && t < best) { best = t; }
			}
			if (best < 1e30f) { hits.push_back({ id, best }); }
		}
		std::sort(hits.begin(), hits.end(), [](const PickHit& a, const PickHit& b) { return a.distance < b.distance; });
		return hits;
	}
}
