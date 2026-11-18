#pragma once
#include <array>
#include <cstdint>

/// C++ と C# の境目。**ここの並びと型は Managed/Interop.cs と1対1です。片方だけ変えると壊れます。**
/// 境目を渡るのは int / float / uint64_t / ポインタだけ。クラスはどちらの側も相手に見せません。
/// 文字列は、C++ → C# は UTF-8（終端 0）、ファイルのパスだけ UTF-16（wchar_t）。

namespace EwanEngine::ScriptInterop {

	//=============================================================================
	// 境目を渡る値
	//=============================================================================


	struct TransformData {
		float px, py, pz;
		/// <summary>回転はクォータニオン（x, y, z, w）。オイラー角は C# 側の Rotations で変換する</summary>
		float qx, qy, qz, qw;
		float sx, sy, sz;
	};

	struct ActionData {
		int32_t down, pressed, released, doubleTap, singleTap;
		float axisX, axisY, tapX, tapY;
	};

	/// <summary>当たり1つ（ColliderHit）。phase は 0 = Enter / 1 = Stay / 2 = Exit。normal は自分を相手から離す向き</summary>
	struct HitData {
		uint64_t other;
		int32_t phase;
		float nx, ny, nz;
		float px, py, pz;
		float depth;
	};

	/// <summary>ボタンを押した控え1つ（UIEvents）。action は UTF-8 で、終わりに 0。長い名前は切る</summary>
	struct UIActionData {
		uint64_t source;
		std::array<char, 64> action; // C# 側は 64 バイトの固定の並び（大きさと並びは char[64] と同じ）
	};

	/// <summary>ゲームの時間（GameClock）。秒は float（境目を渡るのは int / float だけ）</summary>
	struct TimeData {
		float deltaTime, unscaledDeltaTime, frameDelta, timeScale;
		float time, unscaledTime;
		int32_t hitStopped;
	};

	/// <summary>光線の当たり1つ（PhysicsQuery::RayHit）</summary>
	struct RayHitData {
		uint64_t entity;
		float px, py, pz;
		float nx, ny, nz;
		float distance;
	};

	/// <summary>CharacterBody の今の状態</summary>
	struct CharacterData {
		float vx, vy, vz;
		float nx, ny, nz;
		int32_t grounded;
	};

	//=============================================================================
	// C# から呼ぶ C++ の関数の表
	//=============================================================================


	/// <summary>C# から呼ばれる C++ の関数の表。`world` は World* を void* にしたもの</summary>
	struct NativeApi {
		// --- ログ・エンティティ・部品・当たり・出す消す・時間 ---
		void (*Log)(const char* utf8);
		int32_t (*EntityCount)(void* world);
		uint64_t (*EntityAt)(void* world, int32_t index);
		int32_t (*HasComponent)(void* world, uint64_t id, const char* component);
		/// <summary>名前を書き、必要な長さ（終端なし）を返す</summary>
		int32_t (*GetName)(void* world, uint64_t id, char* buffer, int32_t size);
		int32_t (*GetTransform)(void* world, uint64_t id, TransformData* out);
		int32_t (*SetTransform)(void* world, uint64_t id, const TransformData* in);
		int32_t (*GetAction)(void* world, uint64_t id, const char* action, ActionData* out);
		/// <summary>JSON を書き、必要な長さ（終端なし）を返す。部品が無ければ -1。buffer が null なら長さだけ</summary>
		int32_t (*GetComponentJson)(void* world, uint64_t id, const char* component, char* buffer, int32_t size);
		/// <summary>書いたキーだけ変える（merge patch）。部品が無い・JSON が壊れていれば 0</summary>
		int32_t (*SetComponentJson)(void* world, uint64_t id, const char* component, const char* json);
		/// <summary>直してほしい問題として報告する（ログに出し、起動テストの数に入る）</summary>
		void (*ReportProblem)(const char* utf8);
		/// <summary>Collider の当たりを最大 `max` 個書き、全部の数を返す。Collider が無ければ -1。out が null なら数だけ</summary>
		int32_t (*GetHits)(void* world, uint64_t id, HitData* out, int32_t max);
		/// <summary>プレハブを出して親の番号を返す（失敗は 0）。`at` が null でなければ位置と回転を使う（大きさは使わない）</summary>
		uint64_t (*Instantiate)(void* world, const char* prefab, const TransformData* at);
		/// <summary>子とプレハブの部品ごと消す予約。無ければ 0</summary>
		int32_t (*Destroy)(void* world, uint64_t id);
		/// <summary>ゲームの時間を書く。world が無ければ 0</summary>
		int32_t (*GetTime)(void* world, TimeData* out);
		/// <summary>時間の速さ（1 = 等速。負は 0）</summary>
		void (*SetTimeScale)(void* world, float scale);
		/// <summary>実際のフレームで frames の間、ゲームの時間を止める</summary>
		void (*HitStop)(void* world, float frames);

