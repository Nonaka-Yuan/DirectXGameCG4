#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "Math/MyMath.h"

namespace EwanEngine {

	/// <summary>
	/// ゲームの音（名前で鳴らす・場所・BGM・音量のグループ）。`Audio`（XAudio2）の上に乗る。`docs/design/audio.md`
	/// </summary>
	/// <remarks>
	/// - 音は `resources/sounds/**/名前.wav|mp3|m4a` のファイルの名前で呼ぶ。設定は隣の `名前.sound.json`（無ければ既定）。
	/// - **シーンではなくゲームが持つ。** BGM はシーンをまたいで鳴り続ける。再生を止めたら全部止める（`StopAll`）。
	/// - **音は聞こえるだけ。** ゲームのロジックは音の状態を読まない（同じ入力なら同じ結果を保つ）。
	/// - 音を出せない環境（CI）でも、鳴っている扱いの数と長さは同じように進む（テストが同じように通る）。`-test` と `-smoke` では音を消す。
	/// </remarks>
	namespace GameAudio {
		using Handle = uint32_t;

		struct PlayOptions {
			/// <summary>場所がある音（距離で小さくなり、左右に振れる）。音の設定の spatial が false なら無視</summary>
			bool hasPosition = false;
			MyMath::Vector3 position = { 0.0f, 0.0f, 0.0f };
			/// <summary>音の設定の値に掛ける</summary>
			float volume = 1.0f;
			float pitch = 1.0f;
			/// <summary>音の設定によらず繰り返す（AudioSource）</summary>
			bool forceLoop = false;
		};

		// --- 初期化・終了・更新 ---
		/// <summary>ゲームの始めに。game.json の音量を読む</summary>
		void Initialize();
		/// <summary>ゲームの終わりに。全部止めて、読んだ音を手放す</summary>
		void Shutdown();
		/// <summary>更新のたびに（シーンの後で）。場所・時間・フェードを音へ渡す</summary>
		void Update();
		/// <summary>Audio システムが更新のたびに渡す。止めている間（!simulating）は音も止める。渡されなければ止めない</summary>
		void SetWorldState(bool simulating, float timeScale, float frameDelta);

		// --- 鳴らす・止める ---
		/// <summary>鳴らす。見つからなければ 0（理由は問題として1回だけ報告）</summary>
		Handle Play(const std::string& name, const PlayOptions& options = {});
		/// <summary>止める。もう鳴り終わっていても何も起きない</summary>
		void Stop(Handle handle);
		/// <summary>繰り返している音なら止める（1回だけの音は最後まで鳴らす）。AudioSource のエンティティが消えたとき</summary>
		void StopIfLooping(Handle handle);
		/// <summary>場所を動かす（AudioSource がエンティティに付いて動く）</summary>
		void SetPosition(Handle handle, const MyMath::Vector3& position);
		bool IsPlaying(Handle handle);

		// --- BGM ---
		/// <summary>BGM を切り替える。前の曲から fadeSeconds 秒でつなぐ。同じ曲が鳴っていれば何もしない。見つからなければ false</summary>
		bool PlayMusic(const std::string& name, float fadeSeconds = 1.0f, float volume = 1.0f);
		void StopMusic(float fadeSeconds = 1.0f);

		// --- 音量のグループ ---
		/// <summary>グループの音量。"master" は全体</summary>
		void SetGroupVolume(const std::string& group, float volume);
		float GetGroupVolume(const std::string& group);

		// --- 全部止める・試聴・一覧 ---
		/// <summary>全部止める（BGM も）。エディタで再生を止めたとき</summary>
		void StopAll();

		/// <summary>試しに鳴らす（エディタ。止めている間も鳴る。前の試聴は止める）</summary>
		void Preview(const std::string& name);

		/// <summary>resources/sounds/ の音の名前（名前の順）</summary>
		std::vector<std::string> ListSounds();

		// --- 窓口・エディタ ---
		/// <summary>窓口の命令 audio.*（最初に1回）</summary>
		void RegisterRemoteCommands();
		/// <summary>エディタの Audio パネル（Debug だけ）</summary>
		void DrawImGui();
	}
}
