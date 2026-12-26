#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "externals/nlohmann/json.hpp"

#include "Math/MyMath.h"
#include "Scripting/ScriptInterop.h"

/// ゲームの C++ スクリプトが読む、ただ1つのヘッダ（`Games/名前/scripts/*.cpp` には自動で入る）。
/// ここにあるのは「番号と名前でエンジンに頼む」窓口だけ。エンジンのクラス（EwanEngine::Entity など）は見せない。
/// なぜこの形かは docs/design/scripting_cpp.md。

using Json = nlohmann::json;
using MyMath::Quaternion;
using MyMath::Vector2;
using MyMath::Vector3;
using MyMath::Vector4;

class Behaviour;
class World;

//=============================================================================
// ゲームの物（エンティティ・World）
//=============================================================================


/// <summary>位置・回転・大きさの写し。書き換えたら SetTransform で戻す</summary>
struct Transform {
	Vector3 position{ 0.0f,0.0f,0.0f };
	Quaternion rotation{ 0.0f,0.0f,0.0f,1.0f };
	Vector3 scale{ 1.0f,1.0f,1.0f };

	/// <summary>前（ローカルの +Z）がワールドでどちらを向いているか</summary>
	Vector3 Forward() const { return MyMath::RotateVector({0.0f,0.0f,1.0f},rotation); }
	/// <summary>ラジアンのオイラー角（X → Y → Z の順に回す。JSON・Inspector と同じ決まり）</summary>
	Vector3 GetEuler() const {return MyMath::MakeEulerFromQuaternion(rotation);}
	void SetEuler(const Vector3& radians) { rotation = MyMath::MakeQuaternionFromEuler(radians); }
};

/// <summary>InputCommand の操作1つ。無い名前なら全部「押していない」</summary>
struct InputAction {
	bool down = false;
	bool pressed = false;
	bool released = false;
	bool doubleTap = false;
	bool singleTap = false;
	Vector2 axis{ 0.0f, 0.0f };
	Vector2 tapDirection{ 0.0f, 0.0f };
};

/// <summary>
/// エンティティ1つ。中身は番号だけで、読み書きはそのつどエンジンに聞く。
/// </summary>
/// <remarks>
/// **空（見つからなかった）のことがある。** `if (Entity e = GetWorld().Find("Boss")) { ... }` と書く。
/// 空のまま使っても落ちず、何も起きない。フィールドに持ち続けてよいが、使う前に IsAlive で確かめる。
/// </remarks>
class Entity {
public:
	Entity() = default;
	Entity(void* world, uint64_t id) : world_(world), id_(id) {}

	/// <summary>空でないか（消えたかどうかは IsAlive）</summary>
	explicit operator bool() const { return world_ != nullptr && id_ != 0; }
	bool operator==(const Entity& other) const { return id_ == other.id_; }
	uint64_t GetId() const { return id_; }

	// --- 名前・生死 ---
	std::string GetName() const;
	/// <summary>まだ World にいるか（消した物は、その更新の終わりまで true のまま）</summary>
	bool IsAlive() const;
	/// <summary>消す予約（実際に消えるのは更新の終わり）。子・孫もまとめて消える</summary>
	void Destroy() const;

	// --- 値 ---
	Transform GetTransform() const;
	void SetTransform(const Transform& transform) const;
	InputAction GetInput(const std::string& action) const;

	// --- 部品 ---
	bool Has(const std::string& component) const;
	/// <summary>
	/// 付いている C++ のスクリプトのうち T にあたる最初の物（基底クラス・インターフェースでもよい）。無ければ nullptr。
	/// **返ったポインタはその更新の中だけで使う**（フィールドに持たない。相手が消えると、消えた物を触って落ちる）
	/// </summary>
	template <class T>
	T* GetComponent() const;
	/// <summary>エンジンの部品をシーンの JSON と同じ形で読む。無ければ null の JSON。遅いので毎フレーム大量に使わない</summary>
	Json GetComponentJson(const std::string& component) const;
	/// <summary>エンジンの部品を、書いたキーだけ変える。例: `SetComponent("UIRect", { {"visible", true} })`。部品が無ければ false</summary>
	bool SetComponent(const std::string& component, const Json& values) const;

private:
	void* world_ = nullptr;
	uint64_t id_ = 0;
};

