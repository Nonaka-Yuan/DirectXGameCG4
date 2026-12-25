#include "Systems.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <functional>
#include <numbers>
#include <unordered_set>

#include "Components.h"
#include "Audio/GameAudio.h"
#include "Effects/EffectSystem.h"
#include "SkyComponent.h"
#include "World.h"
#include "UI/UIStates.h"
#include "3D/Camera.h"
#include "3D/DirectionalLight.h"
#include "3D/Model.h"
#include "3D/ObjectColor.h"
#include "3D/PrimitiveDrawer.h"
#include "EditorView.h"
#include "3D/WorldTransform.h"
#include "Base/AssetPath.h"
#include "Base/GraphicsDevice.h"
#include "Base/Logger.h"
#include "Framework/EngineContext.h"
#include "Graphics/GraphicsPipeline.h"
#include "Graphics/HdrPostProcess.h"
#include "Graphics/RaytracingScene.h"
#include "Graphics/SkyEnvironment.h"
#include "Graphics/RenderQueue.h"
#include "Graphics/SceneRenderTargets.h"
#include "Graphics/TextureManager.h"

using MyMath::Vector3;

namespace EwanEngine {

	//=============================================================================
	// Transform システム
	//=============================================================================


	namespace {
		// ===== 1つの Transform の行列を作る（親が先） =====
		/// <summary>親を先に計算してから自分。`done` に入っているものは今回もう計算済み</summary>
		void UpdateTransform(World& world, Entity& entity, TransformComponent& transform,
			std::unordered_set<EntityId>& done, std::unordered_set<EntityId>& visiting) {
			if (done.contains(entity.GetId())) { return; }
			// 親子が輪になっていたら、そこで切って親なし扱いにする（無限再帰を防ぐ）
			if (!visiting.insert(entity.GetId()).second) { return; }

			// --- 親を探して先に計算する ---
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

			// --- 自分のワールド行列 ---
			// 子のワールド = 自分のローカル × 親のワールド（行ベクトルの流儀）
			const MyMath::Matrix4x4 local = MyMath::MakeAffineMatrix(transform.scale, transform.rotation, transform.position);
			transform.runtime.world = parentTransform ? MyMath::Multiply(local, parentTransform->runtime.world) : local;
			transform.runtime.computed = true;

			visiting.erase(entity.GetId());
			done.insert(entity.GetId());
		}
	}

	// ===== 全部の Transform の行列を作る =====
	void TransformSystem::Update(World& world) {
		std::unordered_set<EntityId> done;
		std::unordered_set<EntityId> visiting;
		world.ForEach<TransformComponent>([&](Entity& entity, TransformComponent& transform) {
			UpdateTransform(world, entity, transform, done, visiting);
		});
	}

	//=============================================================================
	// Camera システム
	//=============================================================================


	// ===== 作る（揺れとブレンドを消す） =====
	CameraSystem::CameraSystem() {
		// 揺れとブレンドの様子は、シーンをまたいで残さない
		CameraRig::ClearShake();
		blendState_ = {};
	}

	// ===== 使うカメラを決めて見せる姿勢を作る =====
	void CameraSystem::Update(World& world) {
		const bool simulating = world.IsSimulating();
		// 追従はゲームの時間（スローで遅く・ヒットストップで止まる）、ブレンドと揺れは本当の時間（1 刻み）
		const float gameDt = world.Clock().DeltaTime();
		const float realDt = kFixedDeltaTime;
		const std::unordered_map<std::string, int> zones = CameraRig::ZonePriorities(world);

		// --- 1・2. 各カメラのなりたい姿勢とゾーンの優先度 ---
		// 1. 各カメラのなりたい姿勢（Transform か CameraFollow）。保存してある Transform は書き換えない
		struct Candidate {
			Entity* entity;
			CameraComponent* camera;
			CameraPose pose;
		};
		std::vector<Candidate> candidates;
		world.ForEach<TransformComponent, CameraComponent>(
			[&](Entity& entity, TransformComponent& transform, CameraComponent& camera) {
				camera.runtime.used = false;
				if (!transform.runtime.computed) { camera.runtime.valid = false; return; }
				// 親に付いたカメラも動くよう、ワールド行列から（伸び縮みは外す）
				CameraPose pose = CameraPose::FromWorld(transform.runtime.world, camera.fovDegrees);
				if (CameraFollowComponent* follow = entity.Get<CameraFollowComponent>()) {
					CameraPose followed;
					if (CameraRig::EvaluateFollow(world, entity, *follow, camera.fovDegrees, gameDt, simulating, followed)) { pose = followed; }
				}
				camera.runtime.view = MyMath::Inverse(pose.World());
				camera.runtime.position = pose.position;
				camera.runtime.fovDegrees = pose.fovDegrees;
				camera.runtime.valid = true;
				// 2. ゾーンに相手が入っていれば、そのゾーンの priority
				auto zone = zones.find(entity.GetName());
				camera.runtime.effectivePriority = zone != zones.end() ? zone->second : camera.priority;
				if (camera.active) { candidates.push_back({ &entity, &camera, pose }); }
			});

		// --- 3. 使うカメラを決めてブレンド ---
		// 3. 使うカメラ: priority のいちばん大きい物（同じなら先に並んでいる物）
		Candidate* winner = nullptr;
		for (Candidate& c : candidates) {
			if (!winner || c.camera->runtime.effectivePriority > winner->camera->runtime.effectivePriority) { winner = &c; }
		}
		if (!winner) {
			blendState_.used = kInvalidEntity;
			hasShown_ = false;
			return;
		}
		// 替わった: 替わった瞬間の見せる姿勢（写し）から、新しいカメラの今の姿勢へ（相手が動いていても崩れない）。
		// ブレンドの途中でまた替わっても、そのときの見せる姿勢から続ける
		if (winner->entity->GetId() != blendState_.used) {
			const bool canBlend = hasShown_ && blendState_.used != kInvalidEntity && winner->camera->blendSeconds > 0.0f;
			from_ = shown_;
			blendState_.used = winner->entity->GetId();
			blendState_.elapsed = 0.0f;
			blendState_.duration = canBlend ? winner->camera->blendSeconds : 0.0f;
			ease_ = winner->camera->blendEase;
		}
		CameraPose pose = winner->pose;
		if (blendState_.duration > 0.0f && blendState_.elapsed < blendState_.duration) {
			blendState_.elapsed = (std::min)(blendState_.elapsed + realDt, blendState_.duration);
			pose = CameraPose::Blend(from_, winner->pose, UIEase::Evaluate(ease_, blendState_.elapsed / blendState_.duration));
		}
		shown_ = pose;
		hasShown_ = true;

		// --- 4. 揺れ ---
		// 4. 揺れ（いちばん最後。どのカメラにも乗る）。カメラから見た向きでずらして回す
		MyMath::Vector3 offset, degrees;
		CameraRig::AdvanceShake(realDt, winner->camera->shakeMaxOffset, winner->camera->shakeMaxDegrees, offset, degrees);
		MyMath::Matrix4x4 shownWorld = pose.World();
		if (CameraRig::ShakeAmount() > 0.0f) {
			constexpr float kDegToRad = std::numbers::pi_v<float> / 180.0f;
			const MyMath::Matrix4x4 local = MyMath::Multiply(MyMath::Multiply(MyMath::MakeRotateZMatrix(degrees.z * kDegToRad), MyMath::MakeRotateXMatrix(degrees.x * kDegToRad)), MyMath::MakeRotateYMatrix(degrees.y * kDegToRad));
			shownWorld = MyMath::Multiply(local, shownWorld);
			shownWorld.m[3][0] += pose.right.x * offset.x + pose.up.x * offset.y + pose.forward.x * offset.z;
			shownWorld.m[3][1] += pose.right.y * offset.x + pose.up.y * offset.y + pose.forward.y * offset.z;
			shownWorld.m[3][2] += pose.right.z * offset.x + pose.up.z * offset.y + pose.forward.z * offset.z;
		}

		// --- 5. 見せる姿勢を書く ---
		// 5. 使うカメラに、見せる姿勢を書く（描画・カメラ基準の移動・C# が読む）
		CameraComponent& used = *winner->camera;
		used.runtime.view = MyMath::Inverse(shownWorld);
		used.runtime.position = { shownWorld.m[3][0], shownWorld.m[3][1], shownWorld.m[3][2] };
		used.runtime.fovDegrees = pose.fovDegrees;
		used.runtime.used = true;
	}

