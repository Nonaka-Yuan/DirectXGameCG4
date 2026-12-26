# C++ スクリプト ① C++ の DLL を C# と並べて読む（手順書）

2026-12-25 に作った手順書。元にしたのは `5c62f9a`。設計と「なぜ」は `docs/design/scripting_cpp.md`。
載せたコードは、リポジトリの写しに入れてビルドし、動かして確かめた物（最後の「写しで確かめたこと」）。

## 何を・なぜ
ゲームごとの C++ の DLL を、今の C# と**並べて**読めるようにする。C# はまだ消さない。並べておけば、スクリプトを少しずつ移し、そのたびに自動テストで確かめられる。

設計の要点は4つ。
- **境目は今の関数の表2枚のまま。** 新しい DLL は、C# が埋めていた `ManagedApi` と同じ表を埋める。だからエンジンから見ると「スクリプトの組がもう1つ増えた」だけになる。
- **部品は、自分がどの組の何代目かを覚える。** DLL を捨てた後に、もう無いコードを呼ばないため。
- **「全部壊してから DLL を捨てる」順番を守る。** 逆にすると、消えたデストラクタを呼んで落ちる。
- **例外は DLL の入口で全部受ける。** null を触っても、止まるのはその部品だけ。

### この回でできること・まだできないこと
| できる | 次の回（②） |
|---|---|
| `EW_FIELD` の値の保存と Inspector | 音・シーン・GameState・カメラ・エフェクト・物理・体・UI・アニメーションの API |
| Entity・World・Time・入力・当たり・UI のボタン・`GetComponent<T>` | 「新しいスクリプト...」で C++ を作る（今はまだ `.cs` ができる） |
| 保存すると入れ替わる・エラーを Scripts パネルに出す | エラーを押すとその行が開く・Inspector の「失敗」・シーンの控え |

## 変えるファイル
| 段 | ファイル | |
|---|---|---|
| 1 | `project/EwanEngine/Scripting/Cpp/EwanScript.h`・`ScriptModule.cpp`・`EwanScript.props` | 新しい。DLL に入る側 |
| 2 | `Games/Sandbox/scripts/Sandbox.Scripts.vcxproj`・`FollowX.h`・`FollowX.cpp` | 新しい。`FollowX.cs` は消す |
| 3 | `project/EwanEngine/Scripting/CppScripts.h`・`CppScripts.cpp` | 新しい。エンジン側（ビルド・見張り・読む） |
| 4 | `project/EwanEngine/Scripting/ScriptHost.cpp` | 直す（17 か所） |
| 5 | `project/EwanEngine/Scripting/ScriptFiles.cpp`・`EwanEngine.vcxproj`・`.filters` | 直す |
| 6 | CLAUDE.md・`Scripting/CLAUDE.md`・`docs/history.md` | 直す |

- **段 1〜2 と、段 3〜5 の2回に分けてビルドする。** 1〜2 はエンジンを触らないので、DLL だけを先に確かめられる。
- **④（C# を消す）が終わるまで、配布物（`package.mjs`）は作らない。** 配布は C# の dll しか入れないので、C++ に移した部品が抜ける。
- **①〜⑥・⑧⑨ の空のファイルと、⑪ の登録は済んでいる（2026-12-26）。** 中身を書くだけでよい。③ と ④ は Visual Studio が作る形の仮の中身なので、**丸ごと**置き換える（足すと `ScriptModule.cpp` が二重に入る）。
- 新しい `.h` と `.cpp` は UTF-8 BOM・CRLF。`.vcxproj` と `.props` は BOM 無しでよい。

---

## 1. DLL に入る側
`project/EwanEngine/Scripting/Cpp/` を作り、3つ入れる。**エンジンの `EwanEngine.vcxproj` には足さない**（ゲームの DLL としてビルドする物。エンジンに入れると、同じ関数が exe にもできる）。

### ① `Cpp/EwanScript.h`
スクリプトが読むただ1つのヘッダ。

```cpp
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
	Vector3 position{ 0.0f, 0.0f, 0.0f };
	Quaternion rotation{ 0.0f, 0.0f, 0.0f, 1.0f };
	Vector3 scale{ 1.0f, 1.0f, 1.0f };

	/// <summary>前（ローカルの +Z）がワールドでどちらを向いているか</summary>
	Vector3 Forward() const { return MyMath::RotateVector({ 0.0f, 0.0f, 1.0f }, rotation); }
	/// <summary>ラジアンのオイラー角（X → Y → Z の順に回す。JSON・Inspector と同じ決まり）</summary>
	Vector3 GetEuler() const { return MyMath::MakeEulerFromQuaternion(rotation); }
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
	Entity Instantiate(const std::string& prefab, const Vector3& position, const Quaternion& rotation = { 0.0f, 0.0f, 0.0f, 1.0f }) const;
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
	Transform GetTransform() const { return entity_.GetTransform(); }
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
```

**読みどころ**
- `EW_FIELD` は「メンバ変数の宣言」と「表に1回だけ足す `static inline` の変数」の2つに広がる。`static` の変数は DLL を読んだときに書いた順で作られるので、Inspector の並びも書いた順になる。
- `EW_FIELD(float, speed, 1.0f)` の初めの値は `float speed{ 1.0f };` になる。だから Vector は波括弧を付けずに `0.0f, 1.0f, 0.0f` と並べる。
- `EW_SCRIPT` の `ReceivesHits` は「`OnHit*` を自分で書いたか」をコンパイル時に調べる。書いていなければ `&Self::OnHitEnter` の型が `Behaviour` の物のままになる。C# で型を調べて覚えていた所の代わり。
- `Instance` が `Behaviour*` と `void* self` の両方を持つのは、2つ継ぐと番地がずれることがあるため。`EW_FIELD` の読み書きには `T*` の番地が要る。

### ② `Cpp/ScriptModule.cpp`
DLL の入口。C# の `Host.cs` にあたる。