/// <summary>今回っている World。フィールドに持たず、GetWorld() で毎回取る</summary>
class World {
public:
	explicit World(void* world) : world_(world) {}

	/// <summary>名前で最初に見つかった物。無ければ空</summary>
	Entity Find(const std::string& name) const;
	/// <summary>プレハブ（resources/prefabs/名前.json）を出して親を返す。無ければ空。出した物のスクリプトは次の更新から動く</summary>
	Entity Instantiate(const std::string& prefab) const;
	Entity Instantiate(const std::string& prefab, const Vector3& position, const Quaternion& rotation = {0.0f,0.0f,0.0f,1.0f}) const;
	/// <summary>書いた部品を全部持つ物。例: `for (Entity e : GetWorld().Query({ "Enemy" }))`</summary>
	std::vector<Entity> Query(const std::vector<std::string>& components) const;

private:
	void* world_ = nullptr;
};

//=============================================================================
// 当たり・時間・ログ
//=============================================================================


enum class HitPhase { Enter = 0, Stay = 1, Exit = 2 };

/// <summary>Collider の当たり1つ</summary>
struct Hit {
	/// <summary>当たった相手。Exit のときは、もう消えていることがある</summary>
	Entity other;
	HitPhase phase = HitPhase::Enter;
	/// <summary>自分を相手から離す向き（長さ1）</summary>
	Vector3 normal{ 0.0f, 0.0f, 0.0f };
	/// <summary>当たった位置（だいたい）。見た目に使い、挙動の根拠にしない</summary>
	Vector3 point{ 0.0f, 0.0f, 0.0f };
	/// <summary>めり込みの深さ（押し離す前）</summary>
	float depth = 0.0f;
};

/// <summary>ゲームの時間。スクリプトが呼ばれている間だけ有効</summary>
namespace Time {
	/// <summary>1フレーム（60fps 基準）の秒</summary>
	inline constexpr float kFrameSeconds = 1.0f / 60.0f;

	/// <summary>この更新で進むゲームの時間（秒）。スロー・ヒットストップが効く</summary>
	float DeltaTime();
	/// <summary>この更新で進んだフレーム数（等速で 1、ヒットストップ中は 0）</summary>
	float FrameDelta();
	/// <summary>スロー・ヒットストップに左右されない、この更新の秒</summary>
	float UnscaledDeltaTime();
	/// <summary>ゲームを始めてからのゲームの時間（秒）</summary>
	float TimeSinceStart();
	float UnscaledTimeSinceStart();
	bool IsHitStopped();
	float GetTimeScale();
	/// <summary>時間の速さ（1 = 等速、0.5 = 半分、0 = 止める）</summary>
	void SetTimeScale(float scale);
	/// <summary>実際のフレームで frames の間、ゲームの時間を止める</summary>
	void HitStop(float frames);
}

namespace Debug {
	void Log(const std::string& message);
	/// <summary>直してほしい問題として報告する（起動テストと自動テストが、この数で落ちる）</summary>
	void LogError(const std::string& message);
}

//=============================================================================
// スクリプトの基底クラス
//=============================================================================


/// <summary>
/// エンティティに付けるスクリプト。1クラス＝1部品で、クラスの名前がシーンの JSON のキーになる。
/// </summary>
class Behaviour {
public:
	virtual ~Behaviour() = default;

	/// <summary>最初の Update の直前に1回</summary>
	virtual void Start() {}
	/// <summary>固定の刻みの更新1回ぶん（進んだ時間は Time::DeltaTime）</summary>
	virtual void Update() {}

	// --- 当たり（Update の直前に、前の Collision の結果で呼ばれる） ---
	virtual void OnHitEnter(const Hit& hit) { (void)hit; }
	virtual void OnHitStay(const Hit& hit) { (void)hit; }
	virtual void OnHitExit(const Hit& hit) { (void)hit; }

