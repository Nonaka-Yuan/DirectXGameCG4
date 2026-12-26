#include "ScriptHost.h"

#include <array>
#include <cmath>
#include <cstring>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <unordered_set>

#include <Windows.h>

#include "CppScripts.h"
#include "ScriptInterop.h"
#include "Base/AssetPath.h"
#include "Base/Logger.h"
#include "Debug/EditorPanels.h"
#include "ECS/Collision/CharacterBody.h"
#include "ECS/Collision/ColliderComponent.h"
#include "ECS/Collision/PhysicsQuery.h"
#include "ECS/Components.h"
#include "ECS/GameFlow.h"
#include "ECS/GameState.h"
#include "ECS/Hierarchy.h"
#include "ECS/ISystem.h"
#include "ECS/JsonInspector.h"
#include "ECS/Prefab.h"
#include "ECS/Input/InputComponents.h"
#include "ECS/Registry.h"
#include "ECS/SceneFlow.h"
#include "ECS/World.h"
#include "ECS/Audio/GameAudio.h"
#include "ECS/Effects/EffectAsset.h"
#include "ECS/Effects/EffectComponent.h"
#include "ECS/Effects/EffectSystem.h"
#include "ECS/UI/UIEvents.h"
#include "ECS/UI/UIMotion.h"
#include "ECS/CameraRig.h"
#include "ECS/UI/UISystem.h"

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

#include "externals/nethost/nethost.h"
#include "externals/nethost/hostfxr.h"
#include "externals/nethost/coreclr_delegates.h"

using namespace EwanEngine::ScriptInterop;
using nlohmann::json;

namespace EwanEngine {

	namespace {
		//=============================================================================
		// 内部の状態
		//=============================================================================


		bool g_runtimeStarted = false;
		bool g_runtimeFailed = false;

		/// <summary>
		/// 読んでいるスクリプトの組（C# と C++ で1つずつ）。どちらも同じ関数の表でつながる
		/// </summary>
		struct ScriptModule {
			const char* language;
			ManagedApi api{};
			/// <summary>捨てるたびに増える。前の組で作った部品が、新しい組の同じ番号の物を触らないように</summary>
			uint32_t generation = 0;
		};
		ScriptModule g_csharp{ "C#" };
		ScriptModule g_cpp{ "C++" };
		std::vector<std::string> g_systemNames;

		// ===== exe の置き場所 =====
		/// <summary>exe の置き場所（scripts/ と nethost.dll はここ）</summary>
		std::filesystem::path ExeDirectory() {
			std::array<wchar_t, MAX_PATH> buffer{};
			GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
			return std::filesystem::path(buffer.data()).parent_path();
		}

		//=============================================================================
		// C# から呼ばれる C++ の関数
		//=============================================================================


		// ===== void* を World に戻す =====
		World& AsWorld(void* world) { return *static_cast<World*>(world); }

		// ===== 番号でエンティティを探す =====
		Entity* FindEntity(void* world, uint64_t id) {
			return world ? AsWorld(world).Find(id) : nullptr;
		}

		// ===== 番号と部品の名前で部品を探す =====
		IComponent* FindComponent(void* world, uint64_t id, const char* component) {
			Entity* entity = FindEntity(world, id);
			const ComponentRegistry::Info* info = component ? ComponentRegistry::FindByName(component) : nullptr;
			return (entity && info) ? entity->GetRaw(info->id) : nullptr;
		}

		// ===== 文字列を C# の箱へ写す =====
		/// <summary>buffer に書けるだけ書き（終端 0 付き）、必要な長さを返す</summary>
		int32_t CopyOut(const std::string& s, char* buffer, int32_t size) {
			if (buffer && size > 0) {
				const size_t n = (std::min)(s.size(), static_cast<size_t>(size - 1));
				std::memcpy(buffer, s.data(), n);
				buffer[n] = '\0';
			}
			return static_cast<int32_t>(s.size());
		}

		/// <summary>module の部品の番号を書く（中身は ManagedComponent の下に）</summary>
		int32_t CollectBehaviours(const ScriptModule& module, Entity& entity, int32_t* out, int32_t max);

