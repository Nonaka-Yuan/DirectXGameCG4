#include "EwanScript.h"

#include <array>
#include <cstring>
#include <stdexcept>
#include <unordered_map>

#include <eh.h>

using namespace EwanEngine::ScriptInterop;

/// ゲームの C++ スクリプトの DLL の入口。どのゲームの DLL にも、この1ファイルが入る（EwanScript.targets）。
/// エンジンとは関数の表2枚だけでつながる。例外はここで全部受け、エンジン側へ出さない。

namespace {
	//=============================================================================
	// 内部の状態
	//=============================================================================


	/// <summary>作ったスクリプト1つ。番号でエンジンとやり取りする</summary>
	struct Slot {
		EwanScript::Instance instance;
		const EwanScript::ScriptType* type = nullptr;
		bool started = false;
		bool stopped = false; // 例外を出したので止めた（値は残す）
	};

	NativeApi g_api{};              // エンジンの関数の表（写し）
	void* g_currentWorld = nullptr; // 今回っている World（Time が使う）
	std::unordered_map<int32_t, Slot> g_slots;
	int32_t g_nextHandle = 1;

	//=============================================================================
	// 例外を受ける
	//=============================================================================


	/// <summary>
	/// この範囲の間だけ、null を触ったなどの CPU の例外を C++ の例外に替える（/EHa が要る）。
	/// 替えないと catch で受けられず、エディタごと落ちる
	/// </summary>
	class HardwareExceptionScope {
	public:
		HardwareExceptionScope() : previous_(_set_se_translator(&Translate)) {}
		~HardwareExceptionScope() { _set_se_translator(previous_); }
		HardwareExceptionScope(const HardwareExceptionScope&) = delete;
		HardwareExceptionScope& operator=(const HardwareExceptionScope&) = delete;

	private:
		static void Translate(unsigned int code, _EXCEPTION_POINTERS*) {
			constexpr unsigned int kAccessViolation = 0xC0000005;
			throw std::runtime_error(code == kAccessViolation
				? "touched a null or destroyed object (access violation)"
				: std::format("hardware exception 0x{:08X}", code));
		}
		_se_translator_function previous_;
	};

	// ===== 例外を受けて報告する =====
	/// <summary>fn を呼ぶ。例外が出たら「what: 理由」を問題として報告して false</summary>
	template <class Fn>
	bool Guard(const std::string& what, Fn&& fn) {
		HardwareExceptionScope scope;
		std::string reason;
		try {
			fn();
			return true;
		} catch (const std::exception& e) {
			reason = e.what();
		} catch (...) {
			reason = "unknown exception";
		}
		Debug::LogError("[Script] " + what + ": " + reason);
		return false;
	}

	// ===== 番号からスクリプトを引く =====
	Slot* FindSlot(int32_t handle) {
		const auto it = g_slots.find(handle);
		return it == g_slots.end() ? nullptr : &it->second;
	}

	// ===== 文字列をエンジンの箱へ写す =====
	/// <summary>buffer に書けるだけ書き（終端 0 付き）、必要な長さを返す</summary>
	int32_t CopyOut(const std::string& text, char* buffer, int32_t size) {
		if (buffer && size > 0) {
			const size_t count = (std::min)(text.size(), static_cast<size_t>(size - 1));
			std::memcpy(buffer, text.data(), count);
			buffer[count] = '\0';
		}
		return static_cast<int32_t>(text.size());
	}

	// ===== 今の時間 =====
	TimeData ReadTime() {
		TimeData data{};
		if (g_currentWorld) { g_api.GetTime(g_currentWorld, &data); }
		return data;
	}

	//=============================================================================
	// 当たりとボタンを届ける
	//=============================================================================


