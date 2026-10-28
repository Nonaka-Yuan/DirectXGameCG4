#include "Registry.h"
#include "Components.h"
#include "Systems.h"
#include "Input/InputComponents.h"
#include "Input/InputSystems.h"

namespace EwanEngine {

	void RegisterBuiltinEcs() {
		// ここに書いた名前が、シーンの JSON に書く名前です。**後から変えると既存の JSON が読めなくなります**
		ComponentRegistry::Register<TransformComponent>("Transform");
		ComponentRegistry::Register<MeshRendererComponent>("MeshRenderer");
		ComponentRegistry::Register<AnimationComponent>("Animation");
		ComponentRegistry::Register<CameraComponent>("Camera");
		ComponentRegistry::Register<DirectionalLightComponent>("DirectionalLight");
		ComponentRegistry::Register<InputCommandComponent>("InputCommand");
		ComponentRegistry::Register<PlayerInputComponent>("PlayerInput");
		ComponentRegistry::Register<CommandMoveComponent>("CommandMove");

		SystemRegistry::Register<PlayerInputSystem>("PlayerInput");
		SystemRegistry::Register<InputCommandSystem>("InputCommand");
		SystemRegistry::Register<CommandMoveSystem>("CommandMove");
		SystemRegistry::Register<TransformSystem>("Transform");
		SystemRegistry::Register<CameraSystem>("Camera");
		SystemRegistry::Register<RenderSystem>("Render");
	}
}