		// C# に渡す関数の表（並びは ScriptInterop.h の NativeApi と同じ。名前を付けて埋めるので、足し忘れは nullptr になる）
		const NativeApi kNativeApi = {
			.Log = [](const char* utf8) {
				Log(std::string(utf8 ? utf8 : "") + "\n");
			},
			.EntityCount = [](void* world) -> int32_t {
				return world ? static_cast<int32_t>(AsWorld(world).GetEntities().size()) : 0;
			},
			.EntityAt = [](void* world, int32_t index) -> uint64_t {
				if (!world || index < 0) { return kInvalidEntity; }
				const auto& entities = AsWorld(world).GetEntities();
				return static_cast<size_t>(index) < entities.size() ? entities[index]->GetId() : kInvalidEntity;
			},
			.HasComponent = [](void* world, uint64_t id, const char* component) -> int32_t {
				return FindComponent(world, id, component) ? 1 : 0;
			},
			.GetName = [](void* world, uint64_t id, char* buffer, int32_t size) -> int32_t {
				Entity* entity = FindEntity(world, id);
				return entity ? CopyOut(entity->GetName(), buffer, size) : -1;
			},
			.GetTransform = [](void* world, uint64_t id, TransformData* out) -> int32_t {
				Entity* entity = FindEntity(world, id);
				TransformComponent* t = entity ? entity->Get<TransformComponent>() : nullptr;
				if (!t || !out) { return 0; }
				*out = { t->position.x, t->position.y, t->position.z,
					t->rotation.x, t->rotation.y, t->rotation.z, t->rotation.w,
					t->scale.x, t->scale.y, t->scale.z };
				return 1;
			},
			.SetTransform = [](void* world, uint64_t id, const TransformData* in) -> int32_t {
				Entity* entity = FindEntity(world, id);
				TransformComponent* t = entity ? entity->Get<TransformComponent>() : nullptr;
				if (!t || !in) { return 0; }
				t->position = { in->px, in->py, in->pz };
				t->rotation = MyMath::Normalize(MyMath::Quaternion{ in->qx, in->qy, in->qz, in->qw });
				t->scale = { in->sx, in->sy, in->sz };
				return 1;
			},
			.GetAction = [](void* world, uint64_t id, const char* action, ActionData* out) -> int32_t {
				Entity* entity = FindEntity(world, id);
				InputCommandComponent* command = entity ? entity->Get<InputCommandComponent>() : nullptr;
				const InputActionState* s = (command && action) ? command->Find(action) : nullptr;
				if (!s || !out) { return 0; }
				*out = { s->down, s->pressed, s->released, s->doubleTap, s->singleTap,
					s->axis.x, s->axis.y, s->tapDirection.x, s->tapDirection.y };
				return 1;
			},
			.GetComponentJson = [](void* world, uint64_t id, const char* component, char* buffer, int32_t size) -> int32_t {
				IComponent* c = FindComponent(world, id, component);
				return c ? CopyOut(c->Save().dump(), buffer, size) : -1;
			},
			.SetComponentJson = [](void* world, uint64_t id, const char* component, const char* text) -> int32_t {
				IComponent* c = FindComponent(world, id, component);
				if (!c || !text) { return 0; }
				const json patch = json::parse(text, nullptr, false);
				if (patch.is_discarded() || !patch.is_object()) { return 0; }
				// 書いたキーだけ変えるため、今の値に重ねてから読ませる
				json current = c->Save();
				current.merge_patch(patch);
				c->Load(current);
				return 1;
			},
			.ReportProblem = [](const char* utf8) {
				ReportProblem(std::string(utf8 ? utf8 : ""));
			},
			.GetHits = [](void* world, uint64_t id, HitData* out, int32_t max) -> int32_t {
				Entity* entity = FindEntity(world, id);
				const ColliderComponent* collider = entity ? entity->Get<ColliderComponent>() : nullptr;
				if (!collider) { return -1; }
				const auto& hits = collider->runtime.hits;
				const int32_t count = static_cast<int32_t>(hits.size());
				for (int32_t i = 0; out && i < count && i < max; ++i) {
					const ColliderHit& h = hits[i];
					out[i] = { h.other, static_cast<int32_t>(h.phase),
						h.normal.x, h.normal.y, h.normal.z, h.point.x, h.point.y, h.point.z, h.depth };
				}
				return count;
			},
			.Instantiate = [](void* world, const char* prefab, const TransformData* at) -> uint64_t {
				if (!world || !prefab) { return 0; }
				Prefab::SpawnOptions options;
				MyMath::Vector3 position{};
				MyMath::Quaternion rotation{};
				if (at) {
					position = { at->px, at->py, at->pz };
					rotation = { at->qx, at->qy, at->qz, at->qw };
					options.position = &position;
					options.rotation = &rotation;
				}
				Entity* root = Prefab::Instantiate(*static_cast<World*>(world), prefab, options);
				return root ? root->GetId() : 0;
			},
			.Destroy = [](void* world, uint64_t id) -> int32_t {
				if (!FindEntity(world, id)) { return 0; }
				Prefab::DestroyTree(*static_cast<World*>(world), id);
				return 1;
			},
			.GetTime = [](void* world, TimeData* out) -> int32_t {
				if (!world || !out) { return 0; }
				const GameClock& clock = static_cast<World*>(world)->Clock();
				*out = { clock.DeltaTime(), clock.UnscaledDeltaTime(), clock.FrameDelta(), clock.TimeScale(),
					static_cast<float>(clock.Time()), static_cast<float>(clock.UnscaledTime()), clock.IsHitStopped() ? 1 : 0 };
				return 1;
			},
			.SetTimeScale = [](void* world, float scale) {
				if (world) { static_cast<World*>(world)->Clock().SetTimeScale(scale); }
			},
			.HitStop = [](void* world, float frames) {
				if (world) { static_cast<World*>(world)->Clock().HitStop(frames); }
			},
			.LoadScene = [](const char* name, int32_t fade) -> int32_t {
				SceneFlow* flow = SceneFlow::Active();
				if (!flow || !name) {
					ReportProblem("[Script] Scene.Load: scenes cannot be switched in this game\n");
					return 0;
				}
				std::string error;
				if (!flow->Open(name, fade != 0, &error)) {
					ReportProblem("[Script] Scene.Load(\"" + std::string(name) + "\"): " + error + "\n");
					return 0;
				}
				return 1;
			},
			.GetSceneName = [](char* buffer, int32_t size) -> int32_t {
				SceneFlow* flow = SceneFlow::Active();
				return CopyOut(flow ? flow->CurrentName() : std::string(), buffer, size);
			},
			.GetGameState = [](const char* key, char* buffer, int32_t size) -> int32_t {
				if (!key) { return -1; }
				// 宣言に無いキー（書き間違い）を知らせる
				GameFlow::CheckAccess(key, nullptr);
				const json value = GameState::Get(key);
				return value.is_null() ? -1 : CopyOut(value.dump(), buffer, size);
			},
			.SetGameState = [](const char* key, const char* text) -> int32_t {
				if (!key || !text) { return 0; }
				json value = json::parse(text, nullptr, false);
				if (value.is_discarded()) { return 0; }
				GameFlow::CheckAccess(key, &value);
				GameState::Set(key, std::move(value));
				return 1;
			},
			.ClearGameState = [] { GameState::Clear(); },
			.PlayEffect = [](void* world, const char* name, const TransformData* at) -> uint64_t {
				if (!world || !name) { return 0; }
				if (!EffectLibrary::Get(name)) { return 0; } // 見つからない・読めない理由は表が報告する
				const MyMath::Vector3 position = at ? MyMath::Vector3{ at->px, at->py, at->pz } : MyMath::Vector3{ 0.0f, 0.0f, 0.0f };
				const MyMath::Quaternion rotation = at ? MyMath::Quaternion{ at->qx, at->qy, at->qz, at->qw } : MyMath::Quaternion{ 0.0f, 0.0f, 0.0f, 1.0f };
				return EffectSystem::Play(*static_cast<World*>(world), name, position, rotation);
			},
			.StopEffect = [](void* world, uint64_t id) -> int32_t {
				Entity* entity = FindEntity(world, id);
				EffectEmitterComponent* emitter = entity ? entity->Get<EffectEmitterComponent>() : nullptr;
				if (!emitter) { return 0; }
				emitter->runtime.requestStop = true;
				return 1;
			},
			.PlayAudio = [](const char* name, const float* position, float volume, float pitch) -> uint32_t {
				if (!name) { return 0; }
				GameAudio::PlayOptions options;
				if (position) {
					options.hasPosition = true;
					options.position = { position[0], position[1], position[2] };
				}
				options.volume = volume;
				options.pitch = pitch;
				return GameAudio::Play(name, options);
			},
			.StopAudio = [](uint32_t handle) { GameAudio::Stop(handle); },
			.PlayMusic = [](const char* name, float fadeSeconds) -> int32_t { return name && GameAudio::PlayMusic(name, fadeSeconds) ? 1 : 0; },
			.StopMusic = [](float fadeSeconds) { GameAudio::StopMusic(fadeSeconds); },
			.SetAudioGroupVolume = [](const char* group, float volume) { if (group) { GameAudio::SetGroupVolume(group, volume); } },
			.GetAudioGroupVolume = [](const char* group) -> float { return group ? GameAudio::GetGroupVolume(group) : 1.0f; },
			.GetBehaviours = [](void* world, uint64_t id, int32_t* out, int32_t max) -> int32_t {
				Entity* entity = FindEntity(world, id);
				return entity ? CollectBehaviours(g_csharp, *entity, out, max) : -1;
			},
			.FindEntityByName = [](void* world, const char* name) -> uint64_t {
				Entity* entity = (world && name) ? AsWorld(world).FindByName(name) : nullptr;
				return entity ? entity->GetId() : 0;
			},
			.FindChild = [](void* world, uint64_t id, const char* name) -> uint64_t {
				Entity* root = FindEntity(world, id);
				if (!root || !name) { return 0; }
				const std::string exact = name;
				const std::string renamed = exact + "#"; // プレハブから出すと "Hitbox#2" になる
				// 近い順（幅優先）。親が輪になっていても止まるよう、見た物を覚える
				std::vector<Entity*> queue = { root };
				std::unordered_set<const Entity*> seen = { root };
				for (size_t i = 0; i < queue.size(); ++i) {
					for (Entity* child : Hierarchy::ChildrenOf(AsWorld(world), *queue[i])) {
						if (!seen.insert(child).second) { continue; }
						const std::string& childName = child->GetName();
						if (childName == exact || childName.starts_with(renamed)) { return child->GetId(); }
						queue.push_back(child);
					}
				}
				return 0;
			},
			.GetParent = [](void* world, uint64_t id) -> uint64_t {
				Entity* entity = FindEntity(world, id);
				// UI なら UIRect の parent、それ以外は Transform の parent
				const std::string& parentName = entity ? Hierarchy::ParentName(*entity) : std::string();
				if (parentName.empty()) { return 0; }
				Entity* parent = AsWorld(world).FindByName(parentName);
				return parent ? parent->GetId() : 0;
			},
			.Raycast = [](void* world, const float* origin, const float* direction, float maxDistance, const char* layers, uint64_t ignore, RayHitData* out) -> int32_t {
				if (!world || !origin || !direction) { return 0; }
				PhysicsQuery::RayHit hit;
				if (!PhysicsQuery::Raycast(AsWorld(world), { origin[0], origin[1], origin[2] }, { direction[0], direction[1], direction[2] }, maxDistance,
					ColliderComponent::SplitLayers(layers ? layers : ""), ignore, hit)) {
					return 0;
				}
				if (out) {
					*out = { hit.entity, hit.point.x, hit.point.y, hit.point.z, hit.normal.x, hit.normal.y, hit.normal.z, hit.distance };
				}
				return 1;
			},
			.OverlapSphere = [](void* world, const float* center, float radius, const char* layers, uint64_t ignore, uint64_t* out, int32_t max) -> int32_t {
				if (!world || !center) { return 0; }
				const std::vector<EntityId> found = PhysicsQuery::OverlapSphere(AsWorld(world), { center[0], center[1], center[2] }, radius,
					ColliderComponent::SplitLayers(layers ? layers : ""), ignore);
				const int32_t count = static_cast<int32_t>(found.size());
				for (int32_t i = 0; out && i < count && i < max; ++i) { out[i] = found[i]; }
				return count;
			},
			.SetActionSource = [](void* world, uint64_t id, const char* action, int32_t down, float axisX, float axisY) -> int32_t {
				Entity* entity = FindEntity(world, id);
				InputCommandComponent* command = entity ? entity->Get<InputCommandComponent>() : nullptr;
				if (!command || !action) { return 0; }
				if (!command->Find(action)) {
					auto& reported = command->runtime.reportedUnknown;
					if (std::find(reported.begin(), reported.end(), action) == reported.end()) {
						reported.emplace_back(action);
						ReportProblem("[Script] SetInput: " + entity->GetName() + " has no input action \"" + action + "\" in " + command->map + "\n");
					}
					return 0;
				}
				command->WriteDown(action, down != 0);
				// スティックと同じく長さ1まで
				const float length = std::sqrt(axisX * axisX + axisY * axisY);
				const float scale = length > 1.0f ? 1.0f / length : 1.0f;
				if (length > 0.0f) { command->WriteAxis(action, { axisX * scale, axisY * scale }); }
				return 1;
			},
			.GetCharacter = [](void* world, uint64_t id, CharacterData* out) -> int32_t {
				Entity* entity = FindEntity(world, id);
				const CharacterBodyComponent* body = entity ? entity->Get<CharacterBodyComponent>() : nullptr;
				if (!body) { return 0; }
				if (out) {
					const auto& rt = body->runtime;
					*out = { rt.velocity.x, rt.velocity.y, rt.velocity.z, rt.groundNormal.x, rt.groundNormal.y, rt.groundNormal.z, rt.grounded ? 1 : 0 };
				}
				return 1;
			},
			.SetCharacterVelocity = [](void* world, uint64_t id, float x, float y, float z) -> int32_t {
				Entity* entity = FindEntity(world, id);
				CharacterBodyComponent* body = entity ? entity->Get<CharacterBodyComponent>() : nullptr;
				if (!body) { return 0; }
				body->runtime.velocity = { x, y, z };
				return 1;
			},
			.MoveCharacter = [](void* world, uint64_t id, float x, float y, float z) -> int32_t {
				Entity* entity = FindEntity(world, id);
				CharacterBodyComponent* body = entity ? entity->Get<CharacterBodyComponent>() : nullptr;
				if (!body) { return 0; }
				body->RequestMove({ x, y, z });
				return 1;
			},
			.GetUIActions = [](void* world, uint64_t id, UIActionData* out, int32_t max) -> int32_t {
				if (!world) { return 0; }
				const std::vector<UIEvents::Action>* actions = UIEvents::Get(AsWorld(world), id);
				if (!actions) { return 0; }
				const int32_t count = static_cast<int32_t>(actions->size());
				for (int32_t i = 0; out && i < count && i < max; ++i) {
					out[i].source = (*actions)[i].source;
					strncpy_s(out[i].action.data(), out[i].action.size(), (*actions)[i].action.c_str(), _TRUNCATE);
				}
				return count;
			},
			.UICommand = [](void* world, uint64_t id, int32_t command, const char* name, int32_t flag) -> int32_t {
				Entity* entity = FindEntity(world, id);
				if (!entity || !entity->Has<UIRectComponent>()) { return 0; }
				switch (command) {
				case 0: return name && UIMotions::Play(AsWorld(world), *entity, name, flag != 0) ? 1 : 0;
				case 1: return name && UIMotions::Stop(*entity, name) ? 1 : 0;
				case 2: UIMotions::Show(*entity); return 1;
				case 3: UIMotions::Hide(AsWorld(world), *entity); return 1;
				case 4: return UISystem::SetFocus(AsWorld(world), entity->GetId()) ? 1 : 0;
				case 5: UISystem::focus = kInvalidEntity; return 1;
				default: return 0;
				}
			},
			.PostKick = [](void* world, const char* effect, float strength, float seconds, const float* color) -> int32_t {
				if (!world || !effect) { return 0; }
				PostKicks::Target target;
				if (!PostKicks::Parse(effect, target)) {
					ReportProblem(std::string("[Script] PostEffects.Kick: unknown effect \"") + effect + "\" (" + PostKicks::Names() + ")\n");
					return 0;
				}
				const MyMath::Vector3 c = color ? MyMath::Vector3{ color[0], color[1], color[2] } : MyMath::Vector3{ 1.0f, 1.0f, 1.0f };
				AsWorld(world).PostEffectKicks().Kick(target, strength, seconds, c);
				return 1;
			},
			.ClearPostKicks = [](void* world) {
				if (world) { AsWorld(world).PostEffectKicks().Clear(); }
			},
			.CameraShake = [](float strength, float seconds) { CameraRig::Shake(strength, seconds); },
			.GetCamera = [](void* world, float* out) -> int32_t {
				if (!world || !out) { return 0; }
				const CameraComponent* camera = CameraRig::Used(AsWorld(world));
				if (!camera) { return 0; }
				const MyMath::Matrix4x4 w = MyMath::Inverse(camera->runtime.view);
				out[0] = w.m[3][0]; out[1] = w.m[3][1]; out[2] = w.m[3][2];
				out[3] = w.m[2][0]; out[4] = w.m[2][1]; out[5] = w.m[2][2];
				out[6] = camera->runtime.fovDegrees;
				return 1;
			},
			.ExitScene = [](const char* exit) -> int32_t {
				if (!exit) { return 0; }
				std::string error;
				if (!GameFlow::TakeExit(exit, &error)) {
					ReportProblem("[Script] Scene.Exit(\"" + std::string(exit) + "\"): " + error + "\n");
					return 0;
				}
				return 1;
			},
		};