	// ===== 当たり =====
	void DeliverHits(Behaviour& behaviour, void* world, uint64_t id) {
		int32_t count = g_api.GetHits(world, id, nullptr, 0);
		if (count <= 0) { return; }
		std::vector<HitData> data(static_cast<size_t>(count));
		count = (std::min)(count, g_api.GetHits(world, id, data.data(), count));
		data.resize(static_cast<size_t>(count));
		for (const HitData& d : data) {
			const Hit hit{ Entity(world, d.other), static_cast<HitPhase>(d.phase),{ d.nx, d.ny, d.nz },{ d.px, d.py, d.pz }, d.depth };
			switch (hit.phase) {
			case HitPhase::Enter: behaviour.OnHitEnter(hit); break;
			case HitPhase::Stay: behaviour.OnHitStay(hit); break;
			case HitPhase::Exit: behaviour.OnHitExit(hit); break;
			}
		}
	}

	// ===== UI のボタン =====
	void DeliverUIActions(Behaviour& behaviour, void* world, uint64_t id) {
		int32_t count = g_api.GetUIActions(world, id, nullptr, 0);
		if (count <= 0) { return; }
		std::vector<UIActionData> data(static_cast<size_t>(count));
		count = (std::min)(count, g_api.GetUIActions(world, id, data.data(), count));
		data.resize(static_cast<size_t>(count));
		for (const UIActionData& d : data) {
			behaviour.OnUIAction(std::string(d.action.data(), strnlen(d.action.data(), d.action.size())), Entity(world, d.source));
		}
	}

	//=============================================================================
	// エンジンから呼ばれる関数
	//=============================================================================


	// ===== 全部壊す（DLL を捨てる直前） =====
	void UnloadGame() {
		Guard("unload", [] { g_slots.clear(); });
		g_currentWorld = nullptr;
	}

	int32_t GetSystemCount() { return 0; } // システムは C++ のスクリプトではまだ書けない

	int32_t GetComponentTypeCount() { return static_cast<int32_t>(EwanScript::ScriptTypes().size()); }

	int32_t GetComponentTypeName(int32_t index, char* buffer, int32_t size) {
		const auto& types = EwanScript::ScriptTypes();
		if (index < 0 || static_cast<size_t>(index) >= types.size()) { return -1; }
		return CopyOut(types[index].name, buffer, size);
	}

	// ===== Inspector の欄の型 =====
	int32_t GetComponentSchema(int32_t index, char* buffer, int32_t size) {
		const auto& types = EwanScript::ScriptTypes();
		if (index < 0 || static_cast<size_t>(index) >= types.size()) { return -1; }
		Json schema = Json::object();
		for (const EwanScript::Field& field : *types[index].fields) { schema[field.name] = field.type; }
		return CopyOut(schema.dump(), buffer, size);
	}

	// ===== 作る =====
	int32_t CreateComponent(const char* name) {
		for (const EwanScript::ScriptType& type : EwanScript::ScriptTypes()) {
			if (type.name != name) { continue; }
			Slot slot;
			slot.type = &type;
			if (!Guard("cannot create " + type.name, [&] { slot.instance = type.create(); })) { return 0; }
			const int32_t handle = g_nextHandle++;
			g_slots.emplace(handle, std::move(slot));
			return handle;
		}
		return 0;
	}

	// ===== 壊す =====
	void DestroyComponent(int32_t handle) {
		Guard("destroy", [&] { g_slots.erase(handle); });
	}

	// ===== JSON から読む =====
	/// <summary>書いてあるキーだけ読む。型が合わない値は報告して、今の値のまま</summary>
	int32_t LoadComponent(int32_t handle, const char* text) {
		Slot* slot = FindSlot(handle);
		if (!slot) { return 0; }
		const Json json = Json::parse(text, nullptr, false);
		if (!json.is_object()) { return 0; }
		for (const EwanScript::Field& field : *slot->type->fields) {
			const auto it = json.find(field.name);
			if (it == json.end() || it->is_null()) { continue; }
			Guard("cannot read " + slot->type->name + "." + field.name, [&] { field.read(slot->instance.self, *it); });
		}
		return 1;
	}

	// ===== JSON に書く =====
	int32_t SaveComponent(int32_t handle, char* buffer, int32_t size) {
		const Slot* slot = FindSlot(handle);
		if (!slot) { return -1; }
		int32_t length = -1;
		Guard("cannot save " + slot->type->name, [&] {
			Json json = Json::object();
			for (const EwanScript::Field& field : *slot->type->fields) { json[field.name] = field.write(slot->instance.self); }
			length = CopyOut(json.dump(), buffer, size);
			});
		return length;
	}

