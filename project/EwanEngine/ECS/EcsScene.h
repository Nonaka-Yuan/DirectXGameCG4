#pragma once
#include "Scene/IScene.h"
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
	/// </remarks>
	class EcsScene : public IScene {
	public:
		/// <param name="scenePath">ゲームのフォルダからの相対パス（例: "resources/scenes/main.json"）</param>
		explicit EcsScene(std::string scenePath);

		void Initialize() override;
		void Update() override;
		void Draw() override;
		void DrawImGui() override;
		const char* GetDebugName() const override { return "EcsScene"; }

		World& GetWorld() { return world_; }

	private:
		void Reload();

		std::string scenePath_;
		World world_;
		SceneSerializer::Scene scene_;
		SceneEditor editor_;
		/// <summary>読み直しも GPU の物を捨てるので、更新の頭まで待つ</summary>
		bool reloadRequested_ = false;
	};
}