		// ===== C++ のスクリプトに渡す表 =====
		/// <summary>違うのは GetBehaviours だけ。番号は組ごとに付くので、自分の組の部品だけを返す</summary>
		NativeApi MakeCppApi() {
			NativeApi api = kNativeApi;
			api.GetBehaviours = [](void* world, uint64_t id, int32_t* out, int32_t max) -> int32_t {
				Entity* entity = FindEntity(world, id);
				return entity ? CollectBehaviours(g_cpp, *entity, out, max) : -1;
			};
			return api;
		}

		//=============================================================================
		// .NET の起動
		//=============================================================================


		// ===== .NET を起動して C# の入口を呼ぶ =====
		/// <summary>
		/// hostfxr で .NET を起動し、エンジンの C# の入口（Host.Initialize）を呼びます。1プロセスに1回だけ。
		/// </summary>
		bool StartRuntime() {
			if (g_runtimeStarted) { return true; }
			if (g_runtimeFailed) { return false; }
			g_runtimeFailed = true; // 途中で失敗したら、二度と試さない（毎回ログが出ないように）

			// --- エンジンの C# の dll ---
			const std::filesystem::path dir = ExeDirectory();
			const std::filesystem::path engineDll = dir / L"scripts" / L"EwanEngine.Scripting.dll";
			const std::filesystem::path runtimeConfig = dir / L"scripts" / L"EwanEngine.Scripting.runtimeconfig.json";
			if (!std::filesystem::exists(engineDll) || !std::filesystem::exists(runtimeConfig)) {
				ReportProblem("[Script] scripts/EwanEngine.Scripting.dll not found next to the exe\n");
				return false;
			}

			// --- hostfxr.dll を探す（nethost） ---
			// nethost は「入っている .NET の hostfxr.dll の場所」を教えてくれるだけの小さな dll。
			// 起動時に自動で読ませず、ここで読む（C# を使わないゲームは nethost.dll が無くても起動できるように）
			HMODULE nethost = LoadLibraryW((dir / L"nethost.dll").c_str());
			if (!nethost) {
				ReportProblem("[Script] nethost.dll not found next to the exe\n");
				return false;
			}
			using GetHostfxrPathFn = int(NETHOST_CALLTYPE*)(char_t*, size_t*, const get_hostfxr_parameters*);
			auto getHostfxrPath = reinterpret_cast<GetHostfxrPathFn>(GetProcAddress(nethost, "get_hostfxr_path"));

			std::array<wchar_t, MAX_PATH> hostfxrPath{};
			size_t size = hostfxrPath.size();
			const std::wstring assemblyPath = engineDll.wstring();
			// exe の隣に dotnet/（host/fxr と shared/Microsoft.NETCore.App）があれば、それを先に使う（配ったフォルダ。遊ぶ人は .NET を入れなくてよい）。
			// 無ければ PC に入っている .NET（DOTNET_ROOT か Program Files の dotnet）
			const std::filesystem::path bundled = dir / L"dotnet";
			std::error_code bundledError;
			const bool useBundled = std::filesystem::is_directory(bundled / L"host" / L"fxr", bundledError);
			const std::wstring dotnetRoot = bundled.wstring();
			get_hostfxr_parameters params{ sizeof(get_hostfxr_parameters), assemblyPath.c_str(), useBundled ? dotnetRoot.c_str() : nullptr };
			if (!getHostfxrPath || getHostfxrPath(hostfxrPath.data(), &size, &params) != 0) {
				ReportProblem(useBundled
					? "[Script] the bundled .NET (dotnet/ next to the exe) is broken\n"
					: "[Script] .NET runtime not found (install the .NET 10 runtime, or put it in dotnet/ next to the exe)\n");
				return false;
			}
			const std::filesystem::path hostfxrFile(hostfxrPath.data());
			const std::u8string hostfxrUtf8 = hostfxrFile.u8string();
			Log(std::string("[Script] .NET: ") + (useBundled ? "bundled (dotnet/ next to the exe)" : "installed on this PC")
				+ " " + std::string(hostfxrUtf8.begin(), hostfxrUtf8.end()) + "\n");

			// --- hostfxr の関数を取る ---
			HMODULE hostfxr = LoadLibraryW(hostfxrPath.data());
			if (!hostfxr) {
				ReportProblem("[Script] cannot load hostfxr.dll\n");
				return false;
			}
			auto initialize = reinterpret_cast<hostfxr_initialize_for_runtime_config_fn>(
				GetProcAddress(hostfxr, "hostfxr_initialize_for_runtime_config"));
			auto getDelegate = reinterpret_cast<hostfxr_get_runtime_delegate_fn>(
				GetProcAddress(hostfxr, "hostfxr_get_runtime_delegate"));
			auto close = reinterpret_cast<hostfxr_close_fn>(GetProcAddress(hostfxr, "hostfxr_close"));
			if (!initialize || !getDelegate || !close) {
				ReportProblem("[Script] hostfxr.dll is missing functions\n");
				return false;
			}

			// --- .NET を起動して、dll を読む道具を受け取る ---
			hostfxr_handle context = nullptr;
			// 0 と 1（もう起動していた）と 2 は成功。失敗は負の値
			// 同梱の .NET なら、その場所を渡す（渡さないと PC に入っている .NET の中から、使う版を探してしまう）
			const std::wstring hostPath = (dir / L"EwanEditor.exe").wstring();
			hostfxr_initialize_parameters initParams{ sizeof(hostfxr_initialize_parameters), hostPath.c_str(), dotnetRoot.c_str() };
			const int rc = initialize(runtimeConfig.c_str(), useBundled ? &initParams : nullptr, &context);
			if (rc < 0 || !context) {
				ReportProblem("[Script] cannot start .NET (hostfxr_initialize_for_runtime_config failed)\n");
				if (context) { close(context); }
				return false;
			}

			load_assembly_fn loadAssembly = nullptr;
			get_function_pointer_fn getFunctionPointer = nullptr;
			getDelegate(context, hdt_load_assembly, reinterpret_cast<void**>(&loadAssembly));
			getDelegate(context, hdt_get_function_pointer, reinterpret_cast<void**>(&getFunctionPointer));
			close(context);
			if (!loadAssembly || !getFunctionPointer) {
				ReportProblem("[Script] cannot get .NET delegates\n");
				return false;
			}

			// --- エンジンの C# を読み、関数の表を渡し合う ---
			// エンジンの C# は既定の読み込み口へ（ゲームの C# は C# 側で、捨てられる読み込み口へ読む）
			if (loadAssembly(assemblyPath.c_str(), nullptr, nullptr) != 0) {
				ReportProblem("[Script] cannot load EwanEngine.Scripting.dll\n");
				return false;
			}
			using InitializeFn = int(CORECLR_DELEGATE_CALLTYPE*)(const NativeApi*, ManagedApi*);
			InitializeFn hostInitialize = nullptr;
			if (getFunctionPointer(L"EwanEngine.Host, EwanEngine.Scripting", L"Initialize",
				UNMANAGEDCALLERSONLY_METHOD, nullptr, nullptr, reinterpret_cast<void**>(&hostInitialize)) != 0 || !hostInitialize) {
				ReportProblem("[Script] EwanEngine.Host.Initialize not found\n");
				return false;
			}
			if (hostInitialize(&kNativeApi, &g_csharp.api) != 0) {
				ReportProblem("[Script] EwanEngine.Host.Initialize failed\n");
				return false;
			}

			g_runtimeFailed = false;
			g_runtimeStarted = true;
			Log("[Script] .NET started\n");
			return true;
		}

