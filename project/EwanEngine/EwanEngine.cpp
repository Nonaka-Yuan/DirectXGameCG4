#include "Base/GpuCheck.h"
#include "EwanEngine.h"
#include "3D/Model.h"

namespace EwanEngine {
    void Initialize(const wchar_t* title, int32_t width, int32_t height) {
        
        // 1. COMの初期化
        HRESULT hr = CoInitializeEx(0, COINIT_MULTITHREADED);
        EW_CHECK_HR(hr);

        // 2. ロガー初期化
        EwanEngine::InitializeLogger();

        // 3. ウィンドウ生成
        WinApp* win = WinApp::GetInstance();
        win->Initialize(title, width, height);

        // 4. DirectX基盤
        DirectXCommon* dxCommon = DirectXCommon::GetInstance();
        dxCommon->Initialize(kClientWidth, kClientHeight);

        // ウィンドウ（モニタのリフレッシュレートを測る）と DirectXCommon（同期間隔を渡す）の後
        FrameTimer::GetInstance()->Initialize();

        // 5. 各マネージャー・コンパイラ
        ShaderCompiler::GetInstance()->Initialize();
        GraphicsPipeline::GetInstance()->Initialize(DirectXCommon::GetInstance()->GetDevice().Get());
        ComputePipeline::GetInstance()->Initialize(DirectXCommon::GetInstance()->GetDevice().Get());

        TextureManager::GetInstance()->Initialize(dxCommon);
        Input::GetInstance()->Initialize(win->GetHinstance(), win->GetHwnd());
        Audio::GetInstance()->Initialize();
        AxisIndicator::GetInstance()->Initialize();
        ShapeDrawer::GetInstance()->Initialize();
       
#ifdef USE_IMGUI
        ImGuiManager::GetInstance()->Initialize();
#endif

        SetUnhandledExceptionFilter(EwanEngine::ExportDump);
    }

    void Finalize() {
#ifdef USE_IMGUI
        ImGuiManager::GetInstance()->Finalize();
#endif

        CloseWindow(WinApp::GetInstance()->GetHwnd());

        Audio::GetInstance()->Finalize();
        TextureManager::GetInstance()->Finalize();
        GraphicsPipeline::GetInstance()->Finalize();
        ComputePipeline::GetInstance()->Finalize();
        AxisIndicator::GetInstance()->Finalize();
        PrimitiveDrawer::GetInstance()->Finalize();
        ShapeDrawer::GetInstance()->Finalize();
        Model::Finalize();
        FrameTimer::GetInstance()->Finalize();

        DirectXCommon* dxCommon = DirectXCommon::GetInstance();
        dxCommon->Finalize();

        DirectXCommon::Destroy();

        // 音声、入力などの終了処理があれば追加
        CoUninitialize();
    }

    bool Update() {
        if (!WinApp::GetInstance()->ProcessMessage()) {
            return false; // 終了メッセージが来たら false
        }

        return true;
    }
}
