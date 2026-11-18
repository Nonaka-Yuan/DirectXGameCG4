#include "Registry.h"
#include "Components.h"
#include "CameraRig.h"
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
#include "UI/UIStates.h"
#include "UI/UIMotion.h"
#include "Audio/AudioSystem.h"
#include "Effects/EffectComponent.h"
#include "Effects/EffectSystem.h"

namespace EwanEngine {

	//=============================================================================
	// 登録
	//=============================================================================


	// ===== エンジンの部品とシステムを登録する =====
	void RegisterBuiltinEcs() {
		// --- 部品 ---
		// ここに書いた名前が、シーンの JSON に書く名前です。**後から変えると既存の JSON が読めなくなります**
		ComponentRegistry::Register<TransformComponent>("Transform", { "Transform" });
		ComponentRegistry::Register<MeshRendererComponent>("MeshRenderer", { "Render" });
		ComponentRegistry::Register<MaterialComponent>("Material", { "Render" });
		ComponentRegistry::Register<AnimationComponent>("Animation", { "Render" });
		ComponentRegistry::Register<BoneAttachmentComponent>("BoneAttachment", { "Render" });
		ComponentRegistry::Register<CameraComponent>("Camera", { "Camera", "Render" });
		ComponentRegistry::Register<CameraFollowComponent>("CameraFollow", { "Camera" });
		ComponentRegistry::Register<CameraZoneComponent>("CameraZone", { "Camera" });
		ComponentRegistry::Register<DirectionalLightComponent>("DirectionalLight", { "Render" });
		ComponentRegistry::Register<PointLightComponent>("PointLight", { "Render" });
		ComponentRegistry::Register<SpotLightComponent>("SpotLight", { "Render" });
		ComponentRegistry::Register<SkyComponent>("Sky", { "Render" });
		ComponentRegistry::Register<PostProcessComponent>("PostProcess", { "Render" });
		ComponentRegistry::Register<AmbientOcclusionComponent>("AmbientOcclusion", { "Render" });
		ComponentRegistry::Register<FogComponent>("Fog", { "Render" });
		ComponentRegistry::Register<InputCommandComponent>("InputCommand", { "InputCommand" });
		ComponentRegistry::Register<PlayerInputComponent>("PlayerInput", { "PlayerInput", "InputCommand" });
		ComponentRegistry::Register<CommandMoveComponent>("CommandMove", { "CommandMove" });
		ComponentRegistry::Register<ColliderComponent>("Collider", { "Collision", "ColliderGizmo" }); // 線で見る（View）も。選んだ物の形はいつも出す
		ComponentRegistry::Register<CharacterBodyComponent>("CharacterBody", { "CharacterBody" });
		ComponentRegistry::Register<UIRectComponent>("UIRect", { "UI" });
		ComponentRegistry::Register<ImageComponent>("Image", { "UI" });
		ComponentRegistry::Register<LabelComponent>("Label", { "UI" });
		ComponentRegistry::Register<ButtonComponent>("Button", { "UI" });
		ComponentRegistry::Register<UIStatesComponent>("UIStates", { "UI" });
		ComponentRegistry::Register<UIMotionComponent>("UIMotion", { "UI" });
		ComponentRegistry::Register<EffectEmitterComponent>("EffectEmitter", { "Effects" });
		ComponentRegistry::Register<AudioSourceComponent>("AudioSource", { "Audio" });

		// --- システム ---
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