	/// <summary>UI のボタンが押された（押した物と、その親・祖先に届く）。Update の直前</summary>
	virtual void OnUIAction(const std::string& action, Entity source) { (void)action; (void)source; }

	// --- 自分の物 ---
	Entity GetEntity() const { return entity_; }
	World GetWorld() const { return World(world_); }
	Transform GetTransform() const {return entity_.GetTransform(); }
	void SetTransform(const Transform& transform) const { entity_.SetTransform(transform); }
	InputAction GetInput(const std::string& action) const { return entity_.GetInput(action); }
	template <class T>
	T* GetComponent() const { return entity_.GetComponent<T>(); }

	// --- エンジンが使う（EW_SCRIPT が中身を書く） ---
	virtual bool ReceivesHits() const = 0;
	virtual bool ReceivesUIActions() const = 0;
	/// <summary>エンジンが呼ぶ直前に、自分がどの物かを入れる</summary>
	void Bind(void* world, uint64_t id) { world_ = world; entity_ = Entity(world, id); }

private:
	void* world_ = nullptr;
	Entity entity_;
};

//=============================================================================
// 保存する値と登録（マクロの中身）
//=============================================================================


namespace EwanScript {
	/// <summary>EW_FIELD に書ける型。無い型を書くと、ここの static_assert で止まる</summary>
	template <class V>
	struct FieldType {
		static_assert(sizeof(V) == 0, "EW_FIELD に書ける型は float / double / int / bool / std::string / Vector2 / Vector3 / Vector4 です");
	};
	template <> struct FieldType<float> {
		static constexpr const char* kName = "float";
		static float Read(const Json& j) { return j.get<float>(); }
		static Json Write(float v) { return v; }
	};
	template <> struct FieldType<double> {
		static constexpr const char* kName = "float";
		static double Read(const Json& j) { return j.get<double>(); }
		static Json Write(double v) { return v; }
	};
	template <> struct FieldType<int> {
		static constexpr const char* kName = "int";
		static int Read(const Json& j) { return static_cast<int>(j.get<double>()); }
		static Json Write(int v) { return v; }
	};
	template <> struct FieldType<bool> {
		static constexpr const char* kName = "bool";
		static bool Read(const Json& j) { return j.get<bool>(); }
		static Json Write(bool v) { return v; }
	};
	template <> struct FieldType<std::string> {
		static constexpr const char* kName = "string";
		static std::string Read(const Json& j) { return j.get<std::string>(); }
		static Json Write(const std::string& v) { return v; }
	};
	template <> struct FieldType<Vector2> {
		static constexpr const char* kName = "vec2";
		static Vector2 Read(const Json& j) { return { j.at(0).get<float>(), j.at(1).get<float>() }; }
		static Json Write(const Vector2& v) { return Json::array({ v.x, v.y }); }
	};
	template <> struct FieldType<Vector3> {
		static constexpr const char* kName = "vec3";
		static Vector3 Read(const Json& j) { return { j.at(0).get<float>(), j.at(1).get<float>(), j.at(2).get<float>() }; }
		static Json Write(const Vector3& v) { return Json::array({ v.x, v.y, v.z }); }
	};
	template <> struct FieldType<Vector4> {
		static constexpr const char* kName = "vec4";
		static Vector4 Read(const Json& j) { return { j.at(0).get<float>(), j.at(1).get<float>(), j.at(2).get<float>(), j.at(3).get<float>() }; }
		static Json Write(const Vector4& v) { return Json::array({ v.x, v.y, v.z, v.w }); }
	};

	/// <summary>保存する値1つ。self はスクリプトの本体（T*）の番地</summary>
	struct Field {
		std::string name;
		std::string type;
		std::function<void(void* self, const Json& value)> read;
		std::function<Json(const void* self)> write;
	};

