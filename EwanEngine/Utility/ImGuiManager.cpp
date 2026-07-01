#include "ImGuiManager.h"

namespace EwanEngine {
	ImGuiManager* ImGuiManager::GetInstance() {
		static ImGuiManager instance;
		return &instance;
	}

	void ImGuiManager::Initialize() {
#ifdef USE_IMGUI

		// ImGuiの初期化
		IMGUI_CHECKVERSION();
		ImGui::CreateContext();
		ImGui::StyleColorsDark();
		ImGui_ImplWin32_Init(WinApp::GetInstance()->GetHwnd());
		ImGui_ImplDX12_Init(
			DirectXCommon::GetInstance()->GetDevice().Get(),
			2,
			DXGI_FORMAT_R8G8B8A8_UNORM, // レンダーターゲットの形式
			DirectXCommon::GetInstance()->GetSrvHeap(),
			DirectXCommon::GetInstance()->GetSrvCPUHandle(0),
			DirectXCommon::GetInstance()->GetSrvGPUHandle(0));
		ImGuiIO& io = ImGui::GetIO();
		io.Fonts->Build();


#endif
	}

	void ImGuiManager::Begin() {
#ifdef USE_IMGUI
		ImGui_ImplDX12_NewFrame();
		ImGui_ImplWin32_NewFrame();
		ImGui::NewFrame();
#endif
	}

	void ImGuiManager::End() {
#ifdef USE_IMGUI
		ImGui::Render();
#endif
	}

	void ImGuiManager::Draw() {
#ifdef USE_IMGUI
		// 描画
		ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), DirectXCommon::GetInstance()->GetCommandList());
#endif
	}

	void ImGuiManager::Finalize() {
#ifdef USE_IMGUI
		ImGui_ImplDX12_Shutdown();
		ImGui_ImplWin32_Shutdown();
		ImGui::DestroyContext();
		srvHeap_.Reset();
#endif
	}
}