```cpp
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
			const Hit hit{ Entity(world, d.other), static_cast<HitPhase>(d.phase), { d.nx, d.ny, d.nz }, { d.px, d.py, d.pz }, d.depth };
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
	return { { d.px, d.py, d.pz }, { d.qx, d.qy, d.qz, d.qw }, { d.sx, d.sy, d.sz } };
}

void Entity::SetTransform(const Transform& t) const {
	const TransformData d{ t.position.x, t.position.y, t.position.z,
		t.rotation.x, t.rotation.y, t.rotation.z, t.rotation.w, t.scale.x, t.scale.y, t.scale.z };
	g_api.SetTransform(world_, id_, &d);
}

InputAction Entity::GetInput(const std::string& action) const {
	ActionData d{};
	if (!*this || !g_api.GetAction(world_, id_, action.c_str(), &d)) { return {}; }
	return { d.down != 0, d.pressed != 0, d.released != 0, d.doubleTap != 0, d.singleTap != 0, { d.axisX, d.axisY }, { d.tapX, d.tapY } };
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
```

**読みどころ**
- エンジンが呼ぶ関数は `Guard` を通す。`HardwareExceptionScope` は、null を触った CPU の例外を C++ の例外に替える。これが効くには `/EHa` が要る（③ の `ExceptionHandling`）。
- 表を埋めるとき名前を付けて書く（`.UnloadGame = ...`）ので、書いていない物は nullptr になる。C++ には `LoadGame`（DLL を読むのはエンジン側）とシステムの関数が無い。

### ③ `Cpp/EwanScript.props`

```xml
<?xml version="1.0" encoding="utf-8"?>
<!--
  ゲームの C++ スクリプト（Games/名前/scripts/*.vcxproj）のビルドの設定。ゲームの vcxproj には設定を書かず、ここに集める。

  Common.props は読まない。エンジンとは関数の表だけでつながるので、エンジンと同じ設定にそろえる必要が無い。
  EwanScriptOutDir と EwanScriptPdbName は、エンジンがビルドするときに渡す（Visual Studio でビルドするときは空で、普通の場所に出る）。
-->
<Project xmlns="http://schemas.microsoft.com/developer/msbuild/2003">
  <PropertyGroup>
    <EwanScriptDir>$(MSBuildThisFileDirectory)</EwanScriptDir>
    <EwanEngineDir>$(MSBuildThisFileDirectory)..\..\</EwanEngineDir>
    <OutDir Condition="'$(EwanScriptOutDir)' != ''">$(EwanScriptOutDir)\</OutDir>
    <OutDir Condition="'$(EwanScriptOutDir)' == ''">$(EwanEngineDir)..\..\generated\outputs\$(ProjectName)\$(Configuration)\</OutDir>
    <IntDir Condition="'$(EwanScriptOutDir)' != ''">$(EwanScriptOutDir)\obj\</IntDir>
    <IntDir Condition="'$(EwanScriptOutDir)' == ''">$(EwanEngineDir)..\..\generated\obj\$(ProjectName)\$(Configuration)\</IntDir>
    <EwanScriptPdbName Condition="'$(EwanScriptPdbName)' == ''">$(ProjectName)</EwanScriptPdbName>
    <LinkIncremental>false</LinkIncremental>
  </PropertyGroup>

  <ItemDefinitionGroup>
    <ClCompile>
      <LanguageStandard>stdcpp20</LanguageStandard>
      <ConformanceMode>true</ConformanceMode>
      <WarningLevel>Level3</WarningLevel>
      <SDLCheck>true</SDLCheck>
      <AdditionalOptions>/utf-8 %(AdditionalOptions)</AdditionalOptions>
      <MultiProcessorCompilation>true</MultiProcessorCompilation>
      <AdditionalIncludeDirectories>$(EwanScriptDir);$(EwanEngineDir);$(EwanEngineDir)..\;%(AdditionalIncludeDirectories)</AdditionalIncludeDirectories>
      <!-- null を触ったときの例外を catch で受けるため（ScriptModule.cpp の HardwareExceptionScope） -->
      <ExceptionHandling>Async</ExceptionHandling>
      <!-- デバッグの情報は .obj に入れる（Visual Studio をつないだままでも作り直せるように） -->
      <DebugInformationFormat>OldStyle</DebugInformationFormat>
      <!-- 全部の .cpp の頭に EwanScript.h を入れ、読むのは1回で済ませる -->
      <PrecompiledHeader>Use</PrecompiledHeader>
      <PrecompiledHeaderFile>EwanScript.h</PrecompiledHeaderFile>
      <ForcedIncludeFiles>EwanScript.h</ForcedIncludeFiles>
    </ClCompile>
    <Link>
      <SubSystem>Windows</SubSystem>
      <GenerateDebugInformation>true</GenerateDebugInformation>
      <!-- pdb はビルドごとに別の名前にする。デバッガが前の pdb を掴んでいても、リンクが止まらないように -->
      <ProgramDatabaseFile>$(OutDir)$(EwanScriptPdbName).pdb</ProgramDatabaseFile>
    </Link>
  </ItemDefinitionGroup>
  <ItemDefinitionGroup Condition="'$(Configuration)'=='Debug'">
    <ClCompile>
      <PreprocessorDefinitions>_DEBUG;_WINDOWS;%(PreprocessorDefinitions)</PreprocessorDefinitions>
      <RuntimeLibrary>MultiThreadedDebug</RuntimeLibrary>
      <Optimization>Disabled</Optimization>
    </ClCompile>
  </ItemDefinitionGroup>
  <ItemDefinitionGroup Condition="'$(Configuration)'=='Development'">
    <ClCompile>
      <PreprocessorDefinitions>_WINDOWS;%(PreprocessorDefinitions)</PreprocessorDefinitions>
      <RuntimeLibrary>MultiThreaded</RuntimeLibrary>
      <Optimization>Disabled</Optimization>
    </ClCompile>
  </ItemDefinitionGroup>
  <ItemDefinitionGroup Condition="'$(Configuration)'=='Release'">
    <ClCompile>
      <PreprocessorDefinitions>NDEBUG;_WINDOWS;%(PreprocessorDefinitions)</PreprocessorDefinitions>
      <RuntimeLibrary>MultiThreaded</RuntimeLibrary>
      <Optimization>MaxSpeed</Optimization>
    </ClCompile>
  </ItemDefinitionGroup>

  <!-- どのゲームの DLL にも入る物 -->
  <ItemGroup>
    <ClCompile Include="$(EwanScriptDir)ScriptModule.cpp">
      <PrecompiledHeader>Create</PrecompiledHeader>
    </ClCompile>
    <ClCompile Include="$(EwanEngineDir)Math\MyMath.cpp">
      <PrecompiledHeader>NotUsing</PrecompiledHeader>
      <ForcedIncludeFiles></ForcedIncludeFiles>
    </ClCompile>
    <ClInclude Include="$(EwanScriptDir)EwanScript.h" />
  </ItemGroup>
</Project>
```