		//=============================================================================
		// C# のシステムを C++ の ISystem に見せる
		//=============================================================================


		/// <summary>中身は C# 側の番号だけ。Update / Draw をそのまま C# へ流します</summary>
		class ManagedSystem : public ISystem {
		public:
			explicit ManagedSystem(int32_t handle) : handle_(handle) {}
			~ManagedSystem() override {
				if (handle_ != 0 && g_csharp.api.DestroySystem) { g_csharp.api.DestroySystem(handle_); }
			}
			void Update(World& world) override { g_csharp.api.UpdateSystem(handle_, &world); }
			void Draw(World& world) override { g_csharp.api.DrawSystem(handle_, &world); }

		private:
			int32_t handle_;
		};

		/// <summary>C# で作れなかった名前のための空のシステム（シーンは読める・何もしない）</summary>
		class NullSystem : public ISystem {};

		//=============================================================================
		// スクリプトの部品（C# と C++ の Behaviour）を IComponent に見せる
		//=============================================================================


		/// <summary>
		/// 中身はスクリプト側の番号だけ。保存・読み込み・インスペクタは JSON でやり取りします。
		/// </summary>
		class ManagedComponent : public IComponent {
		public:
			ManagedComponent(ScriptModule& module, int32_t handle, std::shared_ptr<const json> schema)
				: module_(module), generation_(module.generation), handle_(handle), schema_(std::move(schema)) {}
			~ManagedComponent() override {
				if (IsLive()) { module_.api.DestroyComponent(handle_); }
			}

