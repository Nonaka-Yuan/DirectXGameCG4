#include "Systems.h"
#include "Components.h"
#include "World.h"
#include "Base/AssetPath.h"
#include "Base/DirectXCommon.h"
#include "Base/Logger.h"
#include <filesystem>
#include <unordered_set>

using MyMath::Vector3;

namespace EwanEngine {

	// ---------------- Transform ----------------

	namespace {
		/// <summary>親を先に計算してから自分。`done` に入っているものは今回もう計算済み</summary>
		void UpdateTransform(World& world, Entity& entity, TransformComponent& transform,
			std::unordered_set<EntityId>& done, std::unordered_set<EntityId>& visiting) {
			if (done.contains(entity.GetId())) { return; }
			// 親子が輪になっていたら、そこで切って親なし扱いにする（無限再帰を防ぐ）
			if (!visiting.insert(entity.GetId()).second) { return; }

			if (!transform.runtime.initialized) {
				transform.runtime.world.Initialize();
				transform.runtime.initialized = true;
			}

			// 親は名前で書いてある。前回見つけた番号がまだ同じ名前なら探し直さない
			TransformComponent* parentTransform = nullptr;
			if (!transform.parent.empty()) {
				Entity* parent = world.Find(transform.runtime.parentId);
				if (!parent || parent->GetName() != transform.parent) {
					parent = world.FindByName(transform.parent);
				}
				transform.runtime.parentId = parent ? parent->GetId() : kInvalidEntity;
				if (parent && parent != &entity) {
					parentTransform = parent->Get<TransformComponent>();
					if (parentTransform) {
						UpdateTransform(world, *parent, *parentTransform, done, visiting);
					}
				}
			}

			WorldTransform& wt = transform.runtime.world;
			wt.translation_ = transform.position;
			wt.rotation_ = transform.rotation;
			wt.scale_ = transform.scale;
			wt.parent_ = (parentTransform && parentTransform->runtime.initialized) ? &parentTransform->runtime.world : nullptr;
			wt.UpdateMatrix();
			wt.TransferMatrix();

			visiting.erase(entity.GetId());
			done.insert(entity.GetId());
		}
	}

	void TransformSystem::Update(World& world) {
		std::unordered_set<EntityId> done;
		std::unordered_set<EntityId> visiting;
		world.ForEach<TransformComponent>([&](Entity& entity, TransformComponent& transform) {
			UpdateTransform(world, entity, transform, done, visiting);
		});
	}

	// ---------------- Camera ----------------

	void CameraSystem::Update(World& world) {
		bool found = false;
		world.ForEach<TransformComponent, CameraComponent>(
			[&](Entity&, TransformComponent& transform, CameraComponent& camera) {
				if (!camera.active || found || !transform.runtime.initialized) { return; }
				found = true;

				if (!camera.runtime.camera) {
					camera.runtime.camera = std::make_unique<Camera>();
					camera.runtime.camera->Initialize();
				}
				Camera& cam = *camera.runtime.camera;
				cam.fovAngleY = camera.fovDegrees * std::numbers::pi_v<float> / 180.0f;
				cam.nearZ = camera.nearZ;
				cam.farZ = camera.farZ;
				// 親に付いたカメラ（追いかけるカメラ）も動くよう、ワールド行列の逆をそのままビューにする
				cam.matView = MyMath::Inverse(transform.runtime.world.matWorld_);
				cam.translation_ = transform.GetWorldPosition();
				cam.UpdateProjectionMatrix();
				cam.TransferMatrix();
			});
	}

	// ---------------- Render ----------------

