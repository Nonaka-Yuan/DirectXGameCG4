#include "EngineContext.h"

#include "LaunchOptions.h"
#include "EwanEngine.h"
#include "3D/Model.h"
#include "Base/GpuCheck.h"
#include "Graphics/SceneRenderTargets.h"

namespace EwanEngine {

	//=============================================================================
	// 入口と、作る順・壊す順の表
	//=============================================================================


	// ===== ただ1つの入口 =====
	EngineContext& EngineContext::Get() {
		static EngineContext context;
		return context;
	}

	// ===== サブシステムの表を組む =====
	std::vector<EngineContext::Subsystem> EngineContext::BuildTable(const wchar_t* title, int32_t width, int32_t height) {
		// **上から作り、下から壊す。** 下の行は上の行に頼ってよいが、逆はだめ
		std::vector<Subsystem> t;
		// --- OS とウィンドウと GPU ---
		t.push_back({ "COM",
			[] { EW_CHECK_HR(CoInitializeEx(0, COINIT_MULTITHREADED)); },
			[] { CoUninitialize(); } });
		t.push_back({ "Logger", [] { InitializeLogger(); }, nullptr });
		t.push_back({ "Window",
			[title, width, height] {
				// 人が使うときは最大化して出す。台本（-test）と起動テスト（-smoke）は決まった大きさのまま（絵と UI の縦横比が変わらないように）
				const LaunchOptions& options = GetLaunchOptions();
				const bool maximized = options.test.empty() && !options.smoke;
				WinApp::GetInstance()->Initialize(title, width, height, maximized);
			},
			[] { WinApp::GetInstance()->Finalize(); } });
		t.push_back({ "DirectX",
			[width, height] { GraphicsDevice::GetInstance()->Initialize(width, height); },
			[] { GraphicsDevice::GetInstance()->Finalize(); GraphicsDevice::Destroy(); } });
		// ゲームの絵と仕上げた絵。GPU の物なので DirectX の後に作り、先に壊す
		t.push_back({ "SceneRenderTargets",
			[] {
				GraphicsDevice* dx = GraphicsDevice::GetInstance();
				SceneRenderTargets::GetInstance()->Initialize(dx->GetWidth(), dx->GetHeight());
			},
			[] { SceneRenderTargets::GetInstance()->Finalize(); } });
		// ウィンドウ（モニタのリフレッシュレートを測る）と DirectX（同期間隔を渡す）の後
		t.push_back({ "FrameTimer",
			[] { FrameTimer::GetInstance()->Initialize(); },
			[] { FrameTimer::GetInstance()->Finalize(); } });

		// --- 描画の土台 ---
		t.push_back({ "ShaderCompiler", [] { ShaderCompiler::GetInstance()->Initialize(); }, nullptr });
		t.push_back({ "GraphicsPipeline",
			[] { GraphicsPipeline::GetInstance()->Initialize(GraphicsDevice::GetInstance()->GetDevice().Get()); },
			[] { GraphicsPipeline::GetInstance()->Finalize(); } });
		t.push_back({ "ComputePipeline",
			[] { ComputePipeline::GetInstance()->Initialize(GraphicsDevice::GetInstance()->GetDevice().Get()); },
			[] { ComputePipeline::GetInstance()->Finalize(); } });
		t.push_back({ "TextureManager",
			[] { TextureManager::GetInstance()->Initialize(GraphicsDevice::GetInstance()); },
			[] { TextureManager::GetInstance()->Finalize(); } });
		// 前は作られていなかった（壊す側にだけ載っていた）。デバッグの線を描くと落ちていたはず
		t.push_back({ "PrimitiveDrawer",
			[] { PrimitiveDrawer::GetInstance()->Initialize(GraphicsDevice::GetInstance()->GetDevice().Get()); },
			[] { PrimitiveDrawer::GetInstance()->Finalize(); } });
		// ブルームの縮小した絵（GPU の物）。片付けは GPU の完了を待った後
		t.push_back({ "HdrPostProcess", nullptr, [] { HdrPostProcess::GetInstance()->Finalize(); } });

		// --- 入力と音 ---
		t.push_back({ "Input",
			[] { Input::GetInstance()->Initialize(WinApp::GetInstance()->GetHinstance(), WinApp::GetInstance()->GetHwnd()); },
			nullptr });
		t.push_back({ "Audio",
			[] { Audio::GetInstance()->Initialize(); },
			[] { Audio::GetInstance()->Finalize(); } });

		// --- 描画の道具とエディタ ---
		t.push_back({ "AxisIndicator",
			[] { AxisIndicator::GetInstance()->Initialize(); },
			[] { AxisIndicator::GetInstance()->Finalize(); } });
		t.push_back({ "ShapeDrawer",
			[] { ShapeDrawer::GetInstance()->Initialize(); },
			[] { ShapeDrawer::GetInstance()->Finalize(); } });
		// モデルの共有物（キャッシュ・ダミーのライト）。GPU の物なので DirectX より先に壊れる位置に
		t.push_back({ "Model", nullptr, [] { Model::Finalize(); } });
#ifdef USE_IMGUI
		t.push_back({ "ImGui",
			[] { ImGuiManager::GetInstance()->Initialize(); },
			[] { ImGuiManager::GetInstance()->Finalize(); } });
#endif
		return t;
	}

	//=============================================================================
	// 初期化・終了
	//=============================================================================


	// ===== 表の上から作る =====
	void EngineContext::Initialize(const wchar_t* title, int32_t width, int32_t height) {
		subsystems_ = BuildTable(title, width, height);
		initializedCount_ = 0;
		for (const Subsystem& s : subsystems_) {
			if (s.initialize) { s.initialize(); }
			++initializedCount_;
		}
		Log("[Engine] initialized " + std::to_string(initializedCount_) + " subsystems\n");
		SetUnhandledExceptionFilter(ExportDump);
	}

	// ===== 作れた分を逆順に壊す =====
	void EngineContext::Finalize() {
		while (initializedCount_ > 0) {
			--initializedCount_;
			const Subsystem& s = subsystems_[initializedCount_];
			if (s.finalize) { s.finalize(); }
		}
		subsystems_.clear();
	}

	//=============================================================================
	// サブシステムを取る
	//=============================================================================


	// ===== ウィンドウ =====
	WinApp& EngineContext::Window() const { return *WinApp::GetInstance(); }

	// ===== GPU（DirectX） =====
	GraphicsDevice& EngineContext::Gpu() const { return *GraphicsDevice::GetInstance(); }

	// ===== ゲームの絵と仕上げた絵 =====
	SceneRenderTargets& EngineContext::SceneTargets() const { return *SceneRenderTargets::GetInstance(); }

	// ===== 時間 =====
	FrameTimer& EngineContext::Time() const { return *FrameTimer::GetInstance(); }

	// ===== シェーダのコンパイル =====
	ShaderCompiler& EngineContext::Shaders() const { return *ShaderCompiler::GetInstance(); }

	// ===== 描画のパイプライン =====
	GraphicsPipeline& EngineContext::Pipelines() const { return *GraphicsPipeline::GetInstance(); }

	// ===== コンピュートのパイプライン =====
	ComputePipeline& EngineContext::ComputePipelines() const { return *ComputePipeline::GetInstance(); }

	// ===== テクスチャ =====
	TextureManager& EngineContext::Textures() const { return *TextureManager::GetInstance(); }

	// ===== 入力の機器 =====
	Input& EngineContext::InputDevices() const { return *Input::GetInstance(); }

	// ===== 音 =====
	Audio& EngineContext::Sound() const { return *Audio::GetInstance(); }
}