	/// <summary>クラスごとの、保存する値の並び（書いた順）</summary>
	template <class T>
	std::vector<Field>& FieldsOf() {
		static std::vector<Field> fields;
		return fields;
	}

	/// <summary>EW_FIELD が、DLL を読んだときに1回だけ呼ぶ</summary>
	template <class T, class V>
	bool AddField(const char* name, V T::* member) {
		FieldsOf<T>().push_back({ name, FieldType<V>::kName,
			[member](void* self, const Json& value) { static_cast<T*>(self)->*member = FieldType<V>::Read(value); },
			[member](const void* self) { return FieldType<V>::Write(static_cast<const T*>(self)->*member); } });
		return true;
	}

	/// <summary>作ったスクリプト。self は T* の番地（継承が2つあると Behaviour* と番地が違うことがある）</summary>
	struct Instance {
		std::unique_ptr<Behaviour> behaviour;
		void* self = nullptr;
	};

	struct ScriptType {
		std::string name;
		std::function<Instance()> create;
		const std::vector<Field>* fields = nullptr;
	};

	/// <summary>この DLL のスクリプトの表</summary>
	std::vector<ScriptType>& ScriptTypes();

	/// <summary>EW_REGISTER_SCRIPT が、DLL を読んだときに1回だけ呼ぶ</summary>
	template <class T>
	bool RegisterScript(const char* name) {
		static_assert(std::is_base_of_v<Behaviour, T>, "スクリプトは Behaviour を継承してください");
		static_assert(std::is_same_v<typename T::Self, T>, "クラスの頭に EW_SCRIPT(クラス名); を書いてください");
		ScriptTypes().push_back({ name, [] {
			auto script = std::make_unique<T>();
			void* self = script.get();
			return Instance{ std::move(script), self };
		}, &FieldsOf<T>() });
		return true;
	}

	/// <summary>エンティティに付いた、この DLL のスクリプト（どれも、どの物かを入れてある）</summary>
	std::vector<Behaviour*> BehavioursOf(void* world, uint64_t id);
}

template <class T>
T* Entity::GetComponent() const {
	for (Behaviour* behaviour : EwanScript::BehavioursOf(world_, id_)) {
		if (T* match = dynamic_cast<T*>(behaviour)) { return match; }
	}
	return nullptr;
}

//=============================================================================
// スクリプトに書くマクロ
//=============================================================================


/// <summary>
/// スクリプトのクラスの頭に1回書く。後ろは private に戻る。
/// OnHit* / OnUIAction を書いたかをここで調べ、書いていないスクリプトの分はエンジンに聞きに行かない
/// </summary>
#define EW_SCRIPT(ClassName) \
public: \
	using Self = ClassName; \
	bool ReceivesHits() const override { \
		return !(std::is_same_v<decltype(&Self::OnHitEnter), decltype(&Behaviour::OnHitEnter)> \
			&& std::is_same_v<decltype(&Self::OnHitStay), decltype(&Behaviour::OnHitStay)> \
			&& std::is_same_v<decltype(&Self::OnHitExit), decltype(&Behaviour::OnHitExit)>); \
	} \
	bool ReceivesUIActions() const override { \
		return !std::is_same_v<decltype(&Self::OnUIAction), decltype(&Behaviour::OnUIAction)>; \
	} \
private: \
	static_assert(true)

/// <summary>
/// 保存して Inspector に出す値。`EW_FIELD(float, speed, 1.0f);`。初めの値は省ける（0・空）。
/// Vector は波括弧を付けずに並べる: `EW_FIELD(Vector3, offset, 0.0f, 1.0f, 0.0f);`
/// </summary>
#define EW_FIELD(Type, name, ...) \
	Type name{ __VA_ARGS__ }; \
	static inline const bool ewField_##name = EwanScript::AddField<Self>(#name, &Self::name)

/// <summary>.cpp に1回書く。書き忘れると、エディタの一覧に出ない</summary>
#define EW_REGISTER_SCRIPT(ClassName) \
	static const bool ewScript_##ClassName = EwanScript::RegisterScript<ClassName>(#ClassName)
