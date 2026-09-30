#include "EwanEngine.h"
#include "ConvoyGame.h"

// Windowsアプリのエントリーポイント。メインループはエンジンが持っています
int WINAPI WinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ LPSTR, _In_ int) {
	return EwanEngine::Run([] { return std::make_unique<ConvoyGame>(); });
}