		// --- シーンの切り替えと、シーンをまたいで残る値（SceneFlow・GameState） ---

		/// <summary>名前のシーンへ切り替える予約（fade が 0 以外なら暗転）。見つからない・切り替えの途中なら 0（理由は問題として報告）</summary>
		int32_t (*LoadScene)(const char* name, int32_t fade);
		/// <summary>今のシーンの名前を書き、必要な長さ（終端なし）を返す</summary>
		int32_t (*GetSceneName)(char* buffer, int32_t size);
		/// <summary>GameState の値を JSON で書き、必要な長さ（終端なし）を返す。無ければ -1。buffer が null なら長さだけ</summary>
		int32_t (*GetGameState)(const char* key, char* buffer, int32_t size);
		/// <summary>GameState に JSON の値を入れる（"null" なら消す）。壊れた JSON なら 0</summary>
		int32_t (*SetGameState)(const char* key, const char* json);
		void (*ClearGameState)();

		// --- エフェクト（EffectSystem） ---

		/// <summary>名前のエフェクトを今すぐ出す（終わったら消えるエンティティ）。at が null なら原点。見つからなければ 0（理由は問題として報告）</summary>
		uint64_t (*PlayEffect)(void* world, const char* name, const TransformData* at);
		/// <summary>エフェクトを新しく出すのをやめる（出ている粒は寿命まで）。EffectEmitter が無ければ 0</summary>
		int32_t (*StopEffect)(void* world, uint64_t id);

		// --- 音（GameAudio） ---

		/// <summary>名前の音を鳴らす。position（3つの float）が null なら場所なし。見つからなければ 0（理由は問題として報告）</summary>
		uint32_t (*PlayAudio)(const char* name, const float* position, float volume, float pitch);
		void (*StopAudio)(uint32_t handle);
		/// <summary>BGM を切り替える（前の曲からつなぐ）。見つからなければ 0</summary>
		int32_t (*PlayMusic)(const char* name, float fadeSeconds);
		void (*StopMusic)(float fadeSeconds);
		void (*SetAudioGroupVolume)(const char* group, float volume);
		float (*GetAudioGroupVolume)(const char* group);

		// --- 部品どうし・探す ---

		/// <summary>エンティティに付いた C# の部品の番号を最大 `max` 個書き、全部の数を返す。無いエンティティは -1。out が null なら数だけ</summary>
		int32_t (*GetBehaviours)(void* world, uint64_t id, int32_t* out, int32_t max);
		/// <summary>名前で最初に見つかったエンティティ（無ければ 0）</summary>
		uint64_t (*FindEntityByName)(void* world, const char* name);
		/// <summary>子・孫を近い順に探す（無ければ 0）。プレハブで付け直された名前（"Hitbox#2"）は "Hitbox" でも見つかる</summary>
		uint64_t (*FindChild)(void* world, uint64_t id, const char* name);
		/// <summary>親の番号（無ければ 0）</summary>
		uint64_t (*GetParent)(void* world, uint64_t id);

		// --- 問い合わせ（PhysicsQuery） ---
		// layers は "," で区切った層の名前。null か空で全部

		/// <summary>origin と direction は3つの float。ignore は除く物（0 で除かない）。当たれば 1</summary>
		int32_t (*Raycast)(void* world, const float* origin, const float* direction, float maxDistance, const char* layers, uint64_t ignore, RayHitData* out);
		/// <summary>球に重なる物を最大 `max` 個書き、全部の数を返す。out が null なら数だけ</summary>
		int32_t (*OverlapSphere)(void* world, const float* center, float radius, const char* layers, uint64_t ignore, uint64_t* out, int32_t max);

		// --- AI の入力元 ---