	//=============================================================================
	// Render システム: 内部の道具（視錐台・分身・空の光・モデルの名前）
	//=============================================================================


	namespace {
		// ===== 箱が視錐台の外か =====
		/// <summary>
		/// 視錐台カリング:モデルを囲む箱（ローカル）の 8 つの角を「ワールド × ビュー × 射影」で同次座標へ送り、
		/// 8 つとも同じ面の外にあれば画面に映らない（true）。
		/// </summary>
		/// <remarks>
		/// 面の判定（x &lt; -w など）は同次座標のままの1次式なので、カメラの後ろ（w が負）の角が混ざっても正しく判定できる。
		/// 面ごとに「全部が外」しか見ないので、角をまたいで外にある大きな物は残ることがある（描きすぎるだけで、消えはしない）。
		/// </remarks>
		bool OutsideFrustum(const MyMath::AABB& box, const MyMath::Matrix4x4& worldViewProjection) {
			const auto& m = worldViewProjection.m;
			// 6 つの面それぞれで、外にある角の数（D3D の射影: -w <= x, y <= w、0 <= z <= w）
			std::array<int, 6> outside = {};
			for (int i = 0; i < 8; ++i) {
				const float x = (i & 1) ? box.max.x : box.min.x;
				const float y = (i & 2) ? box.max.y : box.min.y;
				const float z = (i & 4) ? box.max.z : box.min.z;
				std::array<float, 4> c;
				for (int j = 0; j < 4; ++j) { c[j] = x * m[0][j] + y * m[1][j] + z * m[2][j] + m[3][j]; }
				if (c[0] < -c[3]) { ++outside[0]; }
				if (c[0] > c[3]) { ++outside[1]; }
				if (c[1] < -c[3]) { ++outside[2]; }
				if (c[1] > c[3]) { ++outside[3]; }
				if (c[2] < 0.0f) { ++outside[4]; }
				if (c[2] > c[3]) { ++outside[5]; }
			}
			for (int count : outside) {
				if (count == 8) { return true; }
			}
			return false;
		}
	}

	/// <summary>エンティティ1つぶんの描画用の分身。描画側の持ち物</summary>
	struct RenderSystem::Proxy {
		std::unique_ptr<Model> model;
		/// <summary>今読んであるもの。部品の model と違えば読み直す</summary>
		std::string loadedName;
		/// <summary>読んだときの InvalidateEcsModel の回数（ファイルを上書きしたら読み直す）</summary>
		uint32_t loadedGeneration = 0;
		/// <summary>読んだファイルの場所（アニメーションも同じファイルから引く）</summary>
		std::string directory;
		std::string file;
		/// <summary>イベントを見た所まで（クリップの名前と再生位置。替わったら頭から）</summary>
		std::string eventClip;
		float eventTime = -1.0f;
		std::string eventUpperClip;
		float eventUpperTime = -1.0f;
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
		/// <summary>PBR でテクスチャが無いときに渡す白（1x1）と、環境の立方体の絵（空を焼くまでは既定の絵）</summary>
		uint32_t whiteTexture = UINT32_MAX;
		uint32_t environmentTexture = UINT32_MAX;
		/// <summary>空を焼いた立方体の絵（PBR の映り込みと環境光）</summary>
		SkyEnvironment environment;
	};

	namespace {
		// ===== 成分ごとの掛け算 =====
		/// <summary>成分ごとの掛け算（空の光の色を作る小さな道具。SkyParams の並びは Graphics/SkyEnvironment.h の SkyShaderParams）</summary>
		Vector3 Mul(const Vector3& a, const Vector3& b) { return { a.x * b.x, a.y * b.y, a.z * b.z }; }

		// ===== 2つの色を混ぜる =====
		Vector3 Mix(const Vector3& a, const Vector3& b, float t) { return a + (b - a) * t; }

		// ===== 0〜1 に収める =====
		float Saturate(float v) { return (std::clamp)(v, 0.0f, 1.0f); }

		// ===== 太陽の光が大気を通った後の色 =====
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

		// ===== 空と地面からの環境光 =====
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
		// ===== 名前でモデルのファイルを探して読む =====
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

		// ===== 合成の名前 → 合成の種類 =====
		BlendMode ParseBlend(const std::string& name) {
			if (name == "none") { return BlendMode::kNone; }
			if (name == "add") { return BlendMode::kAdd; }
			if (name == "subtract") { return BlendMode::kSubtract; }
			if (name == "multiply") { return BlendMode::kMultiply; }
			if (name == "screen") { return BlendMode::kScreen; }
			return BlendMode::kNormal;
		}

		/// <summary>描き方（MeshRenderer の shading）ごとのパイプラインの名前。kShadingNames と同じ順。影ありの版は後ろに "RT"</summary>
		constexpr std::array kShadingPipelines = { "Pbr", "Toon", "Phong", "Unlit" };
		static_assert(std::size(kShadingPipelines) == std::size(kShadingNames), "kShadingNames と kShadingPipelines の数がずれています");
		constexpr uint32_t kShadingCount = static_cast<uint32_t>(std::size(kShadingNames));

		// ===== 描き方の名前 → 番号 =====
		/// <summary>shading の名前 → 番号（知らない名前は 0 = pbr。打ち間違いは Load が問題として出している）</summary>
		uint32_t ParseShading(const std::string& name) {
			for (uint32_t i = 0; i < kShadingCount; ++i) {
				if (name == kShadingNames[i]) { return i; }
			}
			return 0;
		}
	}

	//=============================================================================
	// モデルを名前で読む
	//=============================================================================


	// ===== MeshRenderer と同じ名前の決まりでモデルを読む =====
	std::unique_ptr<Model> LoadEcsModel(const std::string& name) {
		std::string directory;
		std::string file;
		return LoadModelByName(name, directory, file);
	}

	namespace {
		// ===== モデルの書き換えた回数の表 =====
		/// <summary>モデルの名前 → 書き換えた回数。分身は読んだときの回数と比べて、違えば読み直す</summary>
		std::unordered_map<std::string, uint32_t>& ModelGenerations() {
			static std::unordered_map<std::string, uint32_t> generations;
			return generations;
		}

		// ===== モデルの書き換えた回数 =====
		uint32_t ModelGeneration(const std::string& name) {
			const auto& generations = ModelGenerations();
			const auto it = generations.find(name);
			return it == generations.end() ? 0 : it->second;
		}
	}

	// ===== モデルのファイルを書き換えた（次の更新で読み直す） =====
	void InvalidateEcsModel(const std::string& name) { ++ModelGenerations()[name]; }

	//=============================================================================
	// Render システム: 作る・壊す・アニメーション
	//=============================================================================