			void Load(const json& data) override {
				// C# で作れなかったときも、読んだ値は持っておいて保存で書き戻す（消さない）
				fallback_ = data;
				if (IsLive()) { module_.api.LoadComponent(handle_, data.dump().c_str()); }
			}

			json Save() const override {
				if (!IsLive()) { return fallback_.is_object() ? fallback_ : json::object(); }
				const int32_t length = module_.api.SaveComponent(handle_, nullptr, 0);
				if (length < 0) { return json::object(); }
				std::string text(static_cast<size_t>(length) + 1, '\0');
				module_.api.SaveComponent(handle_, text.data(), length + 1);
				text.resize(static_cast<size_t>(length));
				json result = json::parse(text, nullptr, false);
				return result.is_object() ? result : json::object();
			}

			void Inspect() override {
				// 欄の型は C# から貰ったスキーマで決める（JSON だけだと 1.0f が整数の欄に見える）
				json data = Save();
				if (InspectJson(data, schema_.get())) { Load(data); }
			}

			void Update(World& world, EntityId entity) {
				if (IsLive()) { module_.api.UpdateBehaviour(handle_, &world, entity); }
			}

			int32_t Handle() const { return handle_; }
			/// <summary>中身がまだあるか（作れなかった・組が捨てられた後は false）</summary>
			bool IsLive() const { return handle_ != 0 && generation_ == module_.generation; }
			bool BelongsTo(const ScriptModule& module) const { return &module_ == &module; }

		private:
			ScriptModule& module_;
			uint32_t generation_;
			int32_t handle_;
			std::shared_ptr<const json> schema_;
			json fallback_;
		};

		// ===== エンティティのスクリプトの部品の番号を集める =====
		int32_t CollectBehaviours(const ScriptModule& module, Entity& entity, int32_t* out, int32_t max) {
			int32_t count = 0;
			for (ComponentTypeId type : entity.GetComponentTypes()) {
				const auto* component = dynamic_cast<ManagedComponent*>(entity.GetRaw(type));
				if (!component || !component->BelongsTo(module) || !component->IsLive()) { continue; }
				if (out && count < max) { out[count] = component->Handle(); }
				++count;
			}
			return count;
		}

		/// <summary>
		/// 付いている Behaviour の Update を、エンティティの順・付けた順に呼びます。
		/// シーンの JSON の "systems" に "Behaviours" と書いた位置で回ります。
		/// </summary>
		class BehaviourSystem : public ISystem {
		public:
			void Update(World& world) override {
				// 先に並べてから呼ぶ（Update の中で部品が足し引きされても、回している配列が壊れない）
				std::vector<std::pair<EntityId, ComponentTypeId>> targets;
				for (const auto& entity : world.GetEntities()) {
					for (ComponentTypeId type : entity->GetComponentTypes()) {
						if (dynamic_cast<ManagedComponent*>(entity->GetRaw(type))) {
							targets.emplace_back(entity->GetId(), type);
						}
					}
				}
				for (const auto& [id, type] : targets) {
					Entity* entity = world.Find(id);
					auto* component = entity ? dynamic_cast<ManagedComponent*>(entity->GetRaw(type)) : nullptr;
					if (component) { component->Update(world, id); }
				}
			}
		};

		constexpr const char* kBehaviourSystemName = "Behaviours";
		std::vector<std::string> g_componentNames;

		// ===== C# から文字列を受け取る（長さを聞いてから箱を用意する） =====
		std::string ReadString(int32_t (*fn)(int32_t, char*, int32_t), int32_t index) {
			const int32_t length = fn(index, nullptr, 0);
			if (length < 0) { return {}; }
			std::string text(static_cast<size_t>(length) + 1, '\0');
			fn(index, text.data(), length + 1);
			text.resize(static_cast<size_t>(length));
			return text;
		}
	}

	namespace {
		//=============================================================================
		// 実行中の入れ替えとゲームの C# のビルド
		//=============================================================================


		/// <summary>今動いているゲームの dll の名前（拡張子なし）。空ならゲームの C# を読んでいない</summary>
		std::wstring g_assemblyName;
		std::vector<IScriptReloadListener*> g_listeners;

		/// <summary>
		/// .cs の見張りと裏のビルド。Release では使わない（製品にソースもビルドの道具も無い）。
		/// </summary>
		struct HotReload {
			bool enabled = false;
			std::filesystem::path projectFile;
			std::filesystem::path sourceDir;
			/// <summary>ビルドの出力先。**exe の隣の scripts/ には出さない**（動いているエンジンの C# の dll が掴まれていて上書きできない）</summary>
			std::filesystem::path outputDir;
			std::pair<std::filesystem::file_time_type, int> lastSeen{};
			int framesUntilCheck = 0;
			/// <summary>変わったのを見つけてから、書き終わるのを待つ残りフレーム（保存が何回か続くことがある）</summary>
			int settleFrames = -1;
			bool rebuildQueued = false;

