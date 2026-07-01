#pragma once
#include "EwanEngine\Base\DirectXCommon.h"
#include "EwanEngine\Base\WinApp.h"

#ifdef USE_IMGUI
#include <d3d12.h>
#include "externals/imgui/imgui.h"
#include "externals/imgui/imgui_impl_dx12.h"
#include "externals/imgui/imgui_impl_win32.h"
#include <wrl.h>
#endif

namespace EwanEngine {
	class ImGuiManager {
	public:
		static ImGuiManager* GetInstance();

		void Initialize();
		void Finalize();
		void Begin();
		void End();
		void Draw();

	private:
		ImGuiManager() = default;
		~ImGuiManager() = default;
		ImGuiManager(const ImGuiManager&) = delete;
		ImGuiManager& operator=(const ImGuiManager&) = delete;

#ifdef USE_IMGUI
		DirectXCommon* dxCommon_ = nullptr;
		Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> srvHeap_;
#endif
	};
}