	// ===== 作る =====
	RenderSystem::RenderSystem() = default;

	// ===== 壊す（GPU が使い終わってから捨てる） =====
	RenderSystem::~RenderSystem() {
		// シーンの読み直しやスクリプトの入れ替えで壊されるとき、前のフレームはまだ GPU が描いているかもしれない。
		// 分身とカメラ・光は GPU が使い終わってから捨てる
		GraphicsDevice* dx = GraphicsDevice::GetInstance();
		for (auto& [id, proxy] : proxies_) { dx->DeferDelete(std::move(proxy)); }
		dx->DeferDelete(std::move(gpu_));
	}

	// ===== アニメーションの今の状態 =====
	bool RenderSystem::GetAnimationState(EntityId entity, AnimationState& out) const {
		auto it = proxies_.find(entity);
		if (it == proxies_.end() || !it->second->model) { return false; }
		const Model& model = *it->second->model;
		out.hasSkeleton = model.HasSkeleton();
		out.time = model.GetAnimationTime();
		out.duration = model.GetAnimationDuration();
		out.fading = model.IsAnimationFading();
		out.layerActive = model.IsLayerActive();
		out.layerTime = model.GetLayerTime();
		return true;
	}

	// ===== アニメーションを進めてイベントを鳴らす =====
	void RenderSystem::UpdateAnimations(World& world) {
		animationEvents_.Poll();
		const bool simulating = world.IsSimulating();
		const float seconds = world.Clock().DeltaTime();

		// イベントは集めてから出す（エフェクトはエンティティを作るので、ForEach の中で作らない）
		struct Fired {
			AnimationEvent event;
			MyMath::Vector3 position;
		};
		std::vector<Fired> fired;

		// --- 進める・イベントを集める ---
		world.ForEach<MeshRendererComponent, AnimationComponent>([&](Entity& entity, MeshRendererComponent&, AnimationComponent& animation) {
			auto it = proxies_.find(entity.GetId());
			if (it == proxies_.end() || !it->second->model) { return; }
			Proxy& proxy = *it->second;
			Model& model = *proxy.model;
			auto& rt = animation.runtime;

			// エディタの一覧（モデルが替わったら取り直す）
			if (rt.listedModel != proxy.loadedName) {
				rt.listedModel = proxy.loadedName;
				rt.clips.clear();
				for (const auto& [name, clip] : Animatior::AcquireSet(proxy.directory, proxy.file)) { rt.clips.push_back(name); }
				rt.joints = model.GetJointNames();
			}
			if (rt.clips.empty()) { return; }

			// 打ち間違いは黙って前のクリップのままになるので知らせる
			auto known = [&](const std::string& clip) {
				if (clip.empty() || std::find(rt.clips.begin(), rt.clips.end(), clip) != rt.clips.end()) { return true; }
				if (animationReported_.insert(proxy.loadedName + "#" + clip).second) {
					ReportProblem("[ECS] animation clip not found: " + clip + " in model " + proxy.loadedName + " (entity " + entity.GetName() + ")\n");
				}
				return false;
			};
			const bool clipKnown = known(animation.clip);
			const std::string& clipName = animation.clip.empty() ? rt.clips.front() : animation.clip;

			// エディタで止めている間（まだ再生していない）は、決めた時間の姿勢を見せる。一時停止なら今の姿勢のまま
			if (!simulating) {
				if (!rt.played && clipKnown) {
					model.PreviewAnimation(proxy.directory, proxy.file, animation.clip, rt.previewSeconds);
					rt.durationSeconds = model.GetAnimationDuration();
				}
				return;
			}
			rt.played = true;

			const auto playback = animation.loop ? Model::AnimationPlayback::Loop : Model::AnimationPlayback::Once;
			// 同じクリップ・同じ再生方法なら何もしない（毎フレーム呼んでよい作りになっている）
			if (clipKnown) { model.PlayAnimation(proxy.directory, proxy.file, animation.clip, playback, animation.fadeSeconds); }
			if (rt.requestRestart) {
				rt.requestRestart = false;
				model.RestartAnimation(animation.fadeSeconds);
				proxy.eventTime = -1.0f;
			}
			model.SetAnimationSpeed(animation.speed);
			model.SetAnimationLayerSpeed(animation.speed);

			const bool upperWanted = !animation.upperClip.empty() && !animation.upperRoot.empty() && known(animation.upperClip);
			if (upperWanted) {
				const auto upperPlayback = animation.upperLoop ? Model::AnimationPlayback::Loop : Model::AnimationPlayback::Once;
				model.PlayAnimationOnLayer(proxy.directory, proxy.file, animation.upperClip, animation.upperRoot, upperPlayback, animation.upperFadeSeconds);
				if (rt.requestUpperRestart) {
					model.RestartAnimationLayer(animation.upperFadeSeconds);
					proxy.eventUpperTime = -1.0f;
				}
			} else if (animation.upperClip.empty()) {
				model.StopAnimationLayer(animation.upperFadeSeconds);
			}
			rt.requestUpperRestart = false;

			// アニメーションはゲームの時間（DeltaTime）で進める（描画の回数に左右されない。スロー・ヒットストップが効く）
			model.AdvanceAnimation(seconds);

			// 通り過ぎたイベントを集める（見た目と音だけ。C# へは知らせない）
			auto collect = [&](const std::string& clip, std::string& lastClip, float& lastTime, float now, bool active) {
				if (!active) { lastClip.clear(); return; }
				if (lastClip != clip) { lastClip = clip; lastTime = -1.0f; }
				const std::vector<AnimationEvent>* events = animationEvents_.Find(proxy.directory, proxy.file, clip);
				if (events) {
					for (const AnimationEvent& event : *events) {
						const float at = event.frame / 60.0f;
						// 頭へ戻ったときは、終わりまでと頭からの両方を見る
						const bool crossed = now >= lastTime ? (at > lastTime && at <= now) : (at > lastTime || at <= now);
						if (!crossed) { continue; }
						const TransformComponent* transform = entity.Get<TransformComponent>();
						MyMath::Matrix4x4 world = transform ? transform->runtime.world : MyMath::MakeIdentity4x4();
						MyMath::Matrix4x4 jointMatrix;
						if (!event.joint.empty() && model.TryGetJointMatrix(event.joint, jointMatrix)) { world = MyMath::Multiply(jointMatrix, world); }
						fired.push_back({ event, { world.m[3][0], world.m[3][1], world.m[3][2] } });
					}
				}
				lastTime = now;
			};
			collect(clipName, proxy.eventClip, proxy.eventTime, model.GetAnimationTime(), clipKnown);
			collect(animation.upperClip, proxy.eventUpperClip, proxy.eventUpperTime, model.GetLayerTime(), upperWanted);
		});

		// --- 集めたイベントの音とエフェクトを出す ---
		for (const Fired& f : fired) {
			if (!f.event.sound.empty()) {
				GameAudio::PlayOptions options;
				options.hasPosition = true;
				options.position = f.position;
				options.volume = f.event.volume;
				GameAudio::Play(f.event.sound, options);
			}
			if (!f.event.effect.empty()) {
				EffectSystem::Play(world, f.event.effect, f.position, MyMath::Quaternion{ 0.0f, 0.0f, 0.0f, 1.0f });
			}
		}
	}

