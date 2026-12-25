#include "EffectDrawer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <map>
#include <numbers>

#include "EffectAsset.h"
#include "EffectGpuParticles.h"
#include "EffectInstance.h"
#include "3D/Model.h"
#include "ECS/GameClock.h"
#include "ECS/Systems.h"
#include "Base/AssetPath.h"
#include "Base/GraphicsDevice.h"
#include "Base/Logger.h"
#include "Graphics/GraphicsPipeline.h"
#include "Graphics/TextureManager.h"

using MyMath::Matrix4x4;
using MyMath::Vector2;
using MyMath::Vector3;
using MyMath::Vector4;

namespace EwanEngine {

	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		constexpr std::string_view kEnginePrefix = "engine:";
		/// <summary>1回の描画で描く物の上限（板・輪・モデルの数、帯の頂点の数）。フレームのリングは 4MB</summary>
		constexpr size_t kMaxInstances = 16384;
		constexpr size_t kMaxRibbonVertices = 16384;
		/// <summary>EffectRing.VS.hlsl の kSegments と同じ（輪1つ = 48 × 6 頂点）</summary>
		constexpr uint32_t kRingSegments = 48;
		constexpr float kDegToRad = std::numbers::pi_v<float> / 180.0f;

		// --- GPU へ送る並び。EffectCommon.hlsli と各 VS と同じ（16 バイトずつ）。**片方を変えたらもう片方も** ---
		struct SurfaceGpu {
			Vector4 color;       // 線形の色 × 明るさ、a は不透明度
			Vector4 uvRect;      // 絵の使う所（左上 xy・大きさ zw）
			float dissolve;
			float edgeWidth;
			uint32_t flags;
			float rimPower;
			Vector4 edge;        // xyz 溶ける縁の色（線形 × 明るさ）、w 縁の光の強さ
		};
		static_assert(sizeof(SurfaceGpu) == 64, "EffectCommon.hlsli の Surface と大きさが違います");

		struct SpriteGpu {
			Vector3 position;
			float rotation;      // ラジアン
			Vector2 size;        // 横・縦（m）
			Vector2 pad0;
			Vector3 axis;        // 動く向き（kFlagVelocity）
			float pad1;
			SurfaceGpu surface;
		};
		static_assert(sizeof(SpriteGpu) == 112, "EffectSprite.VS.hlsl の Sprite と大きさが違います");

		/// <summary>ring と model で共有（model は半径と開きを使わない）</summary>
		struct MeshGpu {
			Matrix4x4 world;
			float innerRadius;
			float outerRadius;
			float arc;           // ラジアン
			float pad;
			SurfaceGpu surface;
		};
		static_assert(sizeof(MeshGpu) == 144, "EffectRing.VS.hlsl / EffectModel.VS.hlsl の MeshInstance と大きさが違います");

		struct RibbonVertexGpu {
			Vector3 position;
			float pad0;
			Vector2 shapeUV;
			Vector2 pad1;
			SurfaceGpu surface;
		};
		static_assert(sizeof(RibbonVertexGpu) == 96, "EffectRibbon.VS.hlsl の RibbonVertex と大きさが違います");

		struct CameraGpu {
			Matrix4x4 viewProjection;
			Vector3 right;
			float pad0;
			Vector3 up;
			float pad1;
			Vector3 position;
			float pad2;
		};
		static_assert(sizeof(CameraGpu) == 112, "EffectCommon.hlsli の Camera と大きさが違います");

		constexpr uint32_t kFlagSoftCircle = 1u;
		constexpr uint32_t kFlagSoftBand = 2u;
		constexpr uint32_t kFlagVelocity = 4u;
		constexpr uint32_t kFlagRimAlpha = 8u;
		constexpr uint32_t kFlagHasNormal = 16u;

		// ===== sRGB の色を線形に =====
		/// <summary>JSON の色は sRGB。光の足し算は線形で</summary>
		float ToLinear(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }

		// ===== ファイルがあるか（UTF-8 のパス） =====
		bool FileExists(const std::string& utf8Path) {
			const std::u8string u8(utf8Path.begin(), utf8Path.end());
			std::error_code ec;
			return std::filesystem::exists(std::filesystem::path(u8), ec);
		}

		// ===== 粒の見た目の値を GPU の並びにする =====
		/// <summary>見た目の項目を、この粒のこの時の値にする。shapeFlag は絵が無いときの形</summary>
		SurfaceGpu MakeSurface(const EffectNode& node, const EffectInstance::Particle& p, uint32_t shapeFlag) {
			// --- 色 ---
			const EffectRenderer& rd = node.renderer;
			const float t = p.LifeRatio();
			const Vector4 c = node.color.Evaluate(t, p.seed);
			const float intensity = node.intensity.Evaluate(t, p.seed);
			const float seconds = p.age * GameClock::kFrameSeconds;

			SurfaceGpu s{};
			s.color = { ToLinear(c.x) * intensity, ToLinear(c.y) * intensity, ToLinear(c.z) * intensity, (std::clamp)(c.w, 0.0f, 1.0f) };

			// --- 絵の使う所 ---
			// パラパラ漫画: 寿命の間に1回通すか、決めた速さで繰り返す
			s.uvRect = { 0.0f, 0.0f, 1.0f, 1.0f };
			if (rd.IsFlipbook()) {
				const int count = rd.flipbookCount > 0 ? rd.flipbookCount : rd.flipbookColumns * rd.flipbookRows;
				int frame = rd.flipbookOverLife
					? (std::min)(static_cast<int>(t * static_cast<float>(count)), count - 1)
					: static_cast<int>(seconds * rd.flipbookFps) % count;
				frame = (std::max)(frame, 0);
				const float w = 1.0f / static_cast<float>(rd.flipbookColumns);
				const float h = 1.0f / static_cast<float>(rd.flipbookRows);
				s.uvRect = { static_cast<float>(frame % rd.flipbookColumns) * w, static_cast<float>(frame / rd.flipbookColumns) * h, w, h };
			}
			// 絵の流れ（1 秒に絵の何枚分）。大きくなりすぎないよう 1 で折り返す（絵は繰り返して読む）
			s.uvRect.x += std::fmod(rd.uvScroll.x * seconds, 1.0f);
			s.uvRect.y += std::fmod(rd.uvScroll.y * seconds, 1.0f);

			// --- ディゾルブ・縁の光・形の印 ---
			s.dissolve = (std::clamp)(node.dissolve.Evaluate(t, p.seed), 0.0f, 1.0f);
			s.edgeWidth = rd.dissolveEdgeWidth;
			const Vector3& e = rd.dissolveEdgeColor;
			s.edge = { ToLinear(e.x) * rd.dissolveEdgeIntensity, ToLinear(e.y) * rd.dissolveEdgeIntensity, ToLinear(e.z) * rd.dissolveEdgeIntensity, rd.rimIntensity };
			s.rimPower = rd.rimPower;
			if (rd.texture.empty()) { s.flags |= shapeFlag; }
			if (rd.rimAlpha) { s.flags |= kFlagRimAlpha; }
			return s;
		}

		// ===== 粒の向きの回転 =====
		/// <summary>粒の向き: ノードの angles（度）を親の向き（粒の軸）に重ねた回転（行ベクトルの流儀の 3x3 を 4x4 で）</summary>
		Matrix4x4 ParticleRotation(const EffectNode& node, const EffectInstance::Particle& p) {
			const Vector3 a = node.angles.Evaluate(p.LifeRatio(), p.seed) * kDegToRad;
			const Matrix4x4 local = MyMath::MakeRotateMatrix(MyMath::MakeQuaternionFromEuler(a));
			// 親の軸を行に並べた行列（行ベクトルなので、ローカルの X・Y・Z をそれぞれ親の軸へ写す）。local → 親の順に掛ける
			Matrix4x4 basis = MyMath::MakeIdentity4x4();
			basis.m[0][0] = p.axisX.x; basis.m[0][1] = p.axisX.y; basis.m[0][2] = p.axisX.z;
			basis.m[1][0] = p.axisY.x; basis.m[1][1] = p.axisY.y; basis.m[1][2] = p.axisY.z;
			basis.m[2][0] = p.axisZ.x; basis.m[2][1] = p.axisZ.y; basis.m[2][2] = p.axisZ.z;
			return MyMath::Multiply(local, basis);
		}