---

## 2. Sandbox の C++ スクリプト
最初に移すのは `FollowX`（海を自機の x に付いていかせる）。小さく、ほかのスクリプトと呼び合わず、台本 `shooter_sea` がある。

### ④ `Games/Sandbox/scripts/Sandbox.Scripts.vcxproj`

```xml
<?xml version="1.0" encoding="utf-8"?>
<!-- Sandbox の C++ スクリプト。ビルドはエンジンがゲームを開くときと、書き換えたときにやる。設定は EwanScript.props -->
<Project DefaultTargets="Build" xmlns="http://schemas.microsoft.com/developer/msbuild/2003">
  <ItemGroup Label="ProjectConfigurations">
    <ProjectConfiguration Include="Debug|x64">
      <Configuration>Debug</Configuration>
      <Platform>x64</Platform>
    </ProjectConfiguration>
    <ProjectConfiguration Include="Development|x64">
      <Configuration>Development</Configuration>
      <Platform>x64</Platform>
    </ProjectConfiguration>
    <ProjectConfiguration Include="Release|x64">
      <Configuration>Release</Configuration>
      <Platform>x64</Platform>
    </ProjectConfiguration>
  </ItemGroup>
  <PropertyGroup Label="Globals">
    <ProjectGuid>{5B0E7D94-2C61-4F3A-9E58-71A6C4D20B37}</ProjectGuid>
    <Keyword>Win32Proj</Keyword>
  </PropertyGroup>
  <Import Project="$(VCTargetsPath)\Microsoft.Cpp.Default.props" />
  <PropertyGroup Label="Configuration">
    <ConfigurationType>DynamicLibrary</ConfigurationType>
    <PlatformToolset>v145</PlatformToolset>
    <CharacterSet>Unicode</CharacterSet>
    <UseDebugLibraries Condition="'$(Configuration)'=='Debug'">true</UseDebugLibraries>
  </PropertyGroup>
  <Import Project="$(VCTargetsPath)\Microsoft.Cpp.props" />
  <Import Project="..\..\..\project\EwanEngine\Scripting\Cpp\EwanScript.props" />
  <!-- scripts の中の .cpp と .h は全部入る（ファイルを足しても、ここは直さない） -->
  <ItemGroup>
    <ClCompile Include="**\*.cpp" />
    <ClInclude Include="**\*.h" />
  </ItemGroup>
  <Import Project="$(VCTargetsPath)\Microsoft.Cpp.targets" />
</Project>
```

エンジンのソリューション（`DirectXGameCG.slnx`）には足さない。スクリプトを書くときは、この vcxproj を直接 Visual Studio で開く。

### ⑤ `FollowX.h`

```cpp
#pragma once
#include "EwanScript.h"

/// <summary>
/// 決めた相手（target）の x に合わせて横へ動く（y と z と向きはそのまま）。どこまで進んでも下に敷いてある、大きな背景（海の水面など）に付ける。
/// </summary>
/// <remarks>
/// 見た目だけ。当たりは持たせない。相手が動いた後に合わせるのは次の更新なので 1 フレーム遅れるが、一色の大きな板なので見えない。
/// </remarks>
class FollowX : public Behaviour {
	EW_SCRIPT(FollowX);

public:
	/// <summary>x を合わせる相手の名前</summary>
	EW_FIELD(std::string, target, "player");

	void Update() override;
};
```

### ⑥ `FollowX.cpp`

```cpp
#include "FollowX.h"

EW_REGISTER_SCRIPT(FollowX);

// ===== 更新 =====
void FollowX::Update() {
	const Entity followed = GetWorld().Find(target);
	if (!followed) { return; }
	const float x = followed.GetTransform().position.x;
	Transform t = GetTransform();
	if (t.position.x == x) { return; }
	t.position.x = x;
	SetTransform(t);
}
```

### ⑦ `FollowX.cs` を消す
残しても C++ が勝つが、同じ物が2つあると直す所を間違える。

### ここで1回ビルドする
リポジトリの直下で:
```powershell
& "C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe" Games\Sandbox\scripts\Sandbox.Scripts.vcxproj /p:Configuration=Debug /p:Platform=x64 /v:minimal
```
`generated/outputs/Sandbox.Scripts/Debug/Sandbox.Scripts.dll` ができれば、1〜2 は正しい。
**この時点ではエディタを動かさない。** `FollowX.cs` を消したので、段 5 が終わるまで海が付いてこない。

---

## 3. エンジン側: ビルド・見張り・DLL を読む

### ⑧ `Scripting/CppScripts.h`