	// ===== 骨に付けた物の行列を骨に合わせる =====
	void RenderSystem::UpdateBoneAttachments(World& world) {
		// 付いている物の子も一緒に動かす（子のワールド = 自分のローカル × 親のワールド）
		std::function<void(EntityId, const MyMath::Matrix4x4&)> updateChildren = [&](EntityId parentId, const MyMath::Matrix4x4& parentWorld) {
			world.ForEach<TransformComponent>([&](Entity& child, TransformComponent& t) {
				if (t.runtime.parentId != parentId || t.parent.empty() || child.GetId() == parentId) { return; }
				t.runtime.world = MyMath::Multiply(MyMath::MakeAffineMatrix(t.scale, t.rotation, t.position), parentWorld);
				updateChildren(child.GetId(), t.runtime.world);
			});
		};
		world.ForEach<TransformComponent, BoneAttachmentComponent>([&](Entity& entity, TransformComponent& transform, BoneAttachmentComponent& attachment) {
			auto report = [&](const std::string& why) {
				if (animationReported_.insert("attach:" + entity.GetName() + "#" + attachment.joint).second) {
					ReportProblem("[ECS] BoneAttachment on " + entity.GetName() + ": " + why + "\n");
				}
			};
			Entity* parent = world.Find(transform.runtime.parentId);
			if (!parent || !transform.runtime.computed) { report("the Transform needs a parent with a skinned model"); return; }
			const TransformComponent* parentTransform = parent->Get<TransformComponent>();
			auto it = proxies_.find(parent->GetId());
			if (!parentTransform || it == proxies_.end() || !it->second->model) { return; } // モデルをまだ読んでいない
			MyMath::Matrix4x4 jointMatrix;
			if (!it->second->model->TryGetJointMatrix(attachment.joint, jointMatrix)) {
				report("no joint named \"" + attachment.joint + "\" in model " + it->second->loadedName);
				return;
			}
			const MyMath::Matrix4x4 local = MyMath::MakeAffineMatrix(transform.scale, transform.rotation, transform.position);
			transform.runtime.world = MyMath::Multiply(MyMath::Multiply(local, jointMatrix), parentTransform->runtime.world);
			updateChildren(entity.GetId(), transform.runtime.world);
		});
	}

	//=============================================================================
	// Render システム: 更新
	//=============================================================================


