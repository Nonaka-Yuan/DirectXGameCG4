#include "EffectGpuParticles.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>

#include "EffectAsset.h"
#include "EffectDrawer.h"
#include "3D/Model.h"
#include "ECS/GameClock.h"
#include "Base/AssetPath.h"
#include "Base/GraphicsDevice.h"
#include "Base/GpuCheck.h"
#include "Base/Logger.h"
#include "Graphics/GraphicsPipeline.h"
#include "Graphics/ShaderCompiler.h"

using MyMath::Matrix4x4;
using MyMath::Vector2;
using MyMath::Vector3;
using MyMath::Vector4;

namespace EwanEngine {

	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		// --- GPU へ送る並び。shaders/EffectParticle.hlsli などと同じ（16 バイトずつ）。**片方を変えたらもう片方も** ---
		struct ParticleGpu {
			Vector3 position; float age;
			Vector3 direction; float life;
			Vector3 force; uint32_t seed;
			Vector3 worldVelocity; uint32_t slot;
			Vector3 origin; float size;
			Vector4 color;
			float rotation; float dissolve; std::array<float, 2> pad;
			/// <summary>出た時の親の向き（クォータニオン。velocity・風・渦を回す）</summary>
			Vector4 frameRotation;
		};
		static_assert(sizeof(ParticleGpu) == 128, "EffectParticle.hlsli の Particle と大きさが違います");

		struct ValueGpu {
			Vector4 a, b, c, d;
			uint32_t kind = 0, ease = 0, salt = 0, curve = 0;
			uint32_t fromRandom = 0, toRandom = 0, perComponent = 0, pad = 0;
		};
		static_assert(sizeof(ValueGpu) == 96, "EffectParticle.hlsli の Value と大きさが違います");

		struct StepConstantsGpu {
			Matrix4x4 viewProjection;
			Vector3 cameraPosition; uint32_t maxParticles;
			Vector4 seconds;
			Vector4 times;
			uint32_t emitTotal; uint32_t recordCount; std::array<float, 2> pad;
		};
		static_assert(sizeof(StepConstantsGpu) == 128, "EffectParticle.hlsli の StepConstants と大きさが違います");

		struct SurfacePointGpu { Vector4 position; Vector4 normal; };

		/// <summary>EffectParticle.hlsli の kCurveSamples と同じ</summary>
		constexpr uint32_t kCurveSamples = 33;
		constexpr uint32_t kSortBuckets = 16384;
		/// <summary>ノードの表の行数</summary>
		constexpr uint32_t kMaxSlots = 128;
		/// <summary>1回の描画で流す計算の回数の上限。超えたら隣どうしをまとめる（エディタで遠くへ飛んだとき）</summary>
		constexpr size_t kMaxSteps = 240;
		/// <summary>1回の計算で受ける出す頼みの数（フレームのリングに入る大きさ）</summary>
		constexpr size_t kMaxEmitRecords = 8192;
		constexpr uint32_t kPointsPerModel = 4096;
		constexpr uint32_t kMaxPoints = 65536;
		constexpr uint32_t kArgsSize = 56;
		constexpr uint32_t kCountersSize = 32;
		/// <summary>粒が消えてから表の行を手放すまでの余裕（フレーム）</summary>
		constexpr float kSlotMarginFrames = 5.0f;

		// shaders/EffectParticleHousekeeping.CS.hlsl の gPass.mode
		constexpr uint32_t kModeReset = 0, kModeBeginSimulate = 1, kModeEndSimulate = 2, kModeBeginCull = 3, kModeEndCull = 4;
		// EffectParticle.hlsli の args の場所
		constexpr uint32_t kArgsPass = 0, kArgsScatter = 12, kArgsDrawAdd = 24, kArgsDrawNormal = 40;
		// EffectParticle.hlsli の kParam...
		constexpr uint32_t kParamSoftCircle = 1u, kParamAlignVelocity = 2u, kParamBlendNormal = 4u, kParamHidden = 8u;

		// ルートの並び（全部のコンピュートシェーダで同じ）
		enum RootIndex : UINT {
			kRootStep, kRootPass, kRootRecords, kRootParams, kRootCurves, kRootPoints,
			kRootParticles, kRootDead, kRootAlive, kRootAliveNext, kRootCounters, kRootDrawAdd, kRootNormalRaw, kRootArgs, kRootHistogram, kRootKeys, kRootDrawNormal,
			kRootCount,
		};

		// ===== 値を Vector4 に広げる（float・Vector3・Vector4 の3つ） =====
		Vector4 ToVector4(float v) { return { v, 0.0f, 0.0f, 0.0f }; }
		Vector4 ToVector4(const Vector3& v) { return { v.x, v.y, v.z, 0.0f }; }
		Vector4 ToVector4(const Vector4& v) { return v; }

		// ===== sRGB の色を線形に =====
		float ToLinear(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }

		// ===== エフェクトの値を GPU の形にする =====
		/// <summary>値を GPU の形へ。曲線は決まった数の点の表にして curves に足す（種によらない）</summary>
		template <class T>
		ValueGpu MakeValue(const EffectValue<T>& value, std::vector<Vector4>& curves) {
			ValueGpu v{};
			v.kind = static_cast<uint32_t>(value.kind);
			v.ease = static_cast<uint32_t>(value.ease);
			v.salt = value.salt;
			v.a = ToVector4(value.a);
			v.b = ToVector4(value.b);
			v.c = ToVector4(value.c);
			v.d = ToVector4(value.d);
			v.fromRandom = value.fromRandom ? 1u : 0u;
			v.toRandom = value.toRandom ? 1u : 0u;
			v.perComponent = std::is_same_v<T, Vector3> ? 1u : 0u;
			if (value.kind == EffectValue<T>::Kind::kCurve) {
				v.curve = static_cast<uint32_t>(curves.size());
				for (uint32_t i = 0; i < kCurveSamples; ++i) {
					curves.push_back(ToVector4(value.Evaluate(static_cast<float>(i) / static_cast<float>(kCurveSamples - 1), 0u)));
				}
			}
			return v;
		}
	}

	//=============================================================================
	// GPU へ送る並びと、中で使う型（宣言は .h）
	//=============================================================================


	struct EffectGpuParticles::EmitRecordGpu {
		std::array<Vector4, 4> frame;
		uint32_t slot, seed, firstSpawn, count, first;
		float overshootFrames;
		std::array<float, 2> pad;
	};

	struct EffectGpuParticles::NodeParamsGpu {
		ValueGpu lifeFrames, speed, velocity, size, rotation, color, intensity, dissolve;
		Vector3 shapeOffset; uint32_t shapeType;
		Vector3 shapeDirection; float shapeRadius;
		Vector3 shapeBox; float shapeSpreadCos;
		uint32_t shapeSurface, shapeRadial, pointOffset, pointCount;
		Vector3 gravity; float drag;
		Vector3 windVelocity; float windStrength;
		Vector3 vortexAxis; float vortexStrength;
		Vector3 vortexCenter; float vortexPull;
		float curlStrength, curlScale, curlSpeed; uint32_t floorMode;
		float floorHeight, floorBounce, floorFriction; uint32_t clock;
		uint32_t flags; float stretchSeconds; uint32_t curveBase; float pad;
	};

	struct EffectGpuParticles::DrawParamsGpu {
		uint32_t textureIndex, flags; float stretchSeconds; uint32_t pad0;
		Vector2 uvScroll; uint32_t flipColumns, flipRows;
		uint32_t flipCount, flipOverLife; float flipFps, edgeWidth;
		Vector3 edgeColor; float pad1;
	};

	struct EffectGpuParticles::Slot {
		bool used = false;
		/// <summary>持っておく（読み直しで表から外れても、粒が消えるまで）</summary>
		std::shared_ptr<const EffectAsset> asset;
		uint32_t node = 0;
		NodeParamsGpu params{};
		DrawParamsGpu draw{};
		std::vector<Vector4> curves;
		/// <summary>粒が全部消えるまでの残り（フレーム。自分の時間の流れで）</summary>
		float framesLeft = 0.0f;
	};

	struct EffectGpuParticles::Step {
		std::array<float, 3> seconds{};
		std::vector<EmitRecordGpu> emits;
	};

	//=============================================================================
	// 作る・壊す
	//=============================================================================


	// ===== 作る（GPU の入れ物とパイプライン） =====
	EffectGpuParticles::EffectGpuParticles() {
		static_assert(sizeof(EmitRecordGpu) == 96, "EffectParticleEmit.CS.hlsl の EmitRecord と大きさが違います");
		static_assert(sizeof(NodeParamsGpu) == 96 * 8 + 16 * 11, "EffectParticle.hlsli の NodeParams と大きさが違います");
		static_assert(sizeof(DrawParamsGpu) == 64, "EffectGpuSprite.VS.hlsl の DrawParams と大きさが違います");
		CreateResources();
		CreatePipelines();
	}

	// ===== 壊す =====
	EffectGpuParticles::~EffectGpuParticles() {
		if (pointsBuffer_ && pointsMapped_) { pointsBuffer_->Unmap(0, nullptr); }
	}

	// ===== GPU の入れ物を作る =====
	void EffectGpuParticles::CreateResources() {
		// --- 粒のプールと一覧（コンピュートが読み書きする UAV） ---
		GraphicsDevice* dx = GraphicsDevice::GetInstance();
		auto create = [&](GpuResource& target, size_t size) {
			target.Attach(dx->CreateUAVBufferResource(size), D3D12_RESOURCE_STATE_COMMON);
		};
		create(particles_, sizeof(ParticleGpu) * kMaxParticles);
		for (GpuResource& list : aliveLists_) { create(list, sizeof(uint32_t) * kMaxParticles); }
		create(deadList_, sizeof(uint32_t) * kMaxParticles);
		create(counters_, kCountersSize);
		create(drawAdd_, sizeof(uint32_t) * kMaxParticles);
		create(drawNormal_, sizeof(uint32_t) * kMaxParticles);
		create(normalRaw_, sizeof(uint32_t) * kMaxParticles);
		create(sortKeys_, sizeof(uint32_t) * kMaxParticles);
		create(histogram_, sizeof(uint32_t) * kSortBuckets);
		create(args_, kArgsSize);

		// --- 生きている数を CPU へ読む入れ物（フレームの枠ごと） ---
		D3D12_HEAP_PROPERTIES heap{};
		heap.Type = D3D12_HEAP_TYPE_READBACK;
		D3D12_RESOURCE_DESC desc{};
		desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		desc.Width = kCountersSize;
		desc.Height = 1;
		desc.DepthOrArraySize = 1;
		desc.MipLevels = 1;
		desc.SampleDesc.Count = 1;
		desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		for (auto& readback : readbacks_) {
			EW_CHECK_HR(dx->GetDevice()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&readback)));
		}
	}

	// ===== コンピュートのパイプラインを作る =====
	void EffectGpuParticles::CreatePipelines() {
		ID3D12Device* device = GraphicsDevice::GetInstance()->GetDevice().Get();

		// --- ルートシグネチャ（全部のコンピュートシェーダで同じ） ---
		std::array<D3D12_ROOT_PARAMETER, kRootCount> parameters = {};
		auto setRoot = [&](UINT index, D3D12_ROOT_PARAMETER_TYPE type, UINT reg) {
			parameters[index].ParameterType = type;
			parameters[index].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
			parameters[index].Descriptor.ShaderRegister = reg;
		};
		setRoot(kRootStep, D3D12_ROOT_PARAMETER_TYPE_CBV, 0);
		parameters[kRootPass].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
		parameters[kRootPass].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
		parameters[kRootPass].Constants.ShaderRegister = 1;
		parameters[kRootPass].Constants.Num32BitValues = 1;
		for (UINT i = 0; i < 4; ++i) { setRoot(kRootRecords + i, D3D12_ROOT_PARAMETER_TYPE_SRV, i); }
		for (UINT i = 0; i < 11; ++i) { setRoot(kRootParticles + i, D3D12_ROOT_PARAMETER_TYPE_UAV, i); }

		D3D12_ROOT_SIGNATURE_DESC rootDesc{};
		rootDesc.NumParameters = kRootCount;
		rootDesc.pParameters = parameters.data();
		Microsoft::WRL::ComPtr<ID3DBlob> signature, error;
		const HRESULT hr = D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, &error);
		if (FAILED(hr) && error) { ReportProblem(std::string("[Effect] root signature: ") + static_cast<const char*>(error->GetBufferPointer()) + "\n"); }
		EW_CHECK_HR(hr);
		EW_CHECK_HR(device->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(), IID_PPV_ARGS(&rootSignature_)));

		// --- コンピュートのパイプライン ---
		ShaderCompiler* compiler = ShaderCompiler::GetInstance();
		auto makePipeline = [&](const wchar_t* file, Microsoft::WRL::ComPtr<ID3D12PipelineState>& out) {
			auto blob = compiler->Compile(EngineAssetW(std::wstring(L"shaders/") + file), L"cs_6_0");
			D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
			desc.pRootSignature = rootSignature_.Get();
			desc.CS = { blob->GetBufferPointer(), blob->GetBufferSize() };
			EW_CHECK_HR(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&out)));
		};
		makePipeline(L"EffectParticleHousekeeping.CS.hlsl", housekeeping_);
		makePipeline(L"EffectParticleEmit.CS.hlsl", emit_);
		makePipeline(L"EffectParticleSimulate.CS.hlsl", simulate_);
		makePipeline(L"EffectParticleCull.CS.hlsl", cull_);
		makePipeline(L"EffectParticleScatter.CS.hlsl", scatter_);

		// --- ExecuteIndirect の引数の形（Dispatch と Draw） ---
		// 回す数・描く数を GPU が args_ に書き、CPU は数を知らないまま流せる
		D3D12_INDIRECT_ARGUMENT_DESC argument{};
		D3D12_COMMAND_SIGNATURE_DESC signatureDesc{};
		signatureDesc.NumArgumentDescs = 1;
		signatureDesc.pArgumentDescs = &argument;
		argument.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH;
		signatureDesc.ByteStride = sizeof(D3D12_DISPATCH_ARGUMENTS);
		EW_CHECK_HR(device->CreateCommandSignature(&signatureDesc, nullptr, IID_PPV_ARGS(&dispatchSignature_)));
		argument.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DRAW;
		signatureDesc.ByteStride = sizeof(D3D12_DRAW_ARGUMENTS);
		EW_CHECK_HR(device->CreateCommandSignature(&signatureDesc, nullptr, IID_PPV_ARGS(&drawSignature_)));
	}

	//=============================================================================
	// 更新の側（頼みを覚える）
	//=============================================================================


	// ===== モデルの表面に点を撒いて覚える =====
	void EffectGpuParticles::AddModelPoints(const std::string& name, const ModelData& data) {
		if (modelPoints_.contains(name)) { return; }
		// --- 三角形の面積の累計 ---
		// 三角形を面積に比例して選び、その中に一様に点を撒く（種は決まっているので毎回同じ）
		std::vector<uint32_t> indices = data.indices;
		if (indices.empty()) {
			indices.resize(data.vertices.size());
			for (size_t i = 0; i < indices.size(); ++i) { indices[i] = static_cast<uint32_t>(i); }
		}
		const size_t triangles = indices.size() / 3;
		auto position = [&](uint32_t i) { const Vector4& p = data.vertices[i].position; return Vector3{ p.x, p.y, p.z }; };
		std::vector<float> cumulative(triangles);
		float total = 0.0f;
		for (size_t t = 0; t < triangles; ++t) {
			const Vector3 a = position(indices[t * 3]);
			const Vector3 e1 = position(indices[t * 3 + 1]) - a;
			const Vector3 e2 = position(indices[t * 3 + 2]) - a;
			total += MyMath::Length(MyMath::Cross(e1, e2)) * 0.5f;
			cumulative[t] = total;
		}
		if (triangles == 0 || total <= 0.0f || pointsUsed_ + kPointsPerModel > kMaxPoints) {
			ReportProblem("[Effect] cannot use model as a shape (no triangles, or too many models): " + name + "\n");
			modelPoints_[name] = { 0u, 0u };
			return;
		}
		// --- 点を撒いて書き足す ---
		GraphicsDevice* dx = GraphicsDevice::GetInstance();
		if (!pointsBuffer_) {
			pointsBuffer_ = dx->CreateBufferResource(sizeof(SurfacePointGpu) * kMaxPoints);
			EW_CHECK_HR(pointsBuffer_->Map(0, nullptr, &pointsMapped_));
		}
		SurfacePointGpu* out = static_cast<SurfacePointGpu*>(pointsMapped_) + pointsUsed_;
		for (uint32_t i = 0; i < kPointsPerModel; ++i) {
			const float pick = EffectRandom01(i, 11u) * total;
			// std::lower_bound は並んだ表を二分探索して、pick 以上の最初の場所を返す（累計の表から三角形を選ぶ）
			const size_t t = (std::min)(static_cast<size_t>(std::lower_bound(cumulative.begin(), cumulative.end(), pick) - cumulative.begin()), triangles - 1);
			const ModelData::VertexData& v0 = data.vertices[indices[t * 3]];
			const ModelData::VertexData& v1 = data.vertices[indices[t * 3 + 1]];
			const ModelData::VertexData& v2 = data.vertices[indices[t * 3 + 2]];
			float u = EffectRandom01(i, 12u);
			float v = EffectRandom01(i, 13u);
			// 平行四辺形の外側の半分に出た点は折り返すと、三角形の中で一様になる（重心座標 w・u・v）
			if (u + v > 1.0f) { u = 1.0f - u; v = 1.0f - v; }
			const float w = 1.0f - u - v;
			const Vector3 p = position(indices[t * 3]) * w + position(indices[t * 3 + 1]) * u + position(indices[t * 3 + 2]) * v;
			Vector3 n = v0.normal * w + v1.normal * u + v2.normal * v;
			const float length = MyMath::Length(n);
			n = length > 1e-6f ? n / length : Vector3{ 0.0f, 1.0f, 0.0f };
			out[i] = { { p.x, p.y, p.z, 1.0f }, { n.x, n.y, n.z, 0.0f } };
		}
		modelPoints_[name] = { pointsUsed_, kPointsPerModel };
		pointsUsed_ += kPointsPerModel;
	}

	// ===== ノードの表の行を引く（無ければ作る） =====
	uint32_t EffectGpuParticles::FindOrAddSlot(const std::shared_ptr<const EffectAsset>& asset, uint32_t nodeIndex, uint32_t textureIndex) {
		const auto key = std::make_pair(asset.get(), nodeIndex);
		if (auto it = slotIndex_.find(key); it != slotIndex_.end()) { return it->second; }

		// --- 空いている行を探す ---
		uint32_t index = UINT32_MAX;
		for (uint32_t i = 0; i < slots_.size(); ++i) {
			if (!slots_[i].used) { index = i; break; }
		}
		if (index == UINT32_MAX) {
			if (slots_.size() >= kMaxSlots) { return UINT32_MAX; }
			index = static_cast<uint32_t>(slots_.size());
			slots_.emplace_back();
		}

		const EffectNode& node = asset->nodes[nodeIndex];
		Slot& slot = slots_[index];
		slot = Slot{};
		slot.used = true;
		slot.asset = asset;
		slot.node = nodeIndex;

		// --- 時間で変わる値 ---
		NodeParamsGpu& p = slot.params;
		p.lifeFrames = MakeValue(node.lifeFrames, slot.curves);
		p.speed = MakeValue(node.speed, slot.curves);
		p.velocity = MakeValue(node.velocity, slot.curves);
		p.size = MakeValue(node.size, slot.curves);
		p.rotation = MakeValue(node.rotation, slot.curves);
		p.color = MakeValue(node.color, slot.curves);
		p.intensity = MakeValue(node.intensity, slot.curves);
		p.dissolve = MakeValue(node.dissolve, slot.curves);

		// --- 出る形 ---
		const EffectShape& shape = node.shape;
		p.shapeOffset = shape.offset;
		p.shapeType = static_cast<uint32_t>(shape.type);
		p.shapeDirection = shape.direction;
		p.shapeRadius = shape.radius;
		p.shapeBox = shape.boxSize;
		p.shapeSpreadCos = shape.spreadDegrees > 0.0f ? std::cos(shape.spreadDegrees * std::numbers::pi_v<float> / 180.0f) : 1.0f;
		p.shapeSurface = shape.surface ? 1u : 0u;
		p.shapeRadial = shape.radial ? 1u : 0u;
		if (shape.type == EffectShape::Type::kModel) {
			if (auto it = modelPoints_.find(shape.model); it != modelPoints_.end()) {
				p.pointOffset = it->second.first;
				p.pointCount = it->second.second;
			}
		}

		// --- 力と時間の流れ ---
		const EffectForces& f = node.forces;
		p.gravity = node.gravity;
		p.drag = f.drag;
		p.windVelocity = f.windVelocity;
		p.windStrength = f.windStrength;
		p.vortexAxis = f.vortexAxis;
		p.vortexStrength = f.vortexStrength;
		p.vortexCenter = f.vortexCenter;
		p.vortexPull = f.vortexPull;
		p.curlStrength = f.curlStrength;
		p.curlScale = f.curlScale;
		p.curlSpeed = f.curlSpeed;
		p.floorMode = static_cast<uint32_t>(f.floor);
		p.floorHeight = f.floorHeight;
		p.floorBounce = f.floorBounce;
		p.floorFriction = f.floorFriction;
		p.clock = asset->time == "unscaled" ? 2u : asset->time == "ignoreHitStop" ? 1u : 0u;

		// --- 描き方 ---
		const EffectRenderer& rd = node.renderer;
		uint32_t flags = 0u;
		if (rd.texture.empty()) { flags |= kParamSoftCircle; }
		if (rd.align == "velocity") { flags |= kParamAlignVelocity; }
		if (rd.blend == "normal") { flags |= kParamBlendNormal; }
		p.flags = flags;
		p.stretchSeconds = rd.stretchSeconds;

		DrawParamsGpu& d = slot.draw;
		d.textureIndex = textureIndex;
		d.flags = flags;
		d.stretchSeconds = rd.stretchSeconds;
		d.uvScroll = rd.uvScroll;
		d.flipColumns = static_cast<uint32_t>(rd.flipbookColumns);
		d.flipRows = static_cast<uint32_t>(rd.flipbookRows);
		d.flipCount = static_cast<uint32_t>(rd.flipbookCount);
		d.flipOverLife = rd.flipbookOverLife ? 1u : 0u;
		d.flipFps = rd.flipbookFps;
		d.edgeWidth = rd.dissolveEdgeWidth;
		const Vector3& e = rd.dissolveEdgeColor;
		d.edgeColor = { ToLinear(e.x) * rd.dissolveEdgeIntensity, ToLinear(e.y) * rd.dissolveEdgeIntensity, ToLinear(e.z) * rd.dissolveEdgeIntensity };

		slotIndex_[key] = index;
		return index;
	}

	// ===== 出す頼みを受け取る =====
	void EffectGpuParticles::AddEmit(const std::shared_ptr<const EffectAsset>& asset, const EffectInstance::GpuEmit& emit, uint32_t textureIndex) {
		const uint32_t slot = FindOrAddSlot(asset, emit.node, textureIndex);
		if (slot == UINT32_MAX) {
			if (!reportedFull_) {
				reportedFull_ = true;
				Log("[Effect] too many GPU effect nodes at once (" + std::to_string(kMaxSlots) + "); extra ones are skipped\n");
			}
			return;
		}
		slots_[slot].framesLeft = (std::max)(slots_[slot].framesLeft, asset->nodes[emit.node].lifeFrames.MaxConstant() + kSlotMarginFrames);

		EmitRecordGpu record{};
		for (int row = 0; row < 4; ++row) {
			record.frame[row] = { emit.frame.m[row][0], emit.frame.m[row][1], emit.frame.m[row][2], emit.frame.m[row][3] };
		}
		record.slot = slot;
		record.seed = emit.seed;
		record.firstSpawn = emit.firstSpawn;
		record.count = emit.count;
		record.overshootFrames = emit.overshootFrames;
		pendingEmits_.push_back(record);
	}

	// ===== 更新1回ぶんの計算を覚える =====
	void EffectGpuParticles::EndStep(float gameFrames, float ignoreHitStopFrames, float unscaledFrames) {
		const std::array<float, 3> frames = { gameFrames, ignoreHitStopFrames, unscaledFrames };

		// --- 行を手放す ---
		// 粒が全部消えたノードの行を手放す
		for (Slot& slot : slots_) {
			if (!slot.used) { continue; }
			slot.framesLeft -= frames[slot.params.clock];
			if (slot.framesLeft <= 0.0f) {
				slotIndex_.erase(std::make_pair(slot.asset.get(), slot.node));
				slot.used = false;
				slot.asset.reset();
			}
		}

		// --- 計算を1回ぶん覚える ---
		const bool moving = gameFrames > 0.0f || ignoreHitStopFrames > 0.0f || unscaledFrames > 0.0f;
		if (!moving && pendingEmits_.empty()) { return; }
		Step step;
		for (size_t i = 0; i < frames.size(); ++i) { step.seconds[i] = frames[i] * GameClock::kFrameSeconds; }
		step.emits = std::move(pendingEmits_);
		pendingEmits_.clear();
		steps_.push_back(std::move(step));

		// --- たまりすぎたらまとめる ---
		// たまりすぎたら、隣どうしを1つにまとめて回数を半分に（描かれていない間・エディタで遠くへ飛んだとき）
		if (steps_.size() >= kMaxSteps) {
			std::vector<Step> merged;
			merged.reserve(steps_.size() / 2 + 1);
			for (size_t i = 0; i < steps_.size(); i += 2) {
				Step s = std::move(steps_[i]);
				if (i + 1 < steps_.size()) {
					Step& next = steps_[i + 1];
					for (size_t k = 0; k < s.seconds.size(); ++k) { s.seconds[k] += next.seconds[k]; }
					s.emits.insert(s.emits.end(), next.emits.begin(), next.emits.end());
				}
				merged.push_back(std::move(s));
			}
			steps_ = std::move(merged);
		}
	}

	// ===== 全部消す（次の Draw で） =====
	void EffectGpuParticles::Clear() {
		// 何も無ければ何もしない（止めている間、毎回の更新で呼ばれる）
		bool any = !steps_.empty() || !pendingEmits_.empty();
		for (const Slot& slot : slots_) { any |= slot.used; }
		if (!any) { return; }
		steps_.clear();
		pendingEmits_.clear();
		slots_.clear();
		slotIndex_.clear();
		times_ = {};
		needsReset_ = true;
		reportedFull_ = false;
	}

	// ===== 隠すノードを決める（エディタの目のアイコン） =====
	void EffectGpuParticles::SetHidden(const EffectAsset& asset, const std::vector<bool>* hiddenNodes) {
		for (Slot& slot : slots_) {
			if (!slot.used || slot.asset.get() != &asset) { continue; }
			const bool hidden = hiddenNodes && slot.node < hiddenNodes->size() && (*hiddenNodes)[slot.node];
			if (hidden) { slot.params.flags |= kParamHidden; } else { slot.params.flags &= ~kParamHidden; }
		}
	}

	//=============================================================================
	// 描画
	//=============================================================================


	// ===== 生きている数を GPU から読む =====
	void EffectGpuParticles::ReadCounters() {
		const uint32_t frame = GraphicsDevice::GetInstance()->GetFrameIndex();
		if (!readbackUsed_[frame]) { return; }
		// この枠のフレームは GPU が終えている（GraphicsDevice がフレームの頭で待った）
		const D3D12_RANGE range{ 0, kCountersSize };
		void* mapped = nullptr;
		if (FAILED(readbacks_[frame]->Map(0, &range, &mapped))) { return; }
		std::array<uint32_t, 6> values = {};
		std::memcpy(values.data(), mapped, sizeof(values));
		const D3D12_RANGE noWrite{ 0, 0 };
		readbacks_[frame]->Unmap(0, &noWrite);
		alive_ = values[1];
		if (values[5] > 0 && !reportedFull_) {
			reportedFull_ = true;
			Log("[Effect] the GPU particle pool is full (" + std::to_string(kMaxParticles) + "); extra particles are skipped\n");
		}
	}

	// ===== たまった計算を流して描く =====
	void EffectGpuParticles::Draw(const EffectCamera& camera) {
		ReadCounters();
		bool anyUsed = false;
		for (const Slot& slot : slots_) { anyUsed |= slot.used; }
		if (!anyUsed && steps_.empty()) {
			// 消えたはずで、もう読み直さない。読み終わるまでの古い数を残さない
			alive_ = 0;
			return;
		}

		GraphicsDevice* dx = GraphicsDevice::GetInstance();
		ID3D12GraphicsCommandList* commandList = dx->GetCommandList();

		// --- ノードの表と曲線をこのフレームのリングへ ---
		const uint32_t slotCount = (std::max)(static_cast<uint32_t>(slots_.size()), 1u);
		const auto paramsUpload = dx->AllocateUpload(sizeof(NodeParamsGpu) * slotCount);
		const auto drawUpload = dx->AllocateUpload(sizeof(DrawParamsGpu) * slotCount);
		size_t curveCount = 1;
		for (const Slot& slot : slots_) { curveCount += slot.curves.size(); }
		const auto curvesUpload = dx->AllocateUpload(sizeof(Vector4) * curveCount);
		{
			auto* params = static_cast<NodeParamsGpu*>(paramsUpload.cpu);
			auto* draws = static_cast<DrawParamsGpu*>(drawUpload.cpu);
			auto* curves = static_cast<Vector4*>(curvesUpload.cpu);
			uint32_t curveBase = 0;
			for (uint32_t i = 0; i < slots_.size(); ++i) {
				params[i] = slots_[i].params;
				params[i].curveBase = curveBase;
				draws[i] = slots_[i].draw;
				if (!slots_[i].curves.empty()) {
					std::memcpy(curves + curveBase, slots_[i].curves.data(), sizeof(Vector4) * slots_[i].curves.size());
					curveBase += static_cast<uint32_t>(slots_[i].curves.size());
				}
			}
		}

		// --- コンピュートの準備（全部 UAV へ） ---
		BarrierBatch barriers;
		barriers.Transition(particles_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		for (GpuResource& list : aliveLists_) { barriers.Transition(list, D3D12_RESOURCE_STATE_UNORDERED_ACCESS); }
		barriers.Transition(deadList_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		barriers.Transition(counters_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		barriers.Transition(drawAdd_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		barriers.Transition(drawNormal_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		barriers.Transition(normalRaw_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		barriers.Transition(sortKeys_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		barriers.Transition(histogram_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		barriers.Transition(args_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		barriers.Flush(commandList);

		commandList->SetComputeRootSignature(rootSignature_.Get());
		commandList->SetComputeRootShaderResourceView(kRootParams, paramsUpload.gpu);
		commandList->SetComputeRootShaderResourceView(kRootCurves, curvesUpload.gpu);
		commandList->SetComputeRootShaderResourceView(kRootRecords, paramsUpload.gpu); // 使わない回も何かを指しておく
		commandList->SetComputeRootShaderResourceView(kRootPoints, pointsBuffer_ ? pointsBuffer_->GetGPUVirtualAddress() : paramsUpload.gpu);
		commandList->SetComputeRootUnorderedAccessView(kRootParticles, particles_.Get()->GetGPUVirtualAddress());
		commandList->SetComputeRootUnorderedAccessView(kRootDead, deadList_.Get()->GetGPUVirtualAddress());
		commandList->SetComputeRootUnorderedAccessView(kRootCounters, counters_.Get()->GetGPUVirtualAddress());
		commandList->SetComputeRootUnorderedAccessView(kRootDrawAdd, drawAdd_.Get()->GetGPUVirtualAddress());
		commandList->SetComputeRootUnorderedAccessView(kRootNormalRaw, normalRaw_.Get()->GetGPUVirtualAddress());
		commandList->SetComputeRootUnorderedAccessView(kRootArgs, args_.Get()->GetGPUVirtualAddress());
		commandList->SetComputeRootUnorderedAccessView(kRootHistogram, histogram_.Get()->GetGPUVirtualAddress());
		commandList->SetComputeRootUnorderedAccessView(kRootKeys, sortKeys_.Get()->GetGPUVirtualAddress());
		commandList->SetComputeRootUnorderedAccessView(kRootDrawNormal, drawNormal_.Get()->GetGPUVirtualAddress());

		auto bindAlive = [&] {
			commandList->SetComputeRootUnorderedAccessView(kRootAlive, aliveLists_[aliveFlip_].Get()->GetGPUVirtualAddress());
			commandList->SetComputeRootUnorderedAccessView(kRootAliveNext, aliveLists_[aliveFlip_ ^ 1u].Get()->GetGPUVirtualAddress());
		};
		bindAlive();

		auto uavBarrier = [&] {
			BarrierBatch b;
			b.UavAll();
			b.Flush(commandList);
		};
		auto setConstants = [&](const std::array<float, 3>& seconds, uint32_t emitTotal, uint32_t recordCount) {
			StepConstantsGpu c{};
			c.viewProjection = camera.viewProjection;
			c.cameraPosition = camera.position;
			c.maxParticles = kMaxParticles;
			c.seconds = { seconds[0], seconds[1], seconds[2], 0.0f };
			c.times = { times_[0], times_[1], times_[2], 0.0f };
			c.emitTotal = emitTotal;
			c.recordCount = recordCount;
			const auto upload = dx->AllocateUpload(sizeof(c));
			std::memcpy(upload.cpu, &c, sizeof(c));
			commandList->SetComputeRootConstantBufferView(kRootStep, upload.gpu);
		};
		auto housekeeping = [&](uint32_t mode) {
			commandList->SetPipelineState(housekeeping_.Get());
			commandList->SetComputeRoot32BitConstant(kRootPass, mode, 0);
			commandList->Dispatch(1, 1, 1);
			uavBarrier();
		};
		auto dispatchIndirect = [&](ID3D12PipelineState* pipeline, uint32_t argsOffset) {
			{
				BarrierBatch b;
				b.Uav(args_);
				b.Transition(args_, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
				b.Flush(commandList);
			}
			commandList->SetPipelineState(pipeline);
			commandList->ExecuteIndirect(dispatchSignature_.Get(), 1, args_.Get(), argsOffset, nullptr, 0);
			{
				BarrierBatch b;
				b.Transition(args_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
				b.UavAll();
				b.Flush(commandList);
			}
		};

		// --- 全部消す（初めてのとき・Clear の後） ---
		if (needsReset_) {
			needsReset_ = false;
			setConstants({}, 0, 0);
			housekeeping(kModeReset);
		}

		// --- 更新1回ごとに「出す → 動かす」 ---
		for (Step& step : steps_) {
			for (size_t i = 0; i < times_.size(); ++i) { times_[i] += step.seconds[i]; }
			if (step.emits.size() > kMaxEmitRecords) { step.emits.resize(kMaxEmitRecords); }
			uint32_t emitTotal = 0;
			for (EmitRecordGpu& record : step.emits) {
				record.first = emitTotal;
				emitTotal += record.count;
			}
			setConstants(step.seconds, emitTotal, static_cast<uint32_t>(step.emits.size()));
			if (!step.emits.empty()) {
				const auto recordsUpload = dx->AllocateUpload(sizeof(EmitRecordGpu) * step.emits.size());
				std::memcpy(recordsUpload.cpu, step.emits.data(), sizeof(EmitRecordGpu) * step.emits.size());
				commandList->SetComputeRootShaderResourceView(kRootRecords, recordsUpload.gpu);
				commandList->SetPipelineState(emit_.Get());
				// 64 個ずつのグループで回す（切り上げ）
				commandList->Dispatch((emitTotal + 63u) / 64u, 1, 1);
				uavBarrier();
			}
			if (step.seconds[0] > 0.0f || step.seconds[1] > 0.0f || step.seconds[2] > 0.0f) {
				housekeeping(kModeBeginSimulate);
				dispatchIndirect(simulate_.Get(), kArgsPass);
				housekeeping(kModeEndSimulate);
				// 動かした結果は「次の一覧」に書いてあるので、2つの一覧の役を入れ替える
				aliveFlip_ ^= 1u;
				bindAlive();
			}
		}
		steps_.clear();

		// --- 描く一覧を作る（カメラが動くので毎回） ---
		setConstants({}, 0, 0);
		housekeeping(kModeBeginCull);
		dispatchIndirect(cull_.Get(), kArgsPass);
		housekeeping(kModeEndCull);
		dispatchIndirect(scatter_.Get(), kArgsScatter);

		// --- 描く ---
		barriers.Transition(particles_, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
		barriers.Transition(drawAdd_, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
		barriers.Transition(drawNormal_, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
		barriers.Transition(args_, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
		barriers.Transition(counters_, D3D12_RESOURCE_STATE_COPY_SOURCE);
		barriers.Flush(commandList);

		// 生きている数を読むために写す（2フレーム後に読める）
		const uint32_t frame = dx->GetFrameIndex();
		commandList->CopyResource(readbacks_[frame].Get(), counters_.Get());
		readbackUsed_[frame] = true;

		GraphicsPipeline* pipelines = GraphicsPipeline::GetInstance();
		if (ID3D12RootSignature* rootSignature = pipelines->GetRootSignature("EffectGpuSprite")) {
			struct CameraGpu {
				Matrix4x4 viewProjection;
				Vector3 right; float pad0;
				Vector3 up; float pad1;
				Vector3 position; float pad2;
			} cameraData{};
			cameraData.viewProjection = camera.viewProjection;
			cameraData.right = camera.right;
			cameraData.up = camera.up;
			cameraData.position = camera.position;
			const auto cameraUpload = dx->AllocateUpload(sizeof(cameraData));
			std::memcpy(cameraUpload.cpu, &cameraData, sizeof(cameraData));

			commandList->SetGraphicsRootSignature(rootSignature);
			commandList->SetGraphicsRootConstantBufferView(0, cameraUpload.gpu);
			commandList->SetGraphicsRootShaderResourceView(1, particles_.Get()->GetGPUVirtualAddress());
			commandList->SetGraphicsRootShaderResourceView(3, drawUpload.gpu);
			commandList->SetGraphicsRootDescriptorTable(4, dx->GetSrvGPUHandle(0));
			commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

			// 半透明（奥から）→ 加算
			commandList->SetPipelineState(pipelines->GetPipelineState("EffectGpuSprite", BlendMode::kNormal));
			commandList->SetGraphicsRootShaderResourceView(2, drawNormal_.Get()->GetGPUVirtualAddress());
			commandList->ExecuteIndirect(drawSignature_.Get(), 1, args_.Get(), kArgsDrawNormal, nullptr, 0);
			commandList->SetPipelineState(pipelines->GetPipelineState("EffectGpuSprite", BlendMode::kAdd));
			commandList->SetGraphicsRootShaderResourceView(2, drawAdd_.Get()->GetGPUVirtualAddress());
			commandList->ExecuteIndirect(drawSignature_.Get(), 1, args_.Get(), kArgsDrawAdd, nullptr, 0);
		}
	}
}
