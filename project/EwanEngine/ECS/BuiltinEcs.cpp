#include "Registry.h"
#include "Components.h"
#include "SkyComponent.h"
#include "Systems.h"
#include "Input/InputComponents.h"
#include "Input/InputSystems.h"
#include "Collision/CharacterBody.h"
#include "Collision/ColliderComponent.h"
#include "Collision/CollisionSystem.h"
#include "Collision/ColliderGizmo.h"
#include "UI/UIComponents.h"
#include "UI/UISystem.h"
#include "Audio/AudioSystem.h"
#include "Effects/EffectComponent.h"
#include "Effects/EffectSystem.h"

namespace EwanEngine {

	void RegisterBuiltinEcs() {
		// ここに書いた名前が、シーンの JSON に書く名前です。**後から変えると既存の JSON が読めなくなります**
		ComponentRegistry::Register<TransformComponent>("Transform");
		ComponentRegistry::Register<MeshRendererComponent>("MeshRenderer");
		ComponentRegistry::Register<MaterialComponent>("Material");
		ComponentRegistry::Register<AnimationComponent>("Animation");
		ComponentRegistry::Register<BoneAttachmentComponent>("BoneAttachment");
		ComponentRegistry::Register<CameraComponent>("Camera");
		ComponentRegistry::Register<DirectionalLightComponent>("DirectionalLight");
		ComponentRegistry::Register<PointLightComponent>("PointLight");
		ComponentRegistry::Register<SpotLightComponent>("SpotLight");
		ComponentRegistry::Register<SkyComponent>("Sky");
		ComponentRegistry::Register<PostProcessComponent>("PostProcess");
		ComponentRegistry::Register<AmbientOcclusionComponent>("AmbientOcclusion");
		ComponentRegistry::Register<InputCommandComponent>("InputCommand");
		ComponentRegistry::Register<PlayerInputComponent>("PlayerInput");
		ComponentRegistry::Register<CommandMoveComponent>("CommandMove");
		ComponentRegistry::Register<ColliderComponent>("Collider");
		ComponentRegistry::Register<CharacterBodyComponent>("CharacterBody");
		ComponentRegistry::Register<UIRectComponent>("UIRect");
		ComponentRegistry::Register<ImageComponent>("Image");
		ComponentRegistry::Register<LabelComponent>("Label");
		ComponentRegistry::Register<EffectEmitterComponent>("EffectEmitter");
		ComponentRegistry::Register<AudioSourceComponent>("AudioSource");

		SystemRegistry::Register<PlayerInputSystem>("PlayerInput");
		SystemRegistry::Register<InputCommandSystem>("InputCommand");
		SystemRegistry::Register<CommandMoveSystem>("CommandMove");
		SystemRegistry::Register<CharacterBodySystem>("CharacterBody");
		SystemRegistry::Register<TransformSystem>("Transform");
		SystemRegistry::Register<CollisionSystem>("Collision");
		SystemRegistry::Register<ColliderGizmoSystem>("ColliderGizmo");
		SystemRegistry::Register<UISystem>("UI");
		SystemRegistry::Register<CameraSystem>("Camera");
		SystemRegistry::Register<RenderSystem>("Render");
		SystemRegistry::Register<EffectSystem>("Effects");
		SystemRegistry::Register<AudioSystem>("Audio");
	}
}
