#include "Base/GpuCheck.h"
#include "EwanEngine.h"
#include "Framework/EngineContext.h"

namespace EwanEngine {
    // 作る順と壊す順は EngineContext.cpp の表1つにまとめた。ここはその入口
    void Initialize(const wchar_t* title, int32_t width, int32_t height) {
        EngineContext::Get().Initialize(title, width, height);
    }

    void Finalize() {
        EngineContext::Get().Finalize();
    }
    bool Update() {
        if (!WinApp::GetInstance()->ProcessMessage()) {
            return false; // 終了メッセージが来たら false
        }

        return true;
    }
}