			HANDLE process = nullptr;
			enum class Status { Idle, Building, Succeeded, Failed } status = Status::Idle;
			std::string lastError;
		} g_hot;

		constexpr int kCheckIntervalFrames = 30; // 見張りの間隔（更新の回数）
		constexpr int kSettleFrames = 15;        // 変わってからビルドを始めるまで待つ回数

		// ===== ソースの一番新しい書き換え時刻 =====
		/// <summary>
		/// .cs と .csproj のうち一番新しい書き換え時刻と、ファイルの数（bin / obj は見ない）。
		/// 数も見るのは、消したときに気づくため。フォルダの時刻は使わない（同じフォルダの .cpp を保存しても変わる）
		/// </summary>
		std::pair<std::filesystem::file_time_type, int> SourceState(const std::filesystem::path& dir) {
			std::error_code ec;
			std::filesystem::file_time_type newest{};
			int count = 0;
			for (auto it = std::filesystem::recursive_directory_iterator(dir, ec);
				!ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
				const std::filesystem::path& p = it->path();
				if (it->is_directory()) {
					const auto name = p.filename().wstring();
					if (name == L"bin" || name == L"obj") { it.disable_recursion_pending(); }
					continue;
				}
				const auto ext = p.extension().wstring();
				if (ext != L".cs" && ext != L".csproj") { continue; }
				++count;
				const auto time = it->last_write_time(ec);
				if (!ec && time > newest) { newest = time; }
			}
			return { newest, count };
		}