	// ===== 更新1回 =====
	/// <summary>Start（最初だけ）→ 当たり → ボタン → Update。例外を出したスクリプトは止める（値は残す）</summary>
	void UpdateBehaviour(int32_t handle, void* world, uint64_t entity) {
		Slot* slot = FindSlot(handle);
		if (!slot || slot->stopped) { return; }
		Behaviour& behaviour = *slot->instance.behaviour;
		g_currentWorld = world;
		behaviour.Bind(world, entity);
		const bool ok = Guard(slot->type->name + " on \"" + behaviour.GetEntity().GetName() + "\" was stopped", [&] {
			if (!slot->started) {
				slot->started = true;
				behaviour.Start();
			}
			if (behaviour.ReceivesHits()) { DeliverHits(behaviour, world, entity); }
			if (behaviour.ReceivesUIActions()) { DeliverUIActions(behaviour, world, entity); }
			behaviour.Update();
			});
		if (!ok) { slot->stopped = true; }
	}
}

//=============================================================================
// DLL の入口
//=============================================================================


// ===== 関数の表を渡し合う =====
/// <summary>
/// エンジンが DLL を読んだ直後に1回呼ぶ。表の大きさが違えば（エンジンと別の版の ScriptInterop.h でビルドした DLL）1 を返して断る
/// </summary>
extern "C" __declspec(dllexport) int32_t EwanScriptInitialize(const NativeApi* native, int32_t nativeSize, ManagedApi* script, int32_t scriptSize) {
	if (nativeSize != static_cast<int32_t>(sizeof(NativeApi)) || scriptSize != static_cast<int32_t>(sizeof(ManagedApi))) { return 1; }
	g_api = *native;
	*script = ManagedApi{
		.UnloadGame = &UnloadGame,
		.GetSystemCount = &GetSystemCount,
		.GetComponentTypeCount = &GetComponentTypeCount,
		.GetComponentTypeName = &GetComponentTypeName,
		.GetComponentSchema = &GetComponentSchema,
		.CreateComponent = &CreateComponent,
		.DestroyComponent = &DestroyComponent,
		.LoadComponent = &LoadComponent,
		.SaveComponent = &SaveComponent,
		.UpdateBehaviour = &UpdateBehaviour,
	};
	return 0;
}

//=============================================================================
// スクリプトの表
//=============================================================================


namespace EwanScript {
	// ===== この DLL のスクリプト =====
	std::vector<ScriptType>& ScriptTypes() {
		static std::vector<ScriptType> types;
		return types;
	}

	// ===== エンティティに付いたスクリプト =====
	std::vector<Behaviour*> BehavioursOf(void* world, uint64_t id) {
		std::vector<Behaviour*> result;
		if (!world || id == 0) { return result; }
		int32_t count = g_api.GetBehaviours(world, id, nullptr, 0);
		if (count <= 0) { return result; }
		std::vector<int32_t> handles(static_cast<size_t>(count));
		count = (std::min)(count, g_api.GetBehaviours(world, id, handles.data(), count));
		handles.resize(static_cast<size_t>(count));
		for (int32_t handle : handles) {
			Slot* slot = FindSlot(handle);
			if (!slot) { continue; }
			// 相手の Update がまだでも GetEntity などが使えるように、先に入れておく
			slot->instance.behaviour->Bind(world, id);
			result.push_back(slot->instance.behaviour.get());
		}
		return result;
	}
}

//=============================================================================
// Entity
//=============================================================================


std::string Entity::GetName() const {
	const int32_t length = g_api.GetName(world_, id_, nullptr, 0);
	if (length < 0) { return {}; }
	std::string name(static_cast<size_t>(length) + 1, '\0');
	g_api.GetName(world_, id_, name.data(), length + 1);
	name.resize(static_cast<size_t>(length));
	return name;
}

bool Entity::IsAlive() const { return *this && g_api.GetName(world_, id_, nullptr, 0) >= 0; }

void Entity::Destroy() const {
	if (*this) { g_api.Destroy(world_, id_); }
}