```cpp
#pragma once
#include <filesystem>
#include <string>

#include "ScriptInterop.h"

namespace EwanEngine::CppScripts {

	/// ゲームの C++ スクリプト（`Games/名前/scripts/*.cpp`）の DLL を、ビルドする・見張る・読む・捨てる。
	/// 登録表に載せるのと入れ替えの順番は ScriptHost（C# と同じ道を通す）。なぜこの形かは docs/design/scripting_cpp.md。

	enum class Status { None, Watching, Building, Failed };

	// --- ゲームを開く・閉じる ---
	/// <summary>
	/// `sourceDir/名前.vcxproj` があれば、要るときだけビルドして待つ。無ければ `outputDir` に作ってある DLL を使う。
	/// </summary>
	/// <returns>読める DLL があるか（C++ スクリプトの無いゲームも false。問題にはしない）</returns>
	bool Open(const std::filesystem::path& sourceDir, const std::wstring& name, const std::filesystem::path& outputDir);
	void Close();
	bool HasDll();

	// --- 見張りとビルド ---
	/// <summary>更新の頭で毎回呼ぶ。裏のビルドが通って新しい DLL ができたら、その1回だけ true（呼んだ側が入れ替える）</summary>
	bool Update();
	void RequestBuild();
	Status GetStatus();
	/// <summary>最後に失敗したビルドの、最初のエラー</summary>
	const std::string& LastError();

	// --- 読む・捨てる ---
	/// <summary>DLL の写しを読んで、関数の表を渡し合う</summary>
	bool Load(const ScriptInterop::NativeApi& native, ScriptInterop::ManagedApi& api);
	/// <summary>DLL を捨てる。**先に `api.UnloadGame` でスクリプトを全部壊しておくこと**</summary>
	void Unload();
}
```

### ⑨ `Scripting/CppScripts.cpp`

```cpp
#include "CppScripts.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <iterator>
#include <optional>
#include <vector>

#include <Windows.h>

#include "Base/AssetPath.h"
#include "Base/Logger.h"

namespace fs = std::filesystem;
using namespace EwanEngine::ScriptInterop;

namespace EwanEngine::CppScripts {

	namespace {
		//=============================================================================
		// 内部の状態
		//=============================================================================


		struct State {
			std::wstring name;
			fs::path sourceDir;
			fs::path project;   // 無ければ空（配ったフォルダ。ビルドも見張りもしない）
			fs::path outputDir;
			fs::path dll;

			// --- 見張り ---
			std::string seen;     // 最後に見たソースの目印
			std::string building; // 今ビルドしているソースの目印
			int framesUntilCheck = 0;
			int settleFrames = -1; // 変わってからビルドを始めるまで待つ残り（保存が何回か続くことがある）

			// --- ビルド ---
			HANDLE process = nullptr;
			std::wstring pdbName;
			Status status = Status::None;
			std::string lastError;
		};
		State g_state;
		HMODULE g_module = nullptr;
		int g_loadCount = 0; // 読んだ回数（写しの名前を毎回変える）

		constexpr int kCheckIntervalFrames = 30;        // 見張りの間隔（更新の回数）
		constexpr int kSettleFrames = 15;               // 変わってからビルドを始めるまで待つ回数
		constexpr DWORD kOpenBuildTimeoutMs = 5 * 60 * 1000;

		// ===== パスを UTF-8 の文字列に =====
		std::string ToUtf8(const fs::path& path) {
			const std::u8string s = path.generic_u8string();
			return std::string(s.begin(), s.end());
		}

		//=============================================================================
		// ソースの目印
		//=============================================================================


		// ===== フォルダの中のソースを足す =====
		void AddSources(const fs::path& dir, std::vector<std::string>& lines) {
			std::error_code ec;
			for (auto it = fs::recursive_directory_iterator(dir, ec);
				!ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
				if (it->is_directory(ec)) {
					const std::wstring name = it->path().filename().wstring();
					if (name == L"bin" || name == L"obj" || name == L".vs") { it.disable_recursion_pending(); }
					continue;
				}
				const std::wstring ext = it->path().extension().wstring();
				if (ext != L".cpp" && ext != L".h" && ext != L".vcxproj" && ext != L".props") { continue; }
				std::error_code timeError;
				const auto time = it->last_write_time(timeError).time_since_epoch().count();
				lines.push_back(ToUtf8(it->path()) + " " + std::to_string(time));
			}
		}

		/// <summary>
		/// ビルドに入るファイルの名前と時刻を全部並べた文字列。前と違えば作り直す。
		/// いちばん新しい時刻だけを見ると、ファイルを消した・古い版に戻したのを見落とすため、全部を比べる
		/// </summary>
		std::string SourceSignature() {
			std::vector<std::string> lines;
			AddSources(g_state.sourceDir, lines);
			AddSources(GetEngineRoot() / L"Scripting" / L"Cpp", lines);
			// 表の形と計算は DLL にも入るので、変わったら作り直す
			for (const fs::path& file : { GetEngineRoot() / L"Scripting" / L"ScriptInterop.h", GetEngineRoot() / L"Math" / L"MyMath.h", GetEngineRoot() / L"Math" / L"MyMath.cpp" }) {
				std::error_code ec;
				lines.push_back(ToUtf8(file) + " " + std::to_string(fs::last_write_time(file, ec).time_since_epoch().count()));
			}
			std::sort(lines.begin(), lines.end());
			std::string text;
			for (const std::string& line : lines) { text += line + "\n"; }
			return text;
		}

		fs::path SignatureFile() { return g_state.outputDir / L"sources.txt"; }

		/// <summary>MSBuild が書く所。通った物だけを outputDir へ写す（リンクに失敗すると、リンカは前の DLL を消してしまうため）</summary>
		fs::path BuildDir() { return g_state.outputDir / L"build"; }

		// ===== ファイルの中身を全部読む =====
		std::string ReadText(const fs::path& path) {
			std::ifstream file(path, std::ios::binary);
			return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
		}

		//=============================================================================
		// ビルド
		//=============================================================================


		// ===== 窓を出さずに起動する =====
		/// <summary>output があれば、標準出力をそのファイルへ書く。起動できなければ nullptr</summary>
		HANDLE StartProcess(std::wstring command, const fs::path& output = {}) {
			STARTUPINFOW startup{ sizeof(STARTUPINFOW) };
			HANDLE file = INVALID_HANDLE_VALUE;
			if (!output.empty()) {
				SECURITY_ATTRIBUTES inherit{ sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE };
				file = CreateFileW(output.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
				if (file == INVALID_HANDLE_VALUE) { return nullptr; }
				startup.dwFlags = STARTF_USESTDHANDLES;
				startup.hStdOutput = file;
				startup.hStdError = file;
			}
			PROCESS_INFORMATION info{};
			const BOOL started = CreateProcessW(nullptr, command.data(), nullptr, nullptr, output.empty() ? FALSE : TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &info);
			if (file != INVALID_HANDLE_VALUE) { CloseHandle(file); }
			if (!started) { return nullptr; }
			CloseHandle(info.hThread);
			return info.hProcess;
		}

		// ===== MSBuild を探す =====
		/// <summary>C++ の道具が入った Visual Studio の MSBuild.exe。無ければ空。探すのは1プロセスに1回</summary>
		const fs::path& FindMSBuild() {
			static std::optional<fs::path> found;
			if (found) { return *found; }
			found.emplace();

			// vswhere は Visual Studio の場所を答える小さな道具。Visual Studio を入れると、いつもこの場所に入る
			std::array<wchar_t, MAX_PATH> programFiles{};
			if (GetEnvironmentVariableW(L"ProgramFiles(x86)", programFiles.data(), static_cast<DWORD>(programFiles.size())) == 0) { return *found; }
			const fs::path vswhere = fs::path(programFiles.data()) / L"Microsoft Visual Studio" / L"Installer" / L"vswhere.exe";
			std::error_code ec;
			if (!fs::exists(vswhere, ec)) { return *found; }

			const fs::path answer = g_state.outputDir / L"msbuild_path.txt";
			const HANDLE process = StartProcess(L"\"" + vswhere.wstring()
				+ L"\" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find MSBuild\\**\\Bin\\amd64\\MSBuild.exe -utf8", answer);
			if (!process) { return *found; }
			WaitForSingleObject(process, 30 * 1000);
			CloseHandle(process);
			std::string line = ReadText(answer);
			line.resize((std::min)(line.size(), line.find_first_of("\r\n")));
			if (!line.empty()) { found = fs::path(std::u8string(line.begin(), line.end())); }
			return *found;
		}

		// ===== ビルドを始める =====
		bool StartBuild() {
			std::error_code ec;
			fs::create_directories(BuildDir(), ec);
			g_state.building = SourceSignature();
			g_state.seen = g_state.building;

			const fs::path& msbuild = FindMSBuild();
			if (msbuild.empty()) {
				g_state.status = Status::Failed;
				g_state.lastError = "Visual Studio with the C++ tools was not found on this PC";
				return false;
			}
#if defined(_DEBUG)
			const std::wstring configuration = L"Debug";
#elif defined(NDEBUG)
			const std::wstring configuration = L"Release";
#else
			const std::wstring configuration = L"Development";
#endif
			// pdb の名前はビルドごとに変える（デバッガが前の pdb を掴んでいてもリンクできるように）
			g_state.pdbName = g_state.name + L"_" + std::to_wstring(GetTickCount64());
			// -nr:false: 終わった後に MSBuild を残さない。ログは UTF-8 のファイルへ（標準出力だと日本語の Windows で文字化けする）
			const std::wstring command = L"\"" + msbuild.wstring() + L"\" \"" + g_state.project.wstring() + L"\" -nologo -nr:false -noConsoleLogger"
				L" -p:Configuration=" + configuration + L" -p:Platform=x64"
				L" \"-p:EwanScriptOutDir=" + BuildDir().wstring() + L"\" -p:EwanScriptPdbName=" + g_state.pdbName
				+ L" \"-flp:LogFile=" + (g_state.outputDir / L"build.log").wstring() + L";Verbosity=minimal;Encoding=UTF-8\"";
			g_state.process = StartProcess(command);
			if (!g_state.process) {
				g_state.status = Status::Failed;
				g_state.lastError = "cannot start MSBuild";
				return false;
			}
			g_state.status = Status::Building;
			return true;
		}

		// ===== ログの最初のエラー =====
		/// <summary>エラーの行を全部エンジンのログに出し、最初の1つを返す</summary>
		std::string FirstErrorLine() {
			const fs::path log = g_state.outputDir / L"build.log";
			std::ifstream file(log);
			std::string line;
			std::vector<std::string> errors;
			while (std::getline(file, line)) {
				// "ファイル(行,桁): error C2065: ..." か "...: fatal error LNK1120: ..."。後ろの [プロジェクト] は要らない
				if (line.find(": error ") == std::string::npos && line.find(": fatal error ") == std::string::npos) { continue; }
				if (const size_t project = line.rfind(" ["); project != std::string::npos) { line.resize(project); }
				line.erase(0, line.find_first_not_of(" \t"));
				if (std::find(errors.begin(), errors.end(), line) != errors.end()) { continue; }
				errors.push_back(line);
				Log("[Script] " + line + "\n");
			}
			return errors.empty() ? "build failed (see " + ToUtf8(log) + ")" : errors.front();
		}

		// ===== ビルドの後片付け =====
		/// <summary>終わったビルドの結果を受け取る。通ったら true</summary>
		bool FinishBuild() {
			DWORD exitCode = 1;
			GetExitCodeProcess(g_state.process, &exitCode);
			CloseHandle(g_state.process);
			g_state.process = nullptr;

			std::error_code ec;
			if (exitCode != 0) {
				g_state.status = Status::Failed;
				g_state.lastError = FirstErrorLine();
				return false;
			}
			if (!fs::copy_file(BuildDir() / g_state.dll.filename(), g_state.dll, fs::copy_options::overwrite_existing, ec)) {
				g_state.status = Status::Failed;
				g_state.lastError = "built but cannot write " + ToUtf8(g_state.dll);
				return false;
			}
			std::ofstream(SignatureFile(), std::ios::binary) << g_state.building;
			// 前の pdb を片付ける（デバッガが掴んでいる物は消えずに残る。次に片付く）
			for (const auto& entry : fs::directory_iterator(BuildDir(), ec)) {
				if (entry.path().extension() == L".pdb" && entry.path().stem() != g_state.pdbName) {
					std::error_code removeError;
					fs::remove(entry.path(), removeError);
				}
			}
			g_state.status = Status::Watching;
			g_state.lastError.clear();
			return true;
		}
	}

	//=============================================================================
	// ゲームを開く・閉じる
	//=============================================================================


	// ===== 開く（要ればビルドして待つ） =====
	bool Open(const fs::path& sourceDir, const std::wstring& name, const fs::path& outputDir) {
		Close();
		g_state.name = name;
		g_state.sourceDir = sourceDir;
		g_state.outputDir = outputDir;
		g_state.dll = outputDir / (name + L".dll");
		std::error_code ec;
		const bool haveOld = fs::exists(g_state.dll, ec);
		const fs::path project = sourceDir / (name + L".vcxproj");
		if (!fs::exists(project, ec)) { return haveOld; }
		g_state.project = project;

		// --- 作ってある DLL が今のソースの物なら、そのまま ---
		g_state.seen = SourceSignature();
		if (haveOld && ReadText(SignatureFile()) == g_state.seen) {
			g_state.status = Status::Watching;
			return true;
		}

		// --- ビルドして終わるのを待つ ---
		Log("[Script] building the C++ scripts (" + ToUtf8(project.filename()) + ")...\n");
		if (StartBuild()) {
			if (WaitForSingleObject(g_state.process, kOpenBuildTimeoutMs) != WAIT_OBJECT_0) { TerminateProcess(g_state.process, 1); }
			if (FinishBuild()) { return true; }
		}
		// 書き間違いなど。前に作った DLL があれば、それで動かし続ける（ゲームが丸ごと止まらないように）
		ReportProblem("[Script] the C++ scripts did not build: " + g_state.lastError + (haveOld ? " (running the scripts built before)" : "") + "\n");
		return haveOld;
	}

	// ===== 閉じる =====
	void Close() {
		Unload();
		// 走っているビルドは終わるのを待たずに手放す（結果は使わない）
		if (g_state.process) { CloseHandle(g_state.process); }
		g_state = State{};
	}

	// ===== 読める DLL があるか =====
	bool HasDll() {
		std::error_code ec;
		return !g_state.dll.empty() && fs::exists(g_state.dll, ec);
	}

	//=============================================================================
	// 見張りとビルド
	//=============================================================================


	// ===== 見張り（更新の頭） =====
	bool Update() {
#ifdef NDEBUG
		return false; // 製品では見張らない
#else
		if (g_state.project.empty()) { return false; }

		// --- 書き換えを見つける（毎フレームは重いので間引く） ---
		if (--g_state.framesUntilCheck <= 0) {
			g_state.framesUntilCheck = kCheckIntervalFrames;
			std::string now = SourceSignature();
			if (now != g_state.seen) {
				g_state.seen = std::move(now);
				g_state.settleFrames = kSettleFrames;
			}
		}
		// ビルド中に変わったときは、終わってから始める
		if (g_state.settleFrames > 0) { --g_state.settleFrames; }
		if (g_state.settleFrames == 0 && !g_state.process) {
			g_state.settleFrames = -1;
			RequestBuild();
		}

		// --- 裏のビルドの終わりを覗く（待たない） ---
		if (!g_state.process || WaitForSingleObject(g_state.process, 0) != WAIT_OBJECT_0) { return false; }
		return FinishBuild();
#endif
	}

	// ===== 裏でビルドを始める =====
	void RequestBuild() {
		if (g_state.project.empty() || g_state.process) { return; }
		if (StartBuild()) {
			Log("[Script] C++ scripts changed, building...\n");
		} else {
			ReportProblem("[Script] " + g_state.lastError + "\n");
		}
	}

	Status GetStatus() { return g_state.status; }
	const std::string& LastError() { return g_state.lastError; }

	//=============================================================================
	// 読む・捨てる
	//=============================================================================


	// ===== DLL の写しを読む =====
	bool Load(const NativeApi& native, ManagedApi& api) {
		Unload();
		// 元の DLL を読むと、読んでいる間はファイルを上書きできず、次のビルドが失敗する。写しを読む。
		// 名前にプロセスの番号を入れるのは、同じゲームを2つ開いたときにぶつからないように
		const fs::path folder = g_state.outputDir / L"loaded";
		std::error_code ec;
		fs::create_directories(folder, ec);
		for (const auto& entry : fs::directory_iterator(folder, ec)) {
			std::error_code removeError; // 使っている写しは消えずに残る
			fs::remove(entry.path(), removeError);
		}
		const fs::path copy = folder / (g_state.name + L"_" + std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(++g_loadCount) + L".dll");
		if (!fs::copy_file(g_state.dll, copy, fs::copy_options::overwrite_existing, ec)) {
			ReportProblem("[Script] cannot copy " + ToUtf8(g_state.dll) + "\n");
			return false;
		}
		g_module = LoadLibraryW(copy.c_str());
		if (!g_module) {
			ReportProblem("[Script] cannot load " + ToUtf8(copy) + " (error " + std::to_string(GetLastError()) + ")\n");
			return false;
		}
		using InitializeFn = int32_t(*)(const NativeApi*, int32_t, ManagedApi*, int32_t);
		const auto initialize = reinterpret_cast<InitializeFn>(GetProcAddress(g_module, "EwanScriptInitialize"));
		if (!initialize || initialize(&native, static_cast<int32_t>(sizeof(NativeApi)), &api, static_cast<int32_t>(sizeof(ManagedApi))) != 0) {
			ReportProblem("[Script] " + ToUtf8(g_state.dll) + " was built for another version of the engine\n");
			api = ManagedApi{};
			Unload();
			return false;
		}
		return true;
	}

	// ===== DLL を捨てる =====
	void Unload() {
		if (!g_module) { return; }
		FreeLibrary(g_module);
		g_module = nullptr;
	}
}
```

**読みどころ**
- MSBuild には `build/` へ書かせ、通った DLL だけを `outputDir` へ写す。リンクに失敗すると、リンカが前の DLL を消すため。
- `Load` は、さらに写しを作ってから読む。元を読むと、次のビルドで上書きできない。
- `SourceSignature` は、名前と時刻を全部並べた文字列。いちばん新しい時刻だけだと、ファイルを消したのを見落とす。

---

## 4. `Scripting/ScriptHost.cpp` を直す
上から順に A〜Q。**「今」に書いた行は、直す前のファイルにそれぞれ1か所だけある**ので、検索で見つかる。`ScriptHost.h` は関数の形が変わらないので触らない。

#### A. include を足す

今:
```cpp
#include "ScriptInterop.h"
```
後:
```cpp
#include "CppScripts.h"
#include "ScriptInterop.h"
```

#### B. スクリプトの組を2つにする
`g_managed` が1つだったのを、C# と C++ の2つの組にする。同じ形の表なので、部品のクラスは1つのまま使い回せる。

今:
```cpp
		ManagedApi g_managed{};
```
後:
```cpp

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
```

#### C. 番号を集める関数に、どちらの組かを渡す（宣言）

今:
```cpp
		/// <summary>C# の部品の番号を書く（中身は ManagedComponent の下に）</summary>
		int32_t CollectBehaviours(Entity& entity, int32_t* out, int32_t max);
```
後:
```cpp
		/// <summary>module の部品の番号を書く（中身は ManagedComponent の下に）</summary>
		int32_t CollectBehaviours(const ScriptModule& module, Entity& entity, int32_t* out, int32_t max);
```

#### D. 表の `GetBehaviours`

今:
```cpp
CollectBehaviours(*entity, out, max)
```
後:
```cpp
CollectBehaviours(g_csharp, *entity, out, max)
```

#### E. C++ に渡す表を作る（`.NET の起動` の大見出しの前に足す）
部品の番号は組ごとに 1 から付く。C++ に C# の番号を渡すと別の物を引いてしまうので、`GetBehaviours` だけ差し替える。

今:
```cpp
		//=============================================================================
		// .NET の起動
```
後:
```cpp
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
```

#### F. .NET に渡す表の名前

今:
```cpp
hostInitialize(&kNativeApi, &g_managed)
```
後:
```cpp
hostInitialize(&kNativeApi, &g_csharp.api)
```

#### G. C# のシステム（`ManagedSystem`）
システムは C# だけなので、名前を替えるだけ。

今:
```cpp
				if (handle_ != 0 && g_managed.DestroySystem) { g_managed.DestroySystem(handle_); }
			}
			void Update(World& world) override { g_managed.UpdateSystem(handle_, &world); }
			void Draw(World& world) override { g_managed.DrawSystem(handle_, &world); }
```
後:
```cpp
				if (handle_ != 0 && g_csharp.api.DestroySystem) { g_csharp.api.DestroySystem(handle_); }
			}
			void Update(World& world) override { g_csharp.api.UpdateSystem(handle_, &world); }
			void Draw(World& world) override { g_csharp.api.DrawSystem(handle_, &world); }
```

#### H. 部品のクラスと、番号を集める関数
`ManagedComponent` に「どの組の、何代目か」を持たせる。`IsLive()` が false なら、もう無い DLL を呼ばない。

**ここから**
```cpp
		// C# の部品（Behaviour）を C++ の IComponent に見せる
```
**この行の手前まで**
```cpp
		/// <summary>
		/// 付いている Behaviour の Update を
```
を消して、代わりに:
```cpp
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
```

#### I. 見張りの目印の型

今:
```cpp
			std::filesystem::file_time_type lastSeen{};
```
後:
```cpp
			std::pair<std::filesystem::file_time_type, int> lastSeen{};
```

#### J. 回数は合計にする（`HotReload` から消す）
下の L で、合計の `g_reloadCount` を足す。

今:
```cpp
			int reloadCount = 0;
```
→ この行を消す。

#### K. C# の見張りで、フォルダの時刻を見ない
フォルダの時刻は、同じフォルダの `.cpp` を保存しても変わる。そのままだと C++ を保存するたびに C# まで作り直す。代わりに数を見て、消したことに気づく。

**ここから**
```cpp
		/// <summary>.cs と .csproj のうち一番新しい書き換え時刻（bin / obj は見ない）</summary>
```
**この行の手前まで**
```cpp
		// ===== 裏でビルドを始める（入れ替え用） =====
```
を消して、代わりに:
```cpp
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
```

#### L. 宣言を差し替える

今:
```cpp
		bool LoadFromPath(const std::filesystem::path& dll);
```
後:
```cpp
		/// <summary>今読む C# の dll（空なら C# のスクリプトは無い）</summary>
		std::filesystem::path g_csharpDll;
		int g_reloadCount = 0; // 入れ替えた回数（C# と C++ の合計）

		bool LoadModules();
```

#### M. 開くときのビルドの判定（`BuildGameScripts`）

今:
```cpp
				if (built >= NewestSourceTime(project.parent_path()) && built >= engineApi) { return true; }
```
後:
```cpp
				// 消した .cs にも気づくように、ここではフォルダの時刻も見る（.cpp を足しても作り直すが、開くときの1回だけ）
				const auto folder = std::filesystem::last_write_time(project.parent_path(), ec);
				if (built >= SourceState(project.parent_path()).first && built >= folder && built >= engineApi) { return true; }
```

#### N. 読む・入れ替える（`LoadGame` と `Update` を丸ごと）
C# の見張りは `UpdateCSharp` に分けて「できたら true」だけを返す。入れ替えは `Update` の1か所で、C++ と C# をまとめてやる。

**ここから**
```cpp
	// ===== ゲームの C# を読む =====
```
**この行の手前まで**
```cpp
	// ===== C# の部品の名前 =====
```
を消して、代わりに:
```cpp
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
```

#### O. Scripts パネル

**ここから**
```cpp
		if (!g_hot.enabled) {
			ImGui::TextDisabled(
```
**この行の手前まで**
```cpp
		for (const std::string& name : g_componentNames) { ImGui::BulletText
```
を消して、代わりに:
```cpp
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
```

#### P. 登録表に載せる・外す
`UnloadScripts` の順番が要（壊してから DLL を捨てる）。`LoadModules` は C++ を先に載せるので、同じ名前なら C++ が勝つ。

**ここから**
```cpp
		// ===== C# の名前を外して dll を捨てる =====
```
**この行の手前まで**
```cpp
	// ===== ゲームの C# を捨てる =====
```
を消して、代わりに:
```cpp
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
```

#### Q. ゲームを閉じるとき（`UnloadGame`）

今:
```cpp
		UnloadScripts();
		// ゲームを終えるので
```
後:
```cpp
		UnloadScripts();
		CppScripts::Close();
		g_csharpDll.clear();
		// ゲームを終えるので
```


---

## 5. 残りの直し

### ⑩ `Scripting/ScriptFiles.cpp`（`SourceFiles`）
Inspector の「開く」が C++ のファイルも見つけられるようにする。

今:
```cpp
				if (it->path().extension() == L".cs") { files.push_back(it->path()); }
```
後:
```cpp
				const std::wstring ext = it->path().extension().wstring();
				if (ext == L".cs" || ext == L".cpp" || ext == L".h") { files.push_back(it->path()); }
```

### ⑪ `EwanEngine.vcxproj` と `.filters`（済み。2026-12-26）
足すのは `CppScripts` だけ（`Cpp/` の3つは足さない）。

`EwanEngine.vcxproj`（それぞれ `ScriptHost` の行の前）:
```xml
    <ClCompile Include="Scripting\CppScripts.cpp" />
```
```xml
    <ClInclude Include="Scripting\CppScripts.h" />
```
`EwanEngine.vcxproj.filters`:
```xml
    <ClCompile Include="Scripting\CppScripts.cpp">
      <Filter>Scripting</Filter>
    </ClCompile>
```
```xml
    <ClInclude Include="Scripting\CppScripts.h">
      <Filter>Scripting</Filter>
    </ClInclude>
```

---

## 確かめ方

### ビルドと自動テスト
```powershell
& "C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe" project\DirectXGameCG.slnx /t:EwanEditor /p:Configuration=Debug /p:Platform=x64 /m /v:minimal
```
`Games/Sandbox` で:
```powershell
..\..\generated\outputs\EwanEditor\Debug\EwanEditor.exe -game Sandbox -test resources/tests/shooter_sea.json
```
終了コード 0 で、ログに次の2行があれば、`FollowX` は C++ で動いている。
```
[Script] loaded 1 C++ component(s)
[Script] loaded 49 C# component(s)
```
そのあと `-test resources/tests`（全部）と、起動テスト `-smoke -frames 120 -screenshot logs/smoke.png`。

**`shooter_damage_text` は、この変更の前から落ちる**（step 11。`HpGauge` の x が 1263.6 のはずが 1240.8）。直す前のコードでも同じ値で落ちるのを確かめた。

### 手で見る物（エディタで `AL4_2_battle` を開いて再生）
| すること | 見る物 |
|---|---|
| `FollowX.h` に `EW_FIELD(float, test, 1.5f);` を足して保存 | 2〜3 秒で `Sea` の Inspector に `test` の欄が増える |
| `FollowX.cpp` にわざと書き間違いを入れて保存 | Scripts パネルに赤字でエラー。海は付いてき続ける |
| 直して保存 | 赤字が消え、入れ替えた回数が増える |
| `Update` の頭に `int* p = nullptr; *p = 1;` を入れて保存 | ログに `FollowX on "Sea" was stopped`。エディタは落ちない |

最後のは、Visual Studio をつないでいると、受ける前にその行で一度止まる（「続行」で進む）。

---

## 6. 文書を直す

### `CLAUDE.md`（直下）
「目標」の2行を替える。
```markdown
- エンジンは **ECS**。ゲームの中身は **シーンの JSON とスクリプト** で作る。スクリプトは C# から C++ へ移している途中（`docs/design/scripting_cpp.md`）。
- **ゲーム固有の振る舞いは `Games/<名前>/scripts/` の C++ に書く。エンジンの C++ には書かない。**
```
「いつ何を読むか」の表に1行:
```markdown
| C++ のスクリプトの仕組み・API を触る前 | `docs/design/scripting_cpp.md` → `Scripting/CLAUDE.md` |
```
「設計文書」の表に1行（`scripting.md` の次）:
```markdown
| `docs/design/scripting_cpp.md` | C++ スクリプト（ゲームごとの DLL・境目は同じ表2枚・`EW_FIELD`・入れ替えの順番・間違いで止まるのはその部品だけ・C# から移す順番） |
```

### `project/EwanEngine/Scripting/CLAUDE.md`
「C++ と C# の境目は関数の表2枚だけ」の項目の後に足す。
```markdown
- **C++ のスクリプト（`docs/design/scripting_cpp.md`）も同じ表2枚を使う。** 表に足すときは、`ScriptInterop.h`・`Managed/Interop.cs` に加えて `Cpp/EwanScript.h` と `Cpp/ScriptModule.cpp` の API も足す。
- `Cpp/` の中は**ゲームの DLL に入る側**。`EwanEngine.vcxproj` に足さない。エンジンのクラスを include しない（使ってよいのは `ScriptInterop.h`・`MyMath`・nlohmann/json）。
- DLL を捨てる前に、必ずスクリプトを全部壊す（`UnloadScripts` の順番）。
- C# と C++ の間では `GetComponent` できない（番号が組ごとに別）。同じ名前の部品は C++ が勝つ。
```

### `docs/history.md`
```markdown
- 2026-12-25: スクリプトを C# から C++ へ替えることにした（ユーザーと決めた。`docs/design/scripting_cpp.md`）。ゲームごとの DLL を動かしたまま入れ替える・境目は今の関数の表2枚のまま・`EW_SCRIPT` / `EW_FIELD` / `EW_REGISTER_SCRIPT`・見つからなければ空の Entity。まず C# と並べて読めるようにし、`FollowX` を移した（手順書 `docs/impl/cpp_script_1_dll.md`）。
```

手引き（`docs/guide/`）は、残りの API と「新しいスクリプト」がそろう②で直す。

---

## 写しで確かめたこと（2026-12-25）
リポジトリの写し（`5c62f9a`）に、この手順のコードを入れて確かめた。
- Debug / Development / Release のビルドが通る。スクリプトの vcxproj は Visual Studio（`devenv /Build`）でもビルドできる。
- `-test resources/tests` の 67 本は、Debug と Development のどちらでも、元から落ちる `shooter_damage_text` のほか全部通る。`resources/tests/editor` と起動テストは Debug で通る。
- Release は `AL4_2_battle` の起動テストが通る（Release に台本を流す仕組みは無い）。
- 試しのスクリプトで: null を触る・`vector::at` の範囲外は、その部品だけが止まって報告される。空の `Entity` は何も起きない。インターフェースを先に継いだクラスでも値が正しく保存される。`private` に書いた `OnHitStay` も呼ばれる。
- 保存から入れ替えまで約 2.3 秒。コンパイルエラーとリンクエラーでは前のコードのまま動き続け、日本語のエラーが出る。
- 確かめていない: 手触り・Visual Studio をつないだままの入れ替え・CI（WARP）。