		// ===== 裏でビルドを始める（入れ替え用） =====
		void StartBuild() {
			std::filesystem::create_directories(g_hot.outputDir);
			const std::filesystem::path log = g_hot.outputDir / L"build.log";
#ifdef _DEBUG
			const wchar_t* configuration = L"Debug";
#else
			const wchar_t* configuration = L"Development";
#endif
			// 出力は build.log へ。窓は出さない
			std::wstring command = L"cmd.exe /c dotnet build \"" + g_hot.projectFile.wstring() + L"\" -c " + configuration
				+ L" -o \"" + g_hot.outputDir.wstring() + L"\" -nologo -v q > \"" + log.wstring() + L"\" 2>&1";

			STARTUPINFOW startup{ sizeof(STARTUPINFOW) };
			PROCESS_INFORMATION info{};
			if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &info)) {
				g_hot.status = HotReload::Status::Failed;
				g_hot.lastError = "cannot start dotnet build";
				ReportProblem("[Script] cannot start dotnet build\n");
				return;
			}
			CloseHandle(info.hThread);
			g_hot.process = info.hProcess;
			g_hot.status = HotReload::Status::Building;
			Log("[Script] scripts changed, building...\n");
		}

		// ===== ビルドのログの最初のエラー =====
		/// <summary>失敗したビルドのログから、最初の error の行を拾う（ImGui に出す用）</summary>
		std::string FirstErrorLine(const std::filesystem::path& log) {
			std::ifstream file(log);
			std::string line;
			std::string first;
			// dotnet build は同じエラーを2回書くことがある（途中と最後）。1回だけ出す
			std::vector<std::string> seen;
			while (std::getline(file, line)) {
				if (line.find(": error ") == std::string::npos) { continue; }
				if (std::find(seen.begin(), seen.end(), line) != seen.end()) { continue; }
				seen.push_back(line);
				Log("[Script] " + line + "\n");
				if (first.empty()) { first = line; }
			}
			return first.empty() ? "build failed (see " + log.string() + ")" : first;
		}

		/// <summary>今読む C# の dll（空なら C# のスクリプトは無い）</summary>
		std::filesystem::path g_csharpDll;
		int g_reloadCount = 0; // 入れ替えた回数（C# と C++ の合計）

		bool LoadModules();

		// ===== ゲームの C# のビルドの出力先 =====
		/// <summary>ゲームの C# のビルドの出力先（exe の隣の game_scripts/<ゲームのフォルダの名前>/）。ゲームごとに別で、エンジンの C# の dll とも別。
		/// "games" にしない（Windows では Games と同じ名前になり、ゲームの置き場と取り違える）</summary>
		std::filesystem::path GameOutputDir() {
			return ExeDirectory() / L"game_scripts" / GetGameRoot().filename();
		}

		// ===== ゲームの C# をビルドして待つ =====
		/// <summary>
		/// ゲームの C# をビルドして待つ（ゲームを開くとき）。ソースとエンジンの C# の dll より新しい dll があればビルドしない
		/// </summary>
		bool BuildGameScripts(const std::filesystem::path& project, const std::filesystem::path& outputDir, const std::filesystem::path& dll) {
			// --- 作ってある dll が新しければそのまま ---
			std::error_code ec;
			if (std::filesystem::exists(dll, ec)) {
				const auto built = std::filesystem::last_write_time(dll, ec);
				const auto engineApi = std::filesystem::last_write_time(ExeDirectory() / L"scripts" / L"EwanEngine.Scripting.dll", ec);
				// 消した .cs にも気づくように、ここではフォルダの時刻も見る（.cpp を足しても作り直すが、開くときの1回だけ）
				const auto folder = std::filesystem::last_write_time(project.parent_path(), ec);
				if (built >= SourceState(project.parent_path()).first && built >= folder && built >= engineApi) { return true; }
			}
			std::filesystem::create_directories(outputDir, ec);
			const std::filesystem::path log = outputDir / L"build.log";
#ifdef _DEBUG
			const wchar_t* configuration = L"Debug";
#else
			const wchar_t* configuration = L"Development";
#endif
			const bool haveOld = std::filesystem::exists(dll, ec);

			// --- dotnet があるか ---
			// dotnet が無い PC（.NET SDK を入れていない。配ったフォルダを開いた人など）では作り直せない。
			// 作ってある dll があればそれを使う（問題にしない。この PC で直す物が無いので）
			std::array<wchar_t, MAX_PATH> dotnetPath{};
			if (SearchPathW(nullptr, L"dotnet.exe", nullptr, static_cast<DWORD>(dotnetPath.size()), dotnetPath.data(), nullptr) == 0) {
				if (haveOld) {
					Log("[Script] the .NET SDK (dotnet) is not on this PC, so the game scripts are not rebuilt; using the ones built before\n");
					return true;
				}
				ReportProblem("[Script] the game scripts are not built and the .NET 10 SDK (dotnet) is not on this PC\n");
				return false;
			}
			// --- ビルドして終わるのを待つ ---
			std::wstring command = L"cmd.exe /c dotnet build \"" + project.wstring() + L"\" -c " + configuration
				+ L" -o \"" + outputDir.wstring() + L"\" -nologo -v q > \"" + log.wstring() + L"\" 2>&1";
			Log("[Script] building the game scripts (" + project.filename().string() + ")...\n");
			STARTUPINFOW startup{ sizeof(STARTUPINFOW) };
			PROCESS_INFORMATION info{};
			if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &info)) {
				if (haveOld) {
					Log("[Script] cannot start dotnet build; using the game scripts built before\n");
					return true;
				}
				ReportProblem("[Script] cannot start dotnet build (is the .NET 10 SDK installed?)\n");
				return false;
			}
			CloseHandle(info.hThread);
			// 初めてのビルドは NuGet の復元もあるので長めに待つ
			WaitForSingleObject(info.hProcess, 5 * 60 * 1000);
			DWORD exitCode = 1;
			GetExitCodeProcess(info.hProcess, &exitCode);
			CloseHandle(info.hProcess);
			if (exitCode != 0 || !std::filesystem::exists(dll, ec)) {
				// 書き間違いなど。直す物なので問題として出す。前に作った dll があれば、それで動かし続ける（ゲームが丸ごと止まらないように）
				ReportProblem("[Script] the game scripts did not build: " + FirstErrorLine(log) + (haveOld ? " (running the scripts built before)" : "") + "\n");
				return haveOld && std::filesystem::exists(dll, ec);
			}
			return true;
		}
	}

	//=============================================================================
	// ゲームの C# を読む・入れ替える
	//=============================================================================


	namespace {
		// ===== ゲームの C# を決める =====
		/// <summary>読む dll を g_csharpDll に入れ、見張りの準備をする。C# のスクリプトが無ければ required のときだけ問題にする</summary>
		bool OpenCSharp(const std::wstring& assemblyName, bool required) {
			// ゲームのフォルダの scripts/<名前>.csproj があれば、ここでビルドしてから読む（ゲームごとの C++ のプロジェクトは無い）。
			// 無ければ（配ったフォルダ）、exe の隣の scripts/<名前>.dll か game_scripts/<ゲーム>/<名前>.dll（ビルド済みの物）
			const std::filesystem::path project = GetGameRoot() / L"scripts" / (assemblyName + L".csproj");
			const bool hasProject = std::filesystem::exists(project);
			std::filesystem::path dll = ExeDirectory() / L"scripts" / (assemblyName + L".dll");
			if (hasProject || !std::filesystem::exists(dll)) { dll = GameOutputDir() / (assemblyName + L".dll"); }
			if (!hasProject && !std::filesystem::exists(dll)) {
				if (required) { ReportProblem("[Script] game scripts not found: " + dll.string() + "\n"); }
				return !required;
			}
			if (!StartRuntime()) { return false; }
			if (hasProject && !BuildGameScripts(project, GameOutputDir(), dll)) { return false; }
			g_csharpDll = dll;

#ifndef NDEBUG
			// --- 見張りの準備（csproj が無ければ入れ替えなしで動く） ---
			if (hasProject) {
				g_hot.projectFile = project;
				g_hot.enabled = true;
				g_hot.sourceDir = project.parent_path();
				g_hot.outputDir = GameOutputDir() / L"hot";
				g_hot.lastSeen = SourceState(g_hot.sourceDir);
			}
#endif
			return true;
		}

		// ===== C# の見張りと裏のビルド =====
		/// <summary>ビルドが通って新しい dll ができたら、その1回だけ true</summary>
		bool UpdateCSharp() {
			if (!g_hot.enabled) { return false; }

			// --- 見張り（毎フレームは重いので間引く） ---
			if (--g_hot.framesUntilCheck <= 0) {
				g_hot.framesUntilCheck = kCheckIntervalFrames;
				const auto now = SourceState(g_hot.sourceDir);
				if (now != g_hot.lastSeen) {
					g_hot.lastSeen = now;
					g_hot.settleFrames = kSettleFrames;
				}
			}
			if (g_hot.settleFrames >= 0 && --g_hot.settleFrames < 0) {
				// ビルド中にまた変わったら、終わってからもう一度
				if (g_hot.status == HotReload::Status::Building) {
					g_hot.rebuildQueued = true;
				} else {
					StartBuild();
				}
			}

			// --- 裏のビルドの終わりを待つ（止まらずに覗くだけ） ---
			if (g_hot.status != HotReload::Status::Building || WaitForSingleObject(g_hot.process, 0) != WAIT_OBJECT_0) {
				return false;
			}
			DWORD exitCode = 1;
			GetExitCodeProcess(g_hot.process, &exitCode);
			CloseHandle(g_hot.process);
			g_hot.process = nullptr;

			if (g_hot.rebuildQueued) {
				// 結果は古いので捨てて、新しいソースでもう一度
				g_hot.rebuildQueued = false;
				StartBuild();
				return false;
			}
			if (exitCode != 0) {
				// 失敗したら今のコードのまま動かし続ける
				g_hot.status = HotReload::Status::Failed;
				g_hot.lastError = FirstErrorLine(g_hot.outputDir / L"build.log");
				return false;
			}
			g_hot.status = HotReload::Status::Succeeded;
			g_hot.lastError.clear();
			g_csharpDll = g_hot.outputDir / (g_assemblyName + L".dll");
			return true;
		}
	}

	// ===== ゲームのスクリプトを読む =====
	bool ScriptHost::LoadGame(const std::wstring& assemblyName) {
		UnloadGame();
		g_assemblyName = assemblyName;
		const bool hasCpp = CppScripts::Open(GetGameRoot() / L"scripts", assemblyName, GameOutputDir() / L"cpp");
		const bool csharpReady = OpenCSharp(assemblyName, !hasCpp);
		return LoadModules() && csharpReady;
	}

	// ===== 見張りと入れ替え（更新の頭） =====
	void ScriptHost::Update() {
		if (g_assemblyName.empty()) { return; }
		// 両方の進み具合を見てから、まとめて1回で入れ替える
		const bool cppBuilt = CppScripts::Update();
		const bool csharpBuilt = UpdateCSharp();
		if (!cppBuilt && !csharpBuilt) { return; }

		// --- 入れ替え。ここは更新の頭なので、GPU の物を捨ててよい ---
		for (IScriptReloadListener* listener : g_listeners) { listener->OnBeforeScriptReload(); }
		const bool loaded = LoadModules();
		for (IScriptReloadListener* listener : g_listeners) { listener->OnAfterScriptReload(); }
		if (loaded) {
			++g_reloadCount;
			Log("[Script] reloaded scripts\n");
		}
	}

	// ===== C# の部品の名前 =====
	const std::vector<std::string>& ScriptHost::GetComponentNames() { return g_componentNames; }

	//=============================================================================
	// エディタ（ImGui）と入れ替えの知らせ
	//=============================================================================


	// ===== Scripts パネル =====
	void ScriptHost::DrawImGui() {
#ifdef USE_IMGUI
		if (g_assemblyName.empty()) { return; }
		if (!EditorPanels::Begin("Scripts")) { return; }
		ImGui::Text("入れ替えた回数: %d", g_reloadCount);

		// --- C++ ---
		ImGui::SeparatorText("C++ のビルド");
		switch (CppScripts::GetStatus()) {
		case CppScripts::Status::None: ImGui::TextDisabled("無し（scripts/*.vcxproj が無い）"); break;
		case CppScripts::Status::Watching: ImGui::TextUnformatted("scripts/ の書き換えを見ています"); break;
		case CppScripts::Status::Building: ImGui::TextUnformatted("ビルド中..."); break;
		case CppScripts::Status::Failed:
			ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "ビルドに失敗しました。前のコードのまま動いています");
			ImGui::TextWrapped("%s", CppScripts::LastError().c_str());
			break;
		}
		if (CppScripts::GetStatus() != CppScripts::Status::None && ImGui::Button("今ビルドする##cpp")) { CppScripts::RequestBuild(); }

		// --- C# ---
		ImGui::SeparatorText("C# のビルド");
		if (!g_hot.enabled) {
			ImGui::TextDisabled("無し（scripts/*.csproj が無い）");
		} else {
			switch (g_hot.status) {
			case HotReload::Status::Idle: ImGui::TextUnformatted("scripts/ の書き換えを見ています"); break;
			case HotReload::Status::Building: ImGui::TextUnformatted("ビルド中..."); break;
			case HotReload::Status::Succeeded: ImGui::TextUnformatted("入れ替えた"); break;
			case HotReload::Status::Failed:
				ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "ビルドに失敗しました。前のコードのまま動いています");
				ImGui::TextWrapped("%s", g_hot.lastError.c_str());
				break;
			}
			if (ImGui::Button("今ビルドする") && g_hot.status != HotReload::Status::Building) {
				StartBuild();
			}
		}
		ImGui::SeparatorText("スクリプトの部品");
		for (const std::string& name : g_componentNames) { ImGui::BulletText("%s", name.c_str()); }
		ImGui::SeparatorText("C# のシステム");
		for (const std::string& name : g_systemNames) { ImGui::BulletText("%s", name.c_str()); }
		ImGui::End();