Transform Entity::GetTransform() const {
	TransformData d{};
	if (!g_api.GetTransform(world_, id_, &d)) { return {}; }
	return { { d.px, d.py, d.pz },{ d.qx, d.qy, d.qz, d.qw },{ d.sx, d.sy, d.sz } };
}

void Entity::SetTransform(const Transform& t) const {
	const TransformData d{ t.position.x, t.position.y, t.position.z,
		t.rotation.x, t.rotation.y, t.rotation.z, t.rotation.w, t.scale.x, t.scale.y, t.scale.z };
	g_api.SetTransform(world_, id_, &d);
}

InputAction Entity::GetInput(const std::string& action) const {
	ActionData d{};
	if (!*this || !g_api.GetAction(world_, id_, action.c_str(), &d)) { return {}; }
	return { d.down != 0, d.pressed != 0, d.released != 0, d.doubleTap != 0, d.singleTap != 0,{ d.axisX, d.axisY },{ d.tapX, d.tapY } };
}

bool Entity::Has(const std::string& component) const { return *this && g_api.HasComponent(world_, id_, component.c_str()) != 0; }

Json Entity::GetComponentJson(const std::string& component) const {
	if (!*this) { return nullptr; }
	const int32_t length = g_api.GetComponentJson(world_, id_, component.c_str(), nullptr, 0);
	if (length < 0) { return nullptr; }
	std::string text(static_cast<size_t>(length) + 1, '\0');
	g_api.GetComponentJson(world_, id_, component.c_str(), text.data(), length + 1);
	text.resize(static_cast<size_t>(length));
	const Json json = Json::parse(text, nullptr, false);
	return json.is_discarded() ? Json() : json;
}

bool Entity::SetComponent(const std::string& component, const Json& values) const {
	return *this && g_api.SetComponentJson(world_, id_, component.c_str(), values.dump().c_str()) != 0;
}

//=============================================================================
// World
//=============================================================================


Entity World::Find(const std::string& name) const { return Entity(world_, g_api.FindEntityByName(world_, name.c_str())); }

Entity World::Instantiate(const std::string& prefab) const {
	return Entity(world_, world_ ? g_api.Instantiate(world_, prefab.c_str(), nullptr) : 0);
}

Entity World::Instantiate(const std::string& prefab, const Vector3& position, const Quaternion& rotation) const {
	const TransformData at{ position.x, position.y, position.z, rotation.x, rotation.y, rotation.z, rotation.w, 1.0f, 1.0f, 1.0f };
	return Entity(world_, world_ ? g_api.Instantiate(world_, prefab.c_str(), &at) : 0);
}

std::vector<Entity> World::Query(const std::vector<std::string>& components) const {
	std::vector<Entity> result;
	const int32_t count = g_api.EntityCount(world_);
	for (int32_t i = 0; i < count; ++i) {
		const Entity entity(world_, g_api.EntityAt(world_, i));
		if (std::ranges::all_of(components, [&](const std::string& component) { return entity.Has(component); })) { result.push_back(entity); }
	}
	return result;
}

//=============================================================================
// Time・Debug
//=============================================================================


namespace Time {
	float DeltaTime() { return ReadTime().deltaTime; }
	float FrameDelta() { return ReadTime().frameDelta; }
	float UnscaledDeltaTime() { return ReadTime().unscaledDeltaTime; }
	float TimeSinceStart() { return ReadTime().time; }
	float UnscaledTimeSinceStart() { return ReadTime().unscaledTime; }
	bool IsHitStopped() { return ReadTime().hitStopped != 0; }
	float GetTimeScale() { return ReadTime().timeScale; }
	void SetTimeScale(float scale) {
		if (g_currentWorld) { g_api.SetTimeScale(g_currentWorld, scale); }
	}
	void HitStop(float frames) {
		if (g_currentWorld) { g_api.HitStop(g_currentWorld, frames); }
	}
}

namespace Debug {
	void Log(const std::string& message) { g_api.Log(message.c_str()); }
	void LogError(const std::string& message) { g_api.ReportProblem(message.c_str()); }
}