	// ===== 描画の分身を作る・捨てる・読み直す =====
	void RenderSystem::Update(World& world) {
		// --- 描画の分身（モデル） ---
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
			const uint32_t generation = ModelGeneration(mesh.model);
			if (proxy->loadedName != mesh.model || proxy->loadedGeneration != generation) {
				if (proxy->loadedName == mesh.model) { Log("[ECS] reloading model " + mesh.model + " (file was replaced)\n"); }
				// 読めなくても同じ名前で毎フレーム探し直さないよう、名前は覚えておく
				proxy->loadedName = mesh.model;
				proxy->loadedGeneration = generation;
				GraphicsDevice::GetInstance()->DeferDelete(std::move(proxy->model));
				proxy->model = LoadModelByName(mesh.model, proxy->directory, proxy->file);
				if (!proxy->model) {
					ReportProblem("[ECS] model not found: " + mesh.model + " (entity " + entity.GetName() + ")\n");
				}
			}
		});
		for (auto it = proxies_.begin(); it != proxies_.end();) {
			if (alive.contains(it->first)) { ++it; continue; }
			GraphicsDevice::GetInstance()->DeferDelete(std::move(it->second));
			it = proxies_.erase(it);
		}

		// --- アニメーション・骨に付けた物 ---
		UpdateAnimations(world);
		UpdateBoneAttachments(world);

		// --- ポストエフェクト・空の確かめと時間 ---
		world.ForEach<PostProcessComponent>([&](Entity& entity, PostProcessComponent& post) {
			if (!post.runtime.reported && post.tonemap != "aces" && post.tonemap != "reinhard" && post.tonemap != "none") {
				post.runtime.reported = true;
				ReportProblem("[ECS] PostProcess.tonemap must be \"aces\", \"reinhard\" or \"none\": " + post.tonemap + " (entity " + entity.GetName() + ")\n");
			}
		});
		// 演出の上乗せ（C# の PostEffects.Kick）は、ゲームの時間で消えていく（スローで遅く、ヒットストップの間は残る）
		if (world.IsSimulating()) { world.PostEffectKicks().Advance(world.Clock().DeltaTime()); }

		// 雲を流す時間も、ゲームの時間（秒）
		world.ForEach<SkyComponent>([&](Entity& entity, SkyComponent& sky) {
			sky.runtime.seconds += world.Clock().DeltaTime();
			if (!sky.runtime.reported && sky.mode != "atmosphere" && sky.mode != "gradient") {
				sky.runtime.reported = true;
				ReportProblem("[ECS] Sky.mode must be \"atmosphere\" or \"gradient\": " + sky.mode + " (entity " + entity.GetName() + ")\n");
			}
		});

		// --- カメラと光の GPU 側（初めてのときだけ） ---
		if (!gpu_) {
			gpu_ = std::make_unique<GpuState>();
			gpu_->camera.Initialize();
			gpu_->light.Initialize(GraphicsDevice::GetInstance()->GetDevice().Get());
		}
	}

	//=============================================================================
	// Render システム: 描画
	//=============================================================================


	// ===== 集めて並べて描く =====
	void RenderSystem::Draw(World& world) {
		if (!gpu_) { return; } // まだ一度も Update が回っていない（起動直後の1回目の描画）

		// --- カメラ: CameraSystem が決めた使うカメラ（優先度・ブレンド・揺れを重ねた見せる姿勢）。射影は今の画面の縦横比で作る ---
		// エディタの Debug ビューなら、ゲームのカメラではなくエディタの自由なカメラで見る（部品の値は変えない）
		const CameraComponent* camera = CameraRig::Used(world);
		const bool debugView = EditorView::IsDebug();
		if (!camera && !debugView) { return; }
		EditorView::FreeCamera& free = EditorView::GetCamera();
		if (debugView && !free.initialized && camera) {
			// 初めて Debug ビューにしたときは、ゲームのカメラの所から始める
			EditorView::CopyFromWorld(MyMath::Inverse(camera->runtime.view), camera->runtime.fovDegrees);
		}
		GraphicsDevice* dx = GraphicsDevice::GetInstance();
		Camera& cam = gpu_->camera;
		constexpr float kDegToRad = std::numbers::pi_v<float> / 180.0f;
		cam.fovAngleY = (debugView ? free.fovDegrees : camera->runtime.fovDegrees) * kDegToRad;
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

		// --- 仕上げ: ECS の絵は線形の HDR。部品が無くても既定の値でトーンマップする（エンジンが画面に出す直前に使う） ---
		{
			const PostProcessComponent* post = nullptr;
			world.ForEach<PostProcessComponent>([&](Entity&, PostProcessComponent& p) { if (!post) { post = &p; } });
			const PostProcessComponent defaults;
			const PostProcessComponent& p = post ? *post : defaults;
			HdrSettings settings;
			settings.tonemap = p.tonemap == "none" ? HdrSettings::Tonemap::kNone
				: p.tonemap == "reinhard" ? HdrSettings::Tonemap::kReinhard : HdrSettings::Tonemap::kAces;
			settings.encodeSrgb = true;
			settings.exposure = p.exposure;
			settings.bloom = p.bloom.intensity > 0.0f;
			settings.bloomThreshold = p.bloom.threshold;
			settings.bloomIntensity = p.bloom.intensity;
			settings.bloomRadius = p.bloom.radius;

			// 画面の効果: 部品の値（普段の見た目）＋ C# の上乗せ（演出）。色は JSON が sRGB なので線形に直して渡す
			const PostKicks& kicks = world.PostEffectKicks();
			auto toLinear = [](float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); };
			auto writeLinear = [&](std::array<float, 3>& out, const Vector3& c) { out[0] = toLinear(c.x); out[1] = toLinear(c.y); out[2] = toLinear(c.z); };
			settings.saturation = p.colorGrading.saturation;
			settings.contrast = p.colorGrading.contrast;
			settings.temperature = p.colorGrading.temperature;
			settings.tint = p.colorGrading.tint;
			writeLinear(settings.filter, p.colorGrading.filterColor);
			settings.vignetteIntensity = p.vignette.intensity + kicks.Value(PostKicks::Target::kVignette);
			settings.vignetteSmoothness = p.vignette.smoothness;
			writeLinear(settings.vignetteColor, p.vignette.color);
			settings.chromaticAberration = p.chromaticAberration.intensity + kicks.Value(PostKicks::Target::kChromaticAberration);
			settings.radialBlur = p.radialBlur.intensity + kicks.Value(PostKicks::Target::kRadialBlur);
			settings.radialCenter[0] = p.radialBlur.center.x;
			settings.radialCenter[1] = p.radialBlur.center.y;
			settings.grainIntensity = p.grain.intensity + kicks.Value(PostKicks::Target::kGrain);
			settings.grainSize = p.grain.size;
			// 粒の模様は更新ごとに変える（実時間の刻みで数える。ヒットストップの間もざらざら動く）
			settings.grainSeed = static_cast<float>(static_cast<int64_t>(world.Clock().UnscaledTime() / kFixedDeltaTime) % 1024);
			// フラッシュ: 部品の色と上乗せの色を、強さの割合で混ぜる
			const float flashKick = kicks.Value(PostKicks::Target::kFlash);
			const float flashTotal = p.flash.intensity + flashKick;
			Vector3 flashColor = p.flash.color;
			if (flashTotal > 0.0f) {
				const Vector3 k = kicks.FlashColor();
				const float a = p.flash.intensity / flashTotal;
				flashColor = { p.flash.color.x * a + k.x * (1.0f - a), p.flash.color.y * a + k.y * (1.0f - a), p.flash.color.z * a + k.z * (1.0f - a) };
			}
			settings.flashIntensity = flashTotal;
			writeLinear(settings.flashColor, flashColor);
			HdrPostProcess::GetInstance()->SetFrameSettings(settings);
		}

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

			SkyShaderParams p{};
			p.inverseViewProjection = MyMath::Inverse(MyMath::Multiply(cam.matView, cam.matProjection));
			p.cameraPosition = cam.translation_;
			p.mode = sky->IsGradient() ? SkyShaderParams::kModeGradient : 0;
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
			// 小数の桁が足りなくならないよう、流れた量は十分大きい所（ノイズの模様には周期が無い）で折り返す
			const double seconds = sky->runtime.seconds;
			p.cloudOffset = { static_cast<float>(std::fmod(sky->cloudWind.x * seconds, 1000.0)), static_cast<float>(std::fmod(sky->cloudWind.y * seconds, 1000.0)) };
			p.cloudScale = sky->cloudScale;
			p.cloudDensity = Saturate(sky->cloudDensity);
			p.cloudColor = sky->cloudColor;
			p.cloudsEnabled = sky->clouds ? 1 : 0;

			// 映り込み用に、空を立方体の絵に焼く（空の値が変わったときだけ）。焼くと描画先が変わるので戻す
			if (gpu_->environment.Update(p)) { EngineContext::Get().SceneTargets().BindScene(); }

			const auto upload = dx->AllocateUpload(sizeof(p));
			std::memcpy(upload.cpu, &p, sizeof(p));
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
			/// <summary>無ければ nullptr（モデルのファイルの値で描く）</summary>
			const MaterialComponent* material;
			/// <summary>カメラの視錐台の中か（外なら画面には描かない。影の木には入れる）</summary>
			bool visible;
			/// <summary>描き方の番号（kShadingPipelines の添え字）</summary>
			uint32_t shading;
		};
		// --- 視錐台カリング: Game ビューではいつも、ゲームのカメラの視錐台の外の物を描かない ---
		// Debug ビューはカリングしない（自由なカメラでどこから見ても全部描く。描いた数が「シーンの全部」になり、見比べられる）
		const bool cull = !debugView;
		const MyMath::Matrix4x4 viewProjection = MyMath::Multiply(cam.matView, cam.matProjection);
		RenderQueue<Item> queue;
		world.ForEach<TransformComponent, MeshRendererComponent>(
			[&](Entity& entity, TransformComponent& transform, MeshRendererComponent& mesh) {
				auto it = proxies_.find(entity.GetId());
				if (it == proxies_.end() || !it->second->model || !transform.runtime.computed) { return; }
				Proxy& proxy = *it->second;

				const BlendMode blend = ParseBlend(mesh.blend);
				proxy.model->SetBlendMode(blend);
				const bool transparent = mesh.color.w < 1.0f || (blend != BlendMode::kNone && blend != BlendMode::kNormal);
				// キーのパイプラインの部分 = モデルの種類 × 描き方 × 合成（同じ描き方が続いて並び、設定し直しが減る）
				const uint32_t shading = ParseShading(mesh.shading);
				const uint32_t pipeline = (static_cast<uint32_t>(proxy.model->GetPipelineType()) * kShadingCount + shading)
					* static_cast<uint32_t>(BlendMode::kCount) + static_cast<uint32_t>(blend);
				auto [meshIt, added] = meshIds_.try_emplace(proxy.model->GetSharedResourceKey(), static_cast<uint32_t>(meshIds_.size()));
				// ビュー空間の Z（カメラからの奥行き）
				const Vector3 p = transform.GetWorldPosition();
				const auto& v = cam.matView.m;
				const float viewZ = p.x * v[0][2] + p.y * v[1][2] + p.z * v[2][2] + v[3][2];

				// 囲む箱はモデルの読んだときの形。骨で動く物は手足が箱の外へ出るので、いちばん長い辺の半分ずつ広げる。
				// 布は頂点を毎フレーム動かすので箱が当てにならず、いつも描く。箱が作れない物もいつも描く
				bool visible = true;
				MyMath::AABB bounds{};
				if (cull && proxy.model->GetPipelineType() == PipelineType::kObject3d && GetLocalBounds(entity.GetId(), bounds)) {
					if (proxy.model->HasSkeleton()) {
						const Vector3 size = bounds.max - bounds.min;
						const float pad = (std::max)({ size.x, size.y, size.z }) * 0.5f;
						bounds.min = bounds.min - Vector3{ pad, pad, pad };
						bounds.max = bounds.max + Vector3{ pad, pad, pad };
					}
					visible = !OutsideFrustum(bounds, MyMath::Multiply(transform.runtime.world, viewProjection));
				}

				queue.Push(RenderQueue<Item>::MakeKey(transparent, pipeline, meshIt->second, viewZ, cam.farZ),
					Item{ &proxy, &transform.runtime.world, &mesh, entity.Get<MaterialComponent>(), visible, shading });
			});
		queue.Sort();

		// 影の木（レイトレの影・AO）を作るか。作るなら、画面の外の物も木に入れる（画面の外の物の影が画面に落ちるため）
		const bool wantShadows = lightComponent && lightComponent->shadows;
		const bool buildShadowTree = wantShadows && dx->IsRaytracingSupported();
		auto inShadowTree = [&](const RenderQueue<Item>::Item& entry) {
			return buildShadowTree && !RenderQueue<Item>::IsTransparent(entry.key);
		};

		// --- 描く前の準備をまとめて。行列を GPU へ送り、スキニングならコンピュートで頂点を変形する ---
		// コンピュートは PSO を差し替えるので、描き始める前に全部済ませる（途中に挟むと、まとめた PSO の設定が崩れる）
		// 画面の外の物は、影の木に入れるときだけ準備する（骨の姿勢はアニメーションを進めたときに出来ているので、飛ばしても次に困らない）
		for (const auto& entry : queue.Items()) {
			if (!entry.payload.visible && !inShadowTree(entry)) { continue; }
			Proxy& proxy = *entry.payload.proxy;
			proxy.transform.matWorld_ = *entry.payload.world;
			proxy.model->PrepareDraw(proxy.transform);
		}

		// --- 影: 不透明な物だけで光線を当てる木を作る（半透明の物は影を落とさない） ---
		// スキニングの頂点は上の PrepareDraw で作り終えているので、その形で作れる。カリングで外した物も入れる
		D3D12_GPU_VIRTUAL_ADDRESS tlas = 0;
		if (buildShadowTree) {
			std::vector<RaytracingScene::Instance> instances;
			instances.reserve(queue.Items().size());
			for (const auto& entry : queue.Items()) {
				if (!inShadowTree(entry)) { continue; }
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

		// --- 描く。物は MeshRenderer の shading のパイプライン（Pbr / Toon / Phong / Unlit。影があれば ...RT）。パイプラインが変わった所だけ設定し直す ---
		// Model の描く関数は使わず、形（頂点・インデックス・サブメッシュ）とテクスチャだけを借りる。
		// 布だけは形を描く直前に作るので、今までの Object3d の経路で描く
		TextureManager* textures = TextureManager::GetInstance();
		if (gpu_->whiteTexture == UINT32_MAX) {
			gpu_->whiteTexture = textures->Load(EngineAsset("resources/white1x1.png"));
			gpu_->environmentTexture = textures->Load(DefaultEnvironmentMapPath());
		}
		ID3D12GraphicsCommandList* commandList = dx->GetCommandList();
		struct SceneLighting {
			float environmentIntensity;
			float environmentMaxMip;
			int32_t environmentMode;
			int32_t lightCount;
			float aoRadius;
			int32_t aoSamples;
			float aoStrength;
			float viewportHeight;
			// --- 霧（fogMode 0 なら無し） ---
			/// rgb = 霧の色（線形 × 明るさ。空の色を使うときは明るさだけ）、a = いちばん濃いときの割合
			MyMath::Vector4 fogColor;
			float fogDensity;
			float fogHeightFalloff;
			float fogBaseHeight;
			float fogStartDistance;
			/// 0 = 霧なし、1 = 決めた色、2 = 空の色
			int32_t fogMode;
			std::array<float, 3> fogPad;
		};
		static_assert(sizeof(SceneLighting) == 80, "SceneLighting の並びが HLSL とずれています");

		// --- 点光源・スポットライト: 全部を1つの並び（StructuredBuffer）にしてシェーダへ。そのフレームのリングに書く ---
		/// LocalLight（Pbr.PS.hlsl）と同じ並び
		struct LocalLight {
			Vector3 position; float range;
			Vector3 radiance; int32_t type;
			Vector3 direction; float cosOuter;
			float cosInner; int32_t shadows; std::array<float, 2> pad;
		};
		static_assert(sizeof(LocalLight) == 64, "LocalLight の並びが HLSL とずれています");
		auto srgbToLinear = [](float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); };
		auto linearColor = [&](const Vector3& c, float intensity) { return Vector3{ srgbToLinear(c.x), srgbToLinear(c.y), srgbToLinear(c.z) } * intensity; };
		std::vector<LocalLight> localLights;
		world.ForEach<TransformComponent, PointLightComponent>([&](Entity&, TransformComponent& t, PointLightComponent& l) {
			if (!t.runtime.computed || l.intensity <= 0.0f || l.range <= 0.0f) { return; }
			LocalLight light{};
			light.position = t.GetWorldPosition();
			light.range = l.range;
			light.radiance = linearColor(l.color, l.intensity);
			light.type = 0;
			light.shadows = l.shadows ? 1 : 0;
			localLights.push_back(light);
		});
		world.ForEach<TransformComponent, SpotLightComponent>([&](Entity&, TransformComponent& t, SpotLightComponent& l) {
			if (!t.runtime.computed || l.intensity <= 0.0f || l.range <= 0.0f) { return; }
			LocalLight light{};
			light.position = t.GetWorldPosition();
			light.range = l.range;
			light.radiance = linearColor(l.color, l.intensity);
			light.type = 1;
			// 向きは Transform の前（ローカルの +Z）をワールドへ
			light.direction = MyMath::Normalize(MyMath::TransformNormal(Vector3{ 0.0f, 0.0f, 1.0f }, t.runtime.world));
			const float outer = (std::clamp)(l.angle, 0.1f, 89.0f) * kDegToRad;
			const float inner = (std::clamp)(l.innerAngle, 0.0f, l.angle) * kDegToRad;
			light.cosOuter = std::cos(outer);
			light.cosInner = (std::max)(std::cos(inner), light.cosOuter + 1e-4f);
			light.shadows = l.shadows ? 1 : 0;
			localLights.push_back(light);
		});
		// 光が1つも無くても、シェーダへ渡す番地は有効な所にする（数は 0）
		const size_t lightBytes = sizeof(LocalLight) * (std::max)(localLights.size(), size_t{ 1 });
		const auto lightUpload = dx->AllocateUpload(lightBytes);
		if (!localLights.empty()) { std::memcpy(lightUpload.cpu, localLights.data(), sizeof(LocalLight) * localLights.size()); }

		// AO（物の影になって暗くなる所）。部品があり、影の木を作ったときだけ
		const AmbientOcclusionComponent* ao = nullptr;
		world.ForEach<AmbientOcclusionComponent>([&](Entity&, AmbientOcclusionComponent& a) { if (!ao) { ao = &a; } });
		// 霧（最初の1つ）
		const FogComponent* fog = nullptr;
		world.ForEach<FogComponent>([&](Entity&, FogComponent& f) { if (!fog) { fog = &f; } });
		const auto sceneLighting = dx->AllocateUpload(sizeof(SceneLighting));
		// 空があれば、焼いた空を映り込みと環境光に使う。無ければ光の部品の空・地面の2色だけ
		const bool useEnvironment = sky && gpu_->environment.IsReady();
		SceneLighting lighting{};
		lighting.environmentIntensity = sky ? sky->ambientIntensity : 1.0f;
		lighting.environmentMaxMip = gpu_->environment.GetMaxMip();
		lighting.environmentMode = useEnvironment ? 1 : 0;
		lighting.lightCount = static_cast<int32_t>(localLights.size());
		lighting.aoRadius = ao ? (std::max)(ao->radius, 0.0f) : 0.0f;
		lighting.aoSamples = ao ? (std::clamp)(ao->samples, 1, 32) : 0;
		lighting.aoStrength = ao ? (std::clamp)(ao->strength, 0.0f, 1.0f) : 0.0f;
		lighting.viewportHeight = static_cast<float>(dx->GetHeight());
		if (fog && fog->density > 0.0f) {
			// 決めた色は sRGB で書いてあるので線形に直し、明るさを掛ける。空の色のときは明るさだけ（シェーダで空の色に掛ける）
			const float k = fog->intensity;
			lighting.fogColor = fog->fromSky
				? MyMath::Vector4{ k, k, k, fog->maxOpacity }
			: MyMath::Vector4{ srgbToLinear(fog->color.x) * k, srgbToLinear(fog->color.y) * k, srgbToLinear(fog->color.z) * k, fog->maxOpacity };
			lighting.fogDensity = fog->density;
			lighting.fogHeightFalloff = fog->heightFalloff;
			lighting.fogBaseHeight = fog->baseHeight;
			lighting.fogStartDistance = fog->startDistance;
			lighting.fogMode = fog->fromSky ? 2 : 1;
		}
		*static_cast<SceneLighting*>(sceneLighting.cpu) = lighting;

		const D3D12_GPU_DESCRIPTOR_HANDLE environmentSrv = useEnvironment ? gpu_->environment.GetSrv()
			: TextureManager::GetInstance()->GetSrvHandleGPU(gpu_->environmentTexture);
		/// PbrMaterial（Lighting.hlsli）と同じ並び。後ろの4行は Toon・Phong の値（Pbr は読まない）
		struct PbrMaterialConstants {
			MyMath::Vector4 baseColor;
			Vector3 emissive;
			float metallic;
			float roughness;
			float normalScale;
			float occlusionStrength;
			uint32_t textureFlags;
			MyMath::Vector4 shadeColor;
			MyMath::Vector4 rimColor;
			float toonSteps;
			float toonSmoothness;
			float shininess;
			float specularStrength;
			MyMath::Vector4 inkColor;
			uint32_t bandFills;
			float halftoneSize;
			float halftoneAngle;
			float halftoneDot;
			float hatchSpacing;
			float hatchWidth;
			float hatchAngle;
			float patternPad;
		};
		static_assert(sizeof(PbrMaterialConstants) == 144, "PbrMaterial の並びが HLSL とずれています");
		// Material を付けていない物の、トゥーンと Phong の値（部品の既定値）
		static const MaterialComponent kDefaultLook;

		Model::PreDraw();
		uint32_t boundPipeline = UINT32_MAX;
		int pipelineChanges = 0;
		int drawn = 0;
		int64_t triangles = 0;

		// --- 輪郭線（裏返した形を太らせて描く）。不透明を全部描いた後・半透明の前に1回まとめて描く ---
		// 物ごとに本体と切り替えると、設定し直しが物の数だけ増えるため。半透明の前なのは、半透明の物の上に線が乗らないように
		/// OutlineConstants（Outline.VS.hlsl / Outline.PS.hlsl）と同じ並び
		struct OutlineConstants {
			MyMath::Vector4 color;
			float width;
			float fromCenter;
			std::array<float, 2> pad;
		};
		static_assert(sizeof(OutlineConstants) == 32, "OutlineConstants の並びが HLSL とずれています");
		bool outlinesDrawn = false;
		auto drawOutlines = [&] {
			outlinesDrawn = true;
			GraphicsPipeline* pipelines = GraphicsPipeline::GetInstance();
			bool bound = false;
			for (const auto& entry : queue.Items()) {
				const MaterialComponent* material = entry.payload.material;
				if (!entry.payload.visible || !material || material->outlineWidth <= 0.0f || RenderQueue<Item>::IsTransparent(entry.key)) { continue; }
				Proxy& proxy = *entry.payload.proxy;
				if (proxy.model->GetPipelineType() != PipelineType::kObject3d) { continue; }
				if (!bound) {
					commandList->SetGraphicsRootSignature(pipelines->GetRootSignature("Outline"));
					commandList->SetPipelineState(pipelines->GetPipelineState("Outline", BlendMode::kNone));
					commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
					commandList->SetGraphicsRootConstantBufferView(2, cam.GetGpuAddress());
					bound = true;
					++pipelineChanges;
				}
				if (!proxy.model->BindGeometry(commandList)) { continue; }
				commandList->SetGraphicsRootConstantBufferView(1, proxy.transform.GetGpuAddress());
				OutlineConstants outline{};
				const Vector3& c = material->outlineColor;
				outline.color = { srgbToLinear(c.x), srgbToLinear(c.y), srgbToLinear(c.z), 1.0f };
				outline.width = material->outlineWidth;
				outline.fromCenter = material->outlineFromCenter ? 1.0f : 0.0f;
				const auto upload = dx->AllocateUpload(sizeof(outline));
				std::memcpy(upload.cpu, &outline, sizeof(outline));
				commandList->SetGraphicsRootConstantBufferView(0, upload.gpu);
				proxy.model->ForEachVisibleSubMesh([&](const Model::PbrSubMesh& part) {
					if (part.indexed) {
						commandList->DrawIndexedInstanced(part.count, 1, part.indexOffset, 0, 0);
					} else {
						commandList->DrawInstanced(part.count, 1, 0, 0);
					}
					triangles += part.count / 3;
				});
			}
			// 次に描く物は、パイプラインを必ず設定し直す（輪郭線のルートシグネチャに替えたため）
			if (bound) { boundPipeline = UINT32_MAX; }
		};

		for (const auto& entry : queue.Items()) {
			// 半透明に入る所で、不透明の輪郭線を描く（visible の判定より前。見えない半透明が先頭でも、ここで描く）
			if (!outlinesDrawn && RenderQueue<Item>::IsTransparent(entry.key)) { drawOutlines(); }
			if (!entry.payload.visible) { continue; }
			++drawn;
			Proxy& proxy = *entry.payload.proxy;
			const MeshRendererComponent& mesh = *entry.payload.mesh;
			const uint32_t pipeline = RenderQueue<Item>::PipelineOf(entry.key);
			const bool legacy = proxy.model->GetPipelineType() != PipelineType::kObject3d;
			if (pipeline != boundPipeline) {
				if (legacy) {
					proxy.model->BindPipeline();
				} else {
					// ルートシグネチャを変えると前の設定は消えるので、物ごとに変わらない物もここで設定し直す
					// 描き方のパイプラインの名前。影の木があり、影ありの版が作れていれば（DXR 1.1 の GPU）"RT" の版
					GraphicsPipeline* pipelines = GraphicsPipeline::GetInstance();
					const std::string base = kShadingPipelines[entry.payload.shading];
					const bool raytraced = tlas != 0 && pipelines->GetRootSignature(base + "RT") != nullptr;
					const std::string name = raytraced ? base + "RT" : base;
					commandList->SetGraphicsRootSignature(pipelines->GetRootSignature(name));
					commandList->SetPipelineState(pipelines->GetPipelineState(name, ParseBlend(mesh.blend)));
					commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
					commandList->SetGraphicsRootConstantBufferView(2, cam.GetGpuAddress());
					commandList->SetGraphicsRootConstantBufferView(3, light.GetGPUVirtualAddress());
					commandList->SetGraphicsRootDescriptorTable(9, environmentSrv);
					commandList->SetGraphicsRootConstantBufferView(10, sceneLighting.gpu);
					commandList->SetGraphicsRootShaderResourceView(11, lightUpload.gpu);
					if (raytraced) { commandList->SetGraphicsRootShaderResourceView(12, tlas); }
				}
				boundPipeline = pipeline;
				++pipelineChanges;
			}
			if (legacy) {
				// 色を GPU へ送るのも描画側の仕事（Update は GPU を知らない）
				const MyMath::Vector4& c = mesh.color;
				const MyMath::Vector4& s = proxy.sentColor;
				if (c.x != s.x || c.y != s.y || c.z != s.z || c.w != s.w) {
					proxy.color.SetColor(c);
					proxy.sentColor = c;
				}
				proxy.model->SetDirectionalLight(&light);
				proxy.model->DrawBound(proxy.transform, cam, &proxy.color);
				continue;
			}

			if (!proxy.model->BindGeometry(commandList)) { continue; }
			commandList->SetGraphicsRootConstantBufferView(1, proxy.transform.GetGpuAddress());
			const MaterialComponent* material = entry.payload.material;
			// MeshRenderer の色は見た目どおりの sRGB で書くので、線形に直してからファイルの色に掛ける
			const MyMath::Vector4 tint = { srgbToLinear(mesh.color.x), srgbToLinear(mesh.color.y), srgbToLinear(mesh.color.z), mesh.color.w };
			proxy.model->ForEachVisibleSubMesh([&](const Model::PbrSubMesh& part) {
				const bool fromFile = part.pbr && part.pbr->fromFile;
				PbrMaterialConstants constants{};
				const MyMath::Vector4 fileColor = fromFile ? part.pbr->baseColor : MyMath::Vector4{ 1.0f, 1.0f, 1.0f, 1.0f };
				constants.baseColor = { fileColor.x * tint.x, fileColor.y * tint.y, fileColor.z * tint.z, fileColor.w * tint.w };
				if (material) {
					constants.metallic = material->metallic;
					constants.roughness = material->roughness;
					const Vector3& e = material->emissive;
					constants.emissive = Vector3{ srgbToLinear(e.x), srgbToLinear(e.y), srgbToLinear(e.z) } * material->emissiveIntensity;
				} else {
					constants.metallic = fromFile ? part.pbr->metallic : 0.0f;
					constants.roughness = fromFile ? part.pbr->roughness : 0.5f;
					constants.emissive = fromFile ? part.pbr->emissive : Vector3{};
				}
				constants.normalScale = 1.0f;
				constants.occlusionStrength = 1.0f;
				// トゥーンと Phong の値（Material が無ければ既定値）。色は sRGB で書くので線形に直す
				const MaterialComponent& look = material ? *material : kDefaultLook;
				const Vector3& shade = look.toonShadowColor;
				constants.shadeColor = { srgbToLinear(shade.x), srgbToLinear(shade.y), srgbToLinear(shade.z), 1.0f };
				const Vector3 rim = Vector3{ srgbToLinear(look.rimColor.x), srgbToLinear(look.rimColor.y), srgbToLinear(look.rimColor.z) } * look.rimIntensity;
				constants.rimColor = { rim.x, rim.y, rim.z, look.rimPower };
				constants.toonSteps = static_cast<float>(look.toonSteps);
				constants.toonSmoothness = look.toonSmoothness;
				constants.shininess = look.shininess;
				constants.specularStrength = look.specularStrength;
				// 網点・斜線。段ごとの塗り方は 2 ビットずつ詰める（段 i は i * 2 ビット目から。名前の番号は kBandFillNames の並び）
				const Vector3& ink = look.toonInkColor;
				constants.inkColor = { srgbToLinear(ink.x), srgbToLinear(ink.y), srgbToLinear(ink.z), 1.0f };
				constants.bandFills = 0;
				for (size_t level = 0; level < look.toonBandFills.size() && level < 16; ++level) {
					for (uint32_t code = 0; code < std::size(kBandFillNames); ++code) {
						if (look.toonBandFills[level] == kBandFillNames[code]) { constants.bandFills |= code << (level * 2); }
					}
				}
				constants.halftoneSize = look.halftoneSize;
				constants.halftoneAngle = look.halftoneAngle;
				constants.halftoneDot = look.halftoneDot;
				constants.hatchSpacing = look.hatchSpacing;
				constants.hatchWidth = look.hatchWidth;
				constants.hatchAngle = look.hatchAngle;
				auto textureOr = [&](uint32_t handle, uint32_t flag) {
					if (handle == UINT32_MAX) { return textures->GetSrvHandleGPU(gpu_->whiteTexture); }
					constants.textureFlags |= flag;
					return textures->GetSrvHandleGPU(handle);
				};
				commandList->SetGraphicsRootDescriptorTable(4, textures->GetSrvHandleGPU(part.baseColorTexture));
				// 材質の部品で値を決めたときは、ファイルの金属っぽさ・ざらつきのテクスチャは使わない（値がそのまま見えるように）
				commandList->SetGraphicsRootDescriptorTable(5, textureOr(material ? UINT32_MAX : part.metallicRoughnessTexture, 1));
				commandList->SetGraphicsRootDescriptorTable(6, textureOr(part.normalTexture, 2));
				commandList->SetGraphicsRootDescriptorTable(7, textureOr(material ? UINT32_MAX : part.emissiveTexture, 4));
				commandList->SetGraphicsRootDescriptorTable(8, textureOr(part.occlusionTexture, 8));
				const auto upload = dx->AllocateUpload(sizeof(constants));
				std::memcpy(upload.cpu, &constants, sizeof(constants));
				commandList->SetGraphicsRootConstantBufferView(0, upload.gpu);
				if (part.indexed) {
					commandList->DrawIndexedInstanced(part.count, 1, part.indexOffset, 0, 0);
				} else {
					commandList->DrawInstanced(part.count, 1, 0, 0);
				}
				// 描いた三角形の数を数える
				triangles += part.count / 3;
			});
		}
		// 半透明が1つも無かったときは、ここで描く
		if (!outlinesDrawn) { drawOutlines(); }
		Model::PostDraw();
		Model::SetRaytracingScene(0);

		// 描いた数とパイプラインの設定し直しの回数が変わったときだけログに出す（画面を見ずに描けているか確かめる手がかり）
		// カリングで外した数は毎フレーム動くので、ログには出さず窓口（render.stats）で読む
		lastCulled_ = static_cast<int>(queue.Items().size()) - drawn;
		lastTriangles_ = triangles;
		if (drawn != lastDrawn_ || pipelineChanges != lastPipelineChanges_) {
			lastDrawn_ = drawn;
			lastPipelineChanges_ = pipelineChanges;
			Log("[Render] drawing " + std::to_string(drawn) + " mesh(es), " + std::to_string(pipelineChanges) + " pipeline bind(s)\n");
		}
	}

	//=============================================================================
	// Render システム: エディタのクリックで選ぶ
	//=============================================================================


	namespace {
		// ===== 光線と箱 =====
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

		// ===== 光線と三角形 =====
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

		// ===== 頂点の位置 =====
		Vector3 Position(const ModelData::VertexData& v) { return { v.position.x, v.position.y, v.position.z }; }

		// ===== 頂点を全部囲む箱 =====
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

	// ===== 描いているモデルを囲む箱 =====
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

	// ===== 光線が当たるモデルを近い順に =====
	std::vector<RenderSystem::PickHit> RenderSystem::Pick(World& world, const Vector3& origin, const Vector3& direction) {
		std::vector<PickHit> hits;
		for (auto& [id, proxy] : proxies_) {
			Entity* entity = world.Find(id);
			const TransformComponent* transform = entity ? entity->Get<TransformComponent>() : nullptr;
			const ModelData* data = proxy->model ? proxy->model->GetModelData() : nullptr;
			MyMath::AABB bounds{};
			if (!transform || !transform->runtime.computed || !data || !GetLocalBounds(id, bounds)) { continue; }

			// 光線をモデルのローカルへ。向きは長さをそろえない（ローカルの t がそのままワールドの距離になる）
			// --- 光線をモデルのローカルへ・箱で絞る ---
			const MyMath::Matrix4x4 toLocal = MyMath::Inverse(transform->runtime.world);
			const Vector3 o = MyMath::TransformVectorByMatrix(origin, toLocal);
			const Vector3 d = MyMath::TransformNormal(direction, toLocal);
			float tBox = 0.0f;
			if (!RayBox(o, d, bounds, tBox)) { continue; }

			// --- 三角形に当てて、いちばん近い所 ---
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
