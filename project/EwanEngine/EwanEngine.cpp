#include "EwanEngine.h"

#include "Base/GpuCheck.h"
#include "Framework/EngineContext.h"

namespace EwanEngine {
    //=============================================================================
    // 初期化・終了・更新（エンジン全体の入口）
    //=============================================================================


    // ===== エンジンを作る =====
    // 作る順と壊す順は EngineContext.cpp の表1つにまとめた。ここはその入口
    void Initialize(const wchar_t* title, int32_t width, int32_t height) {
        EngineContext::Get().Initialize(title, width, height);
    }

    // ===== エンジンを壊す =====
    void Finalize() {
        EngineContext::Get().Finalize();
    }

    // ===== ウィンドウのメッセージを処理する =====
    bool Update() {
        if (!WinApp::GetInstance()->ProcessMessage()) {
            return false; // 終了メッセージが来たら false
        }

        return true;
    }
}
