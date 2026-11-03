#include "EwanEngine\EwanEngine.h"
#include "EwanEngine\Framework\GameCatalog.h"

// エンジンのエディタ兼プレイヤー（exe は1つ）。**ゲームは Games/<名前>/ のフォルダで、ここには何も書かない。**
// 開くゲーム: -game <名前> ＞ 前回開いていたゲーム ＞ 最初の1つ（GameCatalog）。File メニューで切り替えられる
int WINAPI WinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ LPSTR, _In_ int) {
	return EwanEngine::Run(EwanEngine::GameCatalog::Factory());
}