		/// <summary>InputCommand の操作に生の値を書く（人の入力元と同じ所）。次の InputCommand の判定に効く。無い名前なら 0（1回だけ問題として報告）</summary>
		int32_t (*SetActionSource)(void* world, uint64_t id, const char* action, int32_t down, float axisX, float axisY);

		// --- CharacterBody ---

		/// <summary>CharacterBody が無ければ 0</summary>
		int32_t (*GetCharacter)(void* world, uint64_t id, CharacterData* out);
		/// <summary>残り続ける勢いを決める（m/秒）</summary>
		int32_t (*SetCharacterVelocity)(void* world, uint64_t id, float x, float y, float z);
		/// <summary>この更新だけの移動を足す（m/秒）</summary>
		int32_t (*MoveCharacter)(void* world, uint64_t id, float x, float y, float z);

		// --- UI ---

		/// <summary>このエンティティに届いたボタンの控え（押した物と、その親・祖先に届く）を最大 max 個書き、全部の数を返す。out が null なら数だけ</summary>
		int32_t (*GetUIActions)(void* world, uint64_t id, UIActionData* out, int32_t max);
		/// <summary>UI への頼み。command: 0 動きを流す（flag 1 で頭から）・1 動きをやめる・2 ShowUI・3 HideUI・4 FocusUI（パッド・キーで選ぶ）・5 選ぶのをやめる。name は 0 と 1 だけ使う。できなければ 0</summary>
		int32_t (*UICommand)(void* world, uint64_t id, int32_t command, const char* name, int32_t flag);

		// --- ポストエフェクトの上乗せ（World::PostEffectKicks） ---

		/// <summary>effect の強さを strength 足し、ゲームの時間で seconds 秒かけて消す。color（3つの float・sRGB）は flash だけ。知らない名前なら 0（問題として報告）</summary>
		int32_t (*PostKick)(void* world, const char* effect, float strength, float seconds, const float* color);
		void (*ClearPostKicks)(void* world);

		// --- カメラ（docs/design/camera.md） ---

		/// <summary>使っているカメラを揺らす（strength 0〜1 の目安。足して 1 で止める。本当の時間で seconds 秒かけて消える）</summary>
		void (*CameraShake)(float strength, float seconds);
		/// <summary>使っているカメラの見せる姿勢（前の更新の値）を out[0..2] 場所・out[3..5] 前・out[6] 視野角（度）に書く。カメラが無ければ 0</summary>
		int32_t (*GetCamera)(void* world, float* out);

		// --- ゲームの流れ（GameFlow。docs/design/game_flow.md） ---

		/// <summary>今のシーンの名前の出口を通って移る予約（行き先と暗転は resources/game_flow.json）。無ければ 0（理由は問題として報告）</summary>
		int32_t (*ExitScene)(const char* exit);
	};

	//=============================================================================
	// C++ から呼ぶ C# の関数の表
	//=============================================================================


	/// <summary>C++ から呼ぶ C# の関数の表。C# の Host.Initialize が埋める</summary>
	struct ManagedApi {
		// --- ゲームの C# とシステム（ScriptSystem） ---
		int32_t (*LoadGame)(const wchar_t* dllPath);
		void (*UnloadGame)();
		int32_t (*GetSystemCount)();
		int32_t (*GetSystemName)(int32_t index, char* buffer, int32_t size);
		int32_t (*CreateSystem)(const char* name);
		void (*DestroySystem)(int32_t handle);
		void (*UpdateSystem)(int32_t handle, void* world);
		void (*DrawSystem)(int32_t handle, void* world);

		// --- C# の部品（Behaviour） ---
		int32_t (*GetComponentTypeCount)();
		int32_t (*GetComponentTypeName)(int32_t index, char* buffer, int32_t size);
		/// <summary>キー → 型名の JSON（インスペクタ用）。必要な長さを返す</summary>
		int32_t (*GetComponentSchema)(int32_t index, char* buffer, int32_t size);
		int32_t (*CreateComponent)(const char* name);
		void (*DestroyComponent)(int32_t handle);
		/// <summary>JSON（UTF-8）を読ませる。失敗は 0</summary>
		int32_t (*LoadComponent)(int32_t handle, const char* json);
		/// <summary>JSON を書き、必要な長さを返す。buffer が null なら長さだけ。無い番号は -1</summary>
		int32_t (*SaveComponent)(int32_t handle, char* buffer, int32_t size);
		void (*UpdateBehaviour)(int32_t handle, void* world, uint64_t entity);
	};
}
