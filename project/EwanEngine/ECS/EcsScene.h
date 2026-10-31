#pragma once
#include "Scene/IScene.h"
#include "Scripting/ScriptHost.h"
#include "SceneEditor.h"
#include "SceneSerializer.h"
#include "World.h"
#include <string>

namespace EwanEngine {

	/// <summary>
	/// シーンの JSON 1つを読んで回す画面。**中身（もの・部品・システムの順番）は全部 JSON が決めます。**
	/// </summary>
	/// <remarks>
	/// 1回の更新: 予約した編集を当てる → JSON の順にシステムの Update → 消す予約を実行。
	/// 描画: JSON の順にシステムの Draw。
	///
	/// スクリプトの入れ替えのときは、今の状態を JSON に写して全部手放し、新しいコードで作り直します
	/// （インスペクタで変えた値や位置は残る。C# の保存されないフィールドは消える）。
	/// </remarks>
	class EcsScene : public IScene, public IScriptReloadListener {
	public:
		/// <param name="scenePath">ゲームのフォルダからの相対パス（例: "resources/scenes/main.json"）</param>
		explicit EcsScene(std::string scenePath);
		~EcsScene() override;

		void Initialize() override;
		void Finalize() override;
		void Update() override;
		void Draw() override;
		void DrawImGui() override;
		void DrawGameViewOverlay(float left, float top, float width, float height) override;
		bool GameViewOverlayWantsMouse() const override { return editor_.GizmoWantsMouse(); }
		const char* GetDebugName() const override { return "EcsScene"; }

		void OnBeforeScriptReload() override;
		void OnAfterScriptReload() override;

		World& GetWorld() { return world_; }

		/// <summary>別のシーンの JSON を開く（次の更新の頭で読み直す。保存していない変更は捨てる）。以後の保存先もこのファイル</summary>
		void OpenScene(const std::string& scenePath);

	private:
		void Reload();

		/// <summary>シーンの "systems" の中の Render（エディタのクリックで選ぶのに使う）。無ければ nullptr</summary>
		class RenderSystem* FindRenderSystem();

		/// <summary>外からの操作の窓口に scene.* / entity.* / input.* を載せる（EcsSceneCommands.cpp）</summary>
		void RegisterRemoteCommands();
		void UnregisterRemoteCommands();

		std::string scenePath_;
		World world_;
		SceneSerializer::Scene scene_;
		SceneEditor editor_;
		/// <summary>読み直しも GPU の物を捨てるので、更新の頭まで待つ</summary>
		bool reloadRequested_ = false;
		/// <summary>スクリプトの入れ替えの間だけ持つ、今の状態の写し</summary>
		nlohmann::ordered_json reloadSnapshot_;
	};
}