	namespace {
		/// <summary>"engine:cube" → エンジンの resources/cube/cube.obj、"Name" → ゲームの resources/Name/Name.glb か .obj</summary>
		std::unique_ptr<Model> LoadModelByName(const std::string& name) {
			constexpr std::string_view kEnginePrefix = "engine:";
			if (name.starts_with(kEnginePrefix)) {
				const std::string base = name.substr(kEnginePrefix.size());
				const std::string dir = EngineAsset("resources/" + base);
				for (const char* ext : { ".obj", ".glb", ".gltf" }) {
					if (std::filesystem::exists(dir + "/" + base + ext)) {
						return Model::CreateFromFile(dir, base + ext);
					}
				}
				return nullptr;
			}
			const std::string dir = "resources/" + name;
			for (const char* ext : { ".glb", ".gltf", ".obj" }) {
				if (std::filesystem::exists(dir + "/" + name + ext)) {
					return Model::CreateFromFile(dir, name + ext);
				}
			}
			return nullptr;
		}

		const Camera* FindActiveCamera(World& world) {
			const Camera* result = nullptr;
			world.ForEach<CameraComponent>([&](Entity&, CameraComponent& camera) {
				if (!result && camera.active && camera.runtime.camera) {
					result = camera.runtime.camera.get();
				}
			});
			return result;
		}
	}

	void RenderSystem::Update(World& world) {
		world.ForEach<MeshRendererComponent>([&](Entity& entity, MeshRendererComponent& mesh) {
			if (mesh.runtime.loadedName != mesh.model) {
				// 読めなくても同じ名前で毎フレーム探し直さないよう、名前は覚えておく
				mesh.runtime.loadedName = mesh.model;
				mesh.runtime.model = LoadModelByName(mesh.model);
				if (!mesh.runtime.model) {
					Log("[ECS] model not found: " + mesh.model + " (entity " + entity.GetName() + ")\n");
				}
			}
			if (!mesh.runtime.color) {
				mesh.runtime.color = std::make_unique<ObjectColor>();
				mesh.runtime.color->Initialize();
			}
			const auto& c = mesh.color;
			const auto& s = mesh.runtime.sentColor;
			if (c.x != s.x || c.y != s.y || c.z != s.z || c.w != s.w) {
				mesh.runtime.color->SetColor(c);
				mesh.runtime.sentColor = c;
			}
		});

		// 光は最初の1つ。値は毎回 GPU に送る（小さいので差分を見ない）
		world.ForEach<DirectionalLightComponent>([&](Entity&, DirectionalLightComponent& light) {
			if (!light.runtime.light) {
				light.runtime.light = std::make_unique<DirectionalLight>();
				light.runtime.light->Initialize(DirectXCommon::GetInstance()->GetDevice().Get());
			}
			light.runtime.light->data->color = light.color;
			light.runtime.light->data->direction = MyMath::Normalize(light.direction);
			light.runtime.light->data->intensity = light.intensity;
		});
	}

	void RenderSystem::Draw(World& world) {
		const Camera* camera = FindActiveCamera(world);
		if (!camera) { return; }

		DirectionalLight* light = nullptr;
		world.ForEach<DirectionalLightComponent>([&](Entity&, DirectionalLightComponent& l) {
			if (!light && l.runtime.light) { light = l.runtime.light.get(); }
		});
		if (!light) {
			if (!fallbackLight_) {
				fallbackLight_ = std::make_unique<DirectionalLight>();
				fallbackLight_->Initialize(DirectXCommon::GetInstance()->GetDevice().Get());
				fallbackLight_->data->color = { 1.0f, 1.0f, 1.0f, 1.0f };
				fallbackLight_->data->direction = MyMath::Normalize(Vector3{ 0.3f, -1.0f, 0.5f });
				fallbackLight_->data->intensity = 1.0f;
			}
			light = fallbackLight_.get();
		}

		Model::PreDraw();
		world.ForEach<TransformComponent, MeshRendererComponent>(
			[&](Entity&, TransformComponent& transform, MeshRendererComponent& mesh) {
				if (!mesh.runtime.model || !transform.runtime.initialized) { return; }
				mesh.runtime.model->SetDirectionalLight(light);
				mesh.runtime.model->Draw(transform.runtime.world, *camera, mesh.runtime.color.get());
			});
		Model::PostDraw();
	}
}
