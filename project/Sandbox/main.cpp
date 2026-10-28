#include "EwanEngine\EwanEngine.h"
#include "EwanEngine\Framework\DataDrivenGame.h"

// ECS 版エンジンの試し場。**中身は resources/scenes/main.json と scripts/ の C# で決まります**（ここには何も書かない）
int WINAPI WinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ LPSTR, _In_ int) {
	return EwanEngine::Run([] {
		return std::make_unique<EwanEngine::DataDrivenGame>(EwanEngine::DataDrivenGame::Desc{
			.title = L"Sandbox",
			.assetFolder = L"Sandbox",
			.scriptAssembly = L"Sandbox.Scripts",
		});
	});
}
