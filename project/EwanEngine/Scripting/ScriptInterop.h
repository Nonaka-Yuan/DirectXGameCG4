#pragma once
#include <cstdint>

/// C++ と C# の境目。**ここの並びと型は Managed/Interop.cs と1対1です。片方だけ変えると壊れます。**
/// 境目を渡るのは int / float / uint64_t / ポインタだけ。クラスはどちらの側も相手に見せません。
/// 文字列は、C++ → C# は UTF-8（終端 0）、ファイルのパスだけ UTF-16（wchar_t）。

namespace EwanEngine::ScriptInterop {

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

	/// <summary>ゲームの時間（GameClock）。秒は float（境目を渡るのは int / float だけ）</summary>
	struct TimeData {
		float deltaTime, unscaledDeltaTime, frameDelta, timeScale;
		float time, unscaledTime;
		int32_t hitStopped;
	};

	/// <summary>C# から呼ばれる C++ の関数の表。`world` は World* を void* にしたもの</summary>
	struct NativeApi {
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

		// ---- シーンの切り替えと、シーンをまたいで残る値（SceneFlow・GameState） ----

		/// <summary>名前のシーンへ切り替える予約（fade が 0 以外なら暗転）。見つからない・切り替えの途中なら 0（理由は問題として報告）</summary>
		int32_t (*LoadScene)(const char* name, int32_t fade);
		/// <summary>今のシーンの名前を書き、必要な長さ（終端なし）を返す</summary>
		int32_t (*GetSceneName)(char* buffer, int32_t size);
		/// <summary>GameState の値を JSON で書き、必要な長さ（終端なし）を返す。無ければ -1。buffer が null なら長さだけ</summary>
		int32_t (*GetGameState)(const char* key, char* buffer, int32_t size);
		/// <summary>GameState に JSON の値を入れる（"null" なら消す）。壊れた JSON なら 0</summary>
		int32_t (*SetGameState)(const char* key, const char* json);
		void (*ClearGameState)();

		// ---- エフェクト（EffectSystem） ----

		/// <summary>名前のエフェクトを今すぐ出す（終わったら消えるエンティティ）。at が null なら原点。見つからなければ 0（理由は問題として報告）</summary>
		uint64_t (*PlayEffect)(void* world, const char* name, const TransformData* at);
		/// <summary>エフェクトを新しく出すのをやめる（出ている粒は寿命まで）。EffectEmitter が無ければ 0</summary>
		int32_t (*StopEffect)(void* world, uint64_t id);

		// ---- 音（GameAudio） ----

		/// <summary>名前の音を鳴らす。position（3つの float）が null なら場所なし。見つからなければ 0（理由は問題として報告）</summary>
		uint32_t (*PlayAudio)(const char* name, const float* position, float volume, float pitch);
		void (*StopAudio)(uint32_t handle);
		/// <summary>BGM を切り替える（前の曲からつなぐ）。見つからなければ 0</summary>
		int32_t (*PlayMusic)(const char* name, float fadeSeconds);
		void (*StopMusic)(float fadeSeconds);
		void (*SetAudioGroupVolume)(const char* group, float volume);
		float (*GetAudioGroupVolume)(const char* group);
	};

	/// <summary>C++ から呼ぶ C# の関数の表。C# の Host.Initialize が埋める</summary>
	struct ManagedApi {
		int32_t (*LoadGame)(const wchar_t* dllPath);
		void (*UnloadGame)();
		int32_t (*GetSystemCount)();
		int32_t (*GetSystemName)(int32_t index, char* buffer, int32_t size);
		int32_t (*CreateSystem)(const char* name);
		void (*DestroySystem)(int32_t handle);
		void (*UpdateSystem)(int32_t handle, void* world);
		void (*DrawSystem)(int32_t handle, void* world);

		// ---- C# の部品（Behaviour） ----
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