#endif
	}

	// ===== 入れ替えを知らせる相手を足す =====
	void ScriptHost::AddReloadListener(IScriptReloadListener* listener) {
		if (std::find(g_listeners.begin(), g_listeners.end(), listener) == g_listeners.end()) {
			g_listeners.push_back(listener);
		}
	}

	// ===== 入れ替えを知らせる相手を外す =====
	void ScriptHost::RemoveReloadListener(IScriptReloadListener* listener) {
		std::erase(g_listeners, listener); // std::erase は vector から同じ値の物を全部取り除く
	}

	//=============================================================================
	// 登録表に載せる・外す
	//=============================================================================


	namespace {
		// ===== 名前を外して dll を捨てる =====
		/// <summary>登録表からスクリプトの名前を外し、dll を捨てる（見張りは止めない。入れ替えでも使う）</summary>
		void UnloadScripts() {
			for (const std::string& name : g_systemNames) {
				SystemRegistry::Unregister(name);
			}
			g_systemNames.clear();
			for (const std::string& name : g_componentNames) {
				ComponentRegistry::Unregister(name);
			}
			g_componentNames.clear();
			SystemRegistry::Unregister(kBehaviourSystemName);

			// --- C# ---
			++g_csharp.generation;
			if (g_runtimeStarted && g_csharp.api.UnloadGame) { g_csharp.api.UnloadGame(); }

			// --- C++ ---
			// 先にスクリプトを全部壊してから DLL を捨てる（逆だと、消えたコードのデストラクタを呼んで落ちる）
			++g_cpp.generation;
			if (g_cpp.api.UnloadGame) { g_cpp.api.UnloadGame(); }
			g_cpp.api = ManagedApi{};
			CppScripts::Unload();
		}

		// ===== 部品を登録表に載せる =====
		void RegisterComponents(ScriptModule& module) {
			const int32_t componentCount = module.api.GetComponentTypeCount();
			int registered = 0;
			for (int32_t i = 0; i < componentCount; ++i) {
				const std::string componentName = ReadString(module.api.GetComponentTypeName, i);
				if (ComponentRegistry::FindByName(componentName)) {
					Log(std::string("[Script] ") + module.language + " component '" + componentName + "' has the same name as another component and was ignored\n");
					continue;
				}
				json schema = json::parse(ReadString(module.api.GetComponentSchema, i), nullptr, false);
				auto sharedSchema = std::make_shared<const json>(schema.is_object() ? schema : json::object());
				ComponentRegistry::RegisterFactory(componentName, [&module, componentName, sharedSchema]() -> std::unique_ptr<IComponent> {
					// 作れなくても（0）部品は作る。値を持っておき、保存で消さないため
					return std::make_unique<ManagedComponent>(module, module.api.CreateComponent(componentName.c_str()), sharedSchema);
				}, { kBehaviourSystemName });
				g_componentNames.push_back(componentName);
				++registered;
			}
			Log("[Script] loaded " + std::to_string(registered) + " " + module.language + " component(s)\n");
		}

		// ===== C# のシステムを登録表に載せる =====
		void RegisterCSharpSystems() {
			const int32_t systemCount = g_csharp.api.GetSystemCount();
			for (int32_t i = 0; i < systemCount; ++i) {
				const std::string systemName = ReadString(g_csharp.api.GetSystemName, i);
				if (SystemRegistry::FindByName(systemName)) {
					// C++ と同じ名前は C++ を優先（後から C# で上書きされて挙動が変わらないように）
					Log("[Script] C# system '" + systemName + "' has the same name as a C++ system and was ignored\n");
					continue;
				}
				SystemRegistry::RegisterFactory(systemName, [systemName]() -> std::unique_ptr<ISystem> {
					const int32_t handle = g_csharp.api.CreateSystem(systemName.c_str());
					if (handle == 0) { return std::make_unique<NullSystem>(); }
					return std::make_unique<ManagedSystem>(handle);
				});
				g_systemNames.push_back(systemName);
			}
		}

		// ===== スクリプトを読んで登録表に載せる =====
		/// <summary>前の物は先に外す。C++ を先に載せるので、同じ名前なら C++ が勝つ（C# から移すとき、C++ の版を足すだけで替わる）</summary>
		bool LoadModules() {
			UnloadScripts();
			bool ok = true;
			if (CppScripts::HasDll()) {
				if (CppScripts::Load(MakeCppApi(), g_cpp.api)) { RegisterComponents(g_cpp); } else { ok = false; }
			}
			if (!g_csharpDll.empty()) {
				if (g_csharp.api.LoadGame(g_csharpDll.c_str()) == 0) {
					RegisterCSharpSystems();
					RegisterComponents(g_csharp);
				} else {
					ok = false;
				}
			}
			// Behaviour を回すシステム。スクリプトを読んでいる間だけ登録する（読んでいなければ JSON 上は「未登録」で残る）
			if (!g_componentNames.empty()) { SystemRegistry::Register<BehaviourSystem>(kBehaviourSystemName); }
			return ok;
		}
	}

	// ===== ゲームの C# を捨てる =====
	void ScriptHost::UnloadGame() {
		UnloadScripts();
		CppScripts::Close();
		g_csharpDll.clear();
		// ゲームを終えるので見張りも止める。走っているビルドは終わるのを待たずに手放す（結果は使わない）
		if (g_hot.process) { CloseHandle(g_hot.process); }
		g_hot = HotReload{};
		g_assemblyName.clear();
	}

	// ===== C# のシステムの名前 =====
	const std::vector<std::string>& ScriptHost::GetSystemNames() {
		return g_systemNames;
	}
}