		// ===== 粒のワールド行列 =====
		/// <summary>伸び × 回転 × 場所</summary>
		Matrix4x4 ParticleWorld(const Matrix4x4& rotation, const Vector3& scale, const Vector3& position) {
			Matrix4x4 m = MyMath::Multiply(MyMath::MakeScaleMatrix(scale), rotation);
			m.m[3][0] = position.x;
			m.m[3][1] = position.y;
			m.m[3][2] = position.z;
			return m;
		}

		// ===== 長さ1に（長さが無ければ代わりの向き） =====
		Vector3 SafeNormalize(const Vector3& v, const Vector3& fallback) {
			const float length = MyMath::Length(v);
			return length > 1e-6f ? v / length : fallback;
		}
	}

	//=============================================================================
	// カメラ
	//=============================================================================


	// ===== ビューと射影の行列から作る =====
	EffectCamera EffectCamera::FromMatrices(const Matrix4x4& view, const Matrix4x4& projection) {
		// ビューの逆＝カメラのワールド行列。行ベクトルの流儀なので1行目が右、2行目が上、4行目が場所
		const Matrix4x4 world = MyMath::Inverse(view);
		EffectCamera camera;
		camera.viewProjection = MyMath::Multiply(view, projection);
		camera.right = { world.m[0][0], world.m[0][1], world.m[0][2] };
		camera.up = { world.m[1][0], world.m[1][1], world.m[1][2] };
		camera.position = { world.m[3][0], world.m[3][1], world.m[3][2] };
		return camera;
	}

	//=============================================================================
	// 作る・壊す
	//=============================================================================


	// ===== 作る =====
	EffectDrawer::EffectDrawer() = default;

	// ===== 壊す（GPU の物は使い終わってから捨てる） =====
	EffectDrawer::~EffectDrawer() {
		// 前のフレームはまだ GPU が描いているかもしれない。モデルは GPU が使い終わってから捨てる
		GraphicsDevice* dx = GraphicsDevice::GetInstance();
		for (auto& [name, model] : models_) { dx->DeferDelete(std::move(model)); }
		dx->DeferDelete(std::move(gpu_));
	}

	//=============================================================================
	// 更新の側（読み込みと GPU の粒の頼み）
	//=============================================================================


	// ===== エフェクトが使う絵とモデルを読んでおく =====
	void EffectDrawer::Prepare(const EffectAsset& asset) {
		if (whiteTexture_ == UINT32_MAX) { Texture(""); }
		for (const EffectNode& node : asset.nodes) {
			if (node.renderer.type == EffectRenderer::Type::kNone) { continue; }
			Texture(node.renderer.texture);
			if (node.renderer.type == EffectRenderer::Type::kModel) { LoadModel(node.renderer.model); }
			if (!node.gpu) { continue; }
			if (!gpu_) { gpu_ = std::make_unique<EffectGpuParticles>(); }
			if (node.shape.type == EffectShape::Type::kModel) {
				Model* model = LoadModel(node.shape.model);
				const ModelData* data = model ? model->GetModelData() : nullptr;
				if (data) {
					gpu_->AddModelPoints(node.shape.model, *data);
				} else if (model && reported_.insert("shape:" + node.shape.model).second) {
					ReportProblem("[Effect] shape model has no geometry to read: " + node.shape.model + "\n");
				}
			}
		}
	}

	// ===== GPU の粒の頼みを受け取る =====
	void EffectDrawer::CollectGpu(EffectInstance& instance) {
		std::vector<EffectInstance::GpuEmit> emits = instance.TakeGpuEmits();
		if (emits.empty() || !gpu_) { return; }
		TextureManager* textures = TextureManager::GetInstance();
		for (const EffectInstance::GpuEmit& emit : emits) {
			const std::string& texture = instance.Asset().nodes[emit.node].renderer.texture;
			gpu_->AddEmit(instance.AssetPtr(), emit, textures->GetSrvIndex(Texture(texture)));
		}
	}

	// ===== 更新1回ぶんの区切り =====
	void EffectDrawer::EndGpuStep(float gameFrames, float ignoreHitStopFrames, float unscaledFrames) {
		if (gpu_) { gpu_->EndStep(gameFrames, ignoreHitStopFrames, unscaledFrames); }
	}

	// ===== GPU の粒を全部消す =====
	void EffectDrawer::ClearGpu() {
		if (gpu_) { gpu_->Clear(); }
	}

	// ===== GPU で生きている粒の数 =====
	uint32_t EffectDrawer::GetGpuAlive() const { return gpu_ ? gpu_->GetAlive() : 0u; }

	//=============================================================================
	// 絵とモデルを読む
	//=============================================================================


	// ===== 名前で絵を読む（無ければ白） =====
	uint32_t EffectDrawer::Texture(const std::string& name) {
		TextureManager* textures = TextureManager::GetInstance();
		if (whiteTexture_ == UINT32_MAX) { whiteTexture_ = textures->Load(EngineAsset("resources/white1x1.png")); }
		if (name.empty()) { return whiteTexture_; }
		if (auto it = textures_.find(name); it != textures_.end()) { return it->second; }
		const std::string path = name.starts_with(kEnginePrefix) ? EngineAsset("resources/" + name.substr(kEnginePrefix.size())) : name;
		uint32_t handle = whiteTexture_;
		if (FileExists(path)) {
			handle = textures->Load(path);
		} else if (reported_.insert("texture:" + name).second) {
			ReportProblem("[Effect] texture not found: " + name + " (" + path + ")\n");
		}
		textures_.emplace(name, handle);
		return handle;
	}

	// ===== 名前でモデルを読む =====
	Model* EffectDrawer::LoadModel(const std::string& name) {
		if (auto it = models_.find(name); it != models_.end()) { return it->second.get(); }
		std::unique_ptr<Model> model = name.empty() ? nullptr : LoadEcsModel(name);
		if (!model && reported_.insert("model:" + name).second) {
			ReportProblem("[Effect] model not found: " + name + " (\"engine:sphere\" or resources/" + name + "/" + name + ".glb)\n");
		}
		return models_.emplace(name, std::move(model)).first->second.get();
	}

	//=============================================================================
	// 描画
	//=============================================================================


	// ===== 描き方ごとにまとめて描く =====
	int EffectDrawer::Draw(const std::vector<const EffectInstance*>& instances, const EffectCamera& view, const std::vector<bool>* hiddenNodes) {
		int drawn = 0;
		// --- GPU の粒 ---
		// GPU の粒が先。エンティティが消えた後の粒は instances に無いので、CPU の物より前で描く（GPU と CPU の粒の間は並ばない）
		if (gpu_) {
			for (const EffectInstance* instance : instances) {
				if (instance) { gpu_->SetHidden(instance->Asset(), hiddenNodes); }
			}
			gpu_->Draw(view);
		}
		if (whiteTexture_ == UINT32_MAX || instances.empty()) { return 0; } // まだ何も Prepare していない

		// --- カメラ ---
		CameraGpu camera{};
		camera.viewProjection = view.viewProjection;
		camera.right = view.right;
		camera.up = view.up;
		camera.position = view.position;

		// --- 集める。描き方ごとの並びに入れ、並べ替えの札（Item）だけを1つの列にする ---
		enum class Kind : uint32_t { kSprite, kRing, kModel, kRibbon };
		struct Item {
			uint64_t key;
			Kind kind;
			BlendMode blend;
			/// <summary>絵。UINT32_MAX はモデルのファイルの絵</summary>
			uint32_t texture;
			Model* model;
			/// <summary>描き方ごとの並びの中の番号（帯は頂点の始まり）と、帯の頂点の数</summary>
			uint32_t index;
			uint32_t count;
		};
		std::vector<Item> items;
		std::vector<SpriteGpu> sprites;
		std::vector<MeshGpu> meshes;
		std::vector<RibbonVertexGpu> ribbonVertices;
		std::unordered_map<const Model*, uint32_t> modelIds;

		auto pushItem = [&](Kind kind, const EffectRenderer& rd, uint32_t texture, Model* model, const Vector3& center, uint32_t index, uint32_t count) {
			Item item{ 0, kind, rd.blend == "normal" ? BlendMode::kNormal : BlendMode::kAdd, texture, model, index, count };
			if (item.blend == BlendMode::kNormal) {
				// 半透明は奥から手前へ（遠い物ほど札が小さい）
				const Vector3 d = center - camera.position;
				const float depth = (std::min)(MyMath::Dot(d, d), 1.0e9f);
				item.key = 0xFFFFFFFFull - static_cast<uint64_t>(depth / 1.0e9f * 4294967000.0f);
			} else {
				// 加算は順番に関係ないので、描き方 → モデル → 絵でまとめる（帯は1本ずつなので最後）
				const uint32_t modelId = model ? modelIds.try_emplace(model, static_cast<uint32_t>(modelIds.size())).first->second : 0;
				item.key = (1ull << 63) | (static_cast<uint64_t>(kind) << 56) | (static_cast<uint64_t>(modelId & 0xFFFFu) << 32) | texture;
			}
			items.push_back(item);
		};

		auto collect = [&](const EffectInstance* instance) {
			const EffectAsset& asset = instance->Asset();
			// 帯は同じ出口の粒を出た順につなぐので、出口ごとに集めておく
			std::map<std::pair<uint32_t, uint32_t>, std::vector<const EffectInstance::Particle*>> ribbons;

			for (const EffectInstance::Particle& p : instance->Particles()) {
				if (!p.alive) { continue; }
				if (hiddenNodes && p.node < hiddenNodes->size() && (*hiddenNodes)[p.node]) { continue; }
				const EffectNode& node = asset.nodes[p.node];
				const EffectRenderer& rd = node.renderer;
				const float t = p.LifeRatio();
				switch (rd.type) {
				case EffectRenderer::Type::kSprite: {
					if (sprites.size() >= kMaxInstances) { break; }
					const float size = node.size.Evaluate(t, p.seed);
					if (size <= 0.0f) { break; }
					SpriteGpu s{};
					s.position = p.worldPosition;
					s.rotation = node.rotation.Evaluate(t, p.seed) * kDegToRad;
					s.size = { size, size };
					s.surface = MakeSurface(node, p, kFlagSoftCircle);
					if (rd.align == "velocity") {
						const float speed = MyMath::Length(p.worldVelocity);
						if (speed > 1e-4f) {
							s.surface.flags |= kFlagVelocity;
							s.axis = p.worldVelocity / speed;
							s.size.y = size + speed * rd.stretchSeconds;
						}
					}
					if (s.surface.color.w <= 0.0f) { break; }
					pushItem(Kind::kSprite, rd, textures_.contains(rd.texture) ? textures_[rd.texture] : whiteTexture_, nullptr, p.worldPosition, static_cast<uint32_t>(sprites.size()), 1);
					sprites.push_back(s);
					break;
				}
				case EffectRenderer::Type::kRing:
				case EffectRenderer::Type::kModel: {
					if (meshes.size() >= kMaxInstances) { break; }
					const bool ring = rd.type == EffectRenderer::Type::kRing;
					Model* model = nullptr;
					if (!ring) {
						auto it = models_.find(rd.model);
						if (it == models_.end() || !it->second) { break; }
						model = it->second.get();
					}
					MeshGpu m{};
					// 輪の大きさは半径で決める（size は掛けない）。モデルは size × scale
					const Vector3 scale = node.scale.Evaluate(t, p.seed) * (ring ? 1.0f : node.size.Evaluate(t, p.seed));
					m.world = ParticleWorld(ParticleRotation(node, p), scale, p.worldPosition);
					m.innerRadius = rd.innerRadius.Evaluate(t, p.seed);
					m.outerRadius = rd.outerRadius.Evaluate(t, p.seed);
					m.arc = (std::clamp)(rd.arcDegrees.Evaluate(t, p.seed), 0.0f, 360.0f) * kDegToRad;
					m.surface = MakeSurface(node, p, ring ? kFlagSoftBand : 0u);
					m.surface.flags |= kFlagHasNormal;
					if (m.surface.color.w <= 0.0f) { break; }
					const uint32_t texture = rd.texture.empty() && !ring ? UINT32_MAX
						: (textures_.contains(rd.texture) ? textures_[rd.texture] : whiteTexture_);
					pushItem(ring ? Kind::kRing : Kind::kModel, rd, texture, model, p.worldPosition, static_cast<uint32_t>(meshes.size()), 1);
					meshes.push_back(m);
					break;
				}
				case EffectRenderer::Type::kRibbon:
					ribbons[{ p.node, p.emitter }].push_back(&p);
					break;
				default:
					break;
				}
			}

			// 帯: 古い順につなぎ、点ごとに幅の向きを決めて2頂点
			for (auto& [key, points] : ribbons) {
				if (points.size() < 2 || ribbonVertices.size() + points.size() * 2 > kMaxRibbonVertices) { continue; }
				std::sort(points.begin(), points.end(), [](const auto* a, const auto* b) { return a->order < b->order; });
				const EffectNode& node = asset.nodes[key.first];
				const EffectRenderer& rd = node.renderer;
				const uint32_t first = static_cast<uint32_t>(ribbonVertices.size());
				const size_t n = points.size();
				for (size_t i = 0; i < n; ++i) {
					const EffectInstance::Particle& p = *points[i];
					const float half = node.size.Evaluate(p.LifeRatio(), p.seed) * 0.5f;
					Vector3 side;
					if (rd.align == "local") {
						// 幅は粒の上（+Y）の向き。剣の軌跡なら、剣の刃に沿った向きを上にしておく
						const Matrix4x4 r = ParticleRotation(node, p);
						side = Vector3{ r.m[1][0], r.m[1][1], r.m[1][2] };
					} else {
						// 幅はカメラから見て、帯の進む向きに直角
						const Vector3 prev = points[i > 0 ? i - 1 : i]->worldPosition;
						const Vector3 next = points[i + 1 < n ? i + 1 : i]->worldPosition;
						const Vector3 tangent = next - prev;
						side = SafeNormalize(MyMath::Cross(tangent, camera.position - p.worldPosition), camera.up);
					}
					// u は新しい所が 0、古い所が 1（絵を流すと、新しい所から古い所へ流れる）
					const float u = 1.0f - static_cast<float>(i) / static_cast<float>(n - 1);
					const SurfaceGpu surface = MakeSurface(node, p, kFlagSoftBand);
					ribbonVertices.push_back({ p.worldPosition - side * half, 0.0f, { u, 0.0f }, {}, surface });
					ribbonVertices.push_back({ p.worldPosition + side * half, 0.0f, { u, 1.0f }, {}, surface });
				}
				const uint32_t texture = textures_.contains(rd.texture) ? textures_[rd.texture] : whiteTexture_;
				pushItem(Kind::kRibbon, rd, texture, nullptr, points.back()->worldPosition, first, static_cast<uint32_t>(n * 2));
			}
		};
		for (const EffectInstance* instance : instances) {
			if (instance) { collect(instance); }
		}
		if (items.empty()) { return 0; }
		std::stable_sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.key < b.key; });

		// --- 描く。同じ描き方・ブレンド・絵・モデルが続く所を1回にまとめ、その分の並びをフレームのリングに書く ---
		GraphicsDevice* dx = GraphicsDevice::GetInstance();
		GraphicsPipeline* pipelines = GraphicsPipeline::GetInstance();
		TextureManager* textures = TextureManager::GetInstance();
		ID3D12GraphicsCommandList* commandList = dx->GetCommandList();
		const auto cameraUpload = dx->AllocateUpload(sizeof(CameraGpu));
		std::memcpy(cameraUpload.cpu, &camera, sizeof(CameraGpu));
		// Kind の並びと同じ順
		static constexpr std::array<const char*, 4> kPipelines = { "EffectSprite", "EffectRing", "EffectModel", "EffectRibbon" };

		int boundKind = -1;
		size_t begin = 0;
		while (begin < items.size()) {
			const Item& head = items[begin];
			size_t end = begin + 1;
			if (head.kind != Kind::kRibbon) {
				while (end < items.size() && items[end].kind == head.kind && items[end].blend == head.blend
					&& items[end].texture == head.texture && items[end].model == head.model) { ++end; }
			}
			const char* pipeline = kPipelines[static_cast<uint32_t>(head.kind)];
			if (boundKind != static_cast<int>(head.kind)) {
				ID3D12RootSignature* rootSignature = pipelines->GetRootSignature(pipeline);
				if (!rootSignature) { begin = end; continue; }
				commandList->SetGraphicsRootSignature(rootSignature);
				commandList->SetGraphicsRootConstantBufferView(0, cameraUpload.gpu);
				commandList->IASetPrimitiveTopology(head.kind == Kind::kRibbon ? D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP : D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
				boundKind = static_cast<int>(head.kind);
			}
			commandList->SetPipelineState(pipelines->GetPipelineState(pipeline, head.blend));
			const UINT instanceCount = static_cast<UINT>(end - begin);

			switch (head.kind) {
			case Kind::kSprite: {
				const auto upload = dx->AllocateUpload(sizeof(SpriteGpu) * instanceCount);
				SpriteGpu* out = static_cast<SpriteGpu*>(upload.cpu);
				for (size_t i = begin; i < end; ++i) { *out++ = sprites[items[i].index]; }
				commandList->SetGraphicsRootShaderResourceView(1, upload.gpu);
				commandList->SetGraphicsRootDescriptorTable(2, textures->GetSrvHandleGPU(head.texture));
				commandList->DrawInstanced(6, instanceCount, 0, 0);
				break;
			}
			case Kind::kRing:
			case Kind::kModel: {
				const auto upload = dx->AllocateUpload(sizeof(MeshGpu) * instanceCount);
				MeshGpu* out = static_cast<MeshGpu*>(upload.cpu);
				for (size_t i = begin; i < end; ++i) { *out++ = meshes[items[i].index]; }
				commandList->SetGraphicsRootShaderResourceView(1, upload.gpu);
				if (head.kind == Kind::kRing) {
					commandList->SetGraphicsRootDescriptorTable(2, textures->GetSrvHandleGPU(head.texture));
					commandList->DrawInstanced(kRingSegments * 6, instanceCount, 0, 0);
					break;
				}
				if (!head.model->BindGeometry(commandList)) { break; }
				head.model->ForEachVisibleSubMesh([&](const Model::PbrSubMesh& part) {
					// 絵を決めていなければ、モデルのファイルの色の絵
					const uint32_t texture = head.texture == UINT32_MAX ? part.baseColorTexture : head.texture;
					commandList->SetGraphicsRootDescriptorTable(2, textures->GetSrvHandleGPU(texture));
					if (part.indexed) {
						commandList->DrawIndexedInstanced(part.count, instanceCount, part.indexOffset, 0, 0);
					} else {
						commandList->DrawInstanced(part.count, instanceCount, 0, 0);
					}
				});
				break;
			}
			case Kind::kRibbon: {
				const auto upload = dx->AllocateUpload(sizeof(RibbonVertexGpu) * head.count);
				std::memcpy(upload.cpu, &ribbonVertices[head.index], sizeof(RibbonVertexGpu) * head.count);
				commandList->SetGraphicsRootShaderResourceView(1, upload.gpu);
				commandList->SetGraphicsRootDescriptorTable(2, textures->GetSrvHandleGPU(head.texture));
				commandList->DrawInstanced(head.count, 1, 0, 0);
				break;
			}
			}
			drawn += static_cast<int>(instanceCount);
			begin = end;
		}
		return drawn;
	}
}
