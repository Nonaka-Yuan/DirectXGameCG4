#pragma once
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "externals/nlohmann/json.hpp"

namespace EwanEngine {

	/// <summary>
	/// 外からエンジンを操作する窓口（Debug / Development だけ）。名前付きパイプで1行1JSONの命令を受けて答えます。
	/// </summary>
	/// <remarks>
	/// <code>
	/// 送る: {"id":1,"cmd":"entity.get","args":{"name":"Box"}}
	/// 返る: {"id":1,"ok":true,"result":{...}}   /   {"id":1,"ok":false,"error":"..."}
	/// </code>
	/// - パイプを読むスレッドは**エンジンの状態に一切触らない**（行を切り出して列に積むだけ）
	/// - 命令を実行するのは**メインスレッドのフレームの頭（`Poll`）だけ**。ECS の「構造を変えるのは更新の頭」とぶつからない
	/// - 命令は名前の登録表。エンジンの分は EngineCommands.cpp、シーンの分は EcsScene が登録する
	/// - すぐ答えられない命令（何フレーム待つ・画面を取り込む）は、ハンドラが nullopt を返し、あとで `Complete` で答える
	/// 説明は docs/design/remote_console.md。
	/// </remarks>
	class RemoteConsole {
	public:
		using Json = nlohmann::json;
		/// <summary>結果を返す。nullopt なら「あとで Complete(requestId, ...) で答える」</summary>
		using Handler = std::function<std::optional<Json>(const Json& args, uint64_t requestId)>;

		// --- 始める・止める ---
		/// <summary>パイプ \\.\pipe\&lt;name&gt; で受け始める。Release では何もしない</summary>
		static void Start(const std::wstring& pipeName);
		static void Stop();
		static bool IsRunning();

		// --- 命令の実行と登録 ---
		/// <summary>フレームの頭で呼ぶ。届いた命令を実行して答える（1フレームに最大 8 件）</summary>
		static void Poll();

		static void Register(const std::string& name, const std::string& description, Handler handler);
		static void Unregister(const std::string& name);

		// --- あとで答える ---
		/// <summary>あとで答える命令の答え</summary>
		static void Complete(uint64_t requestId, Json result);
		static void Fail(uint64_t requestId, const std::string& error);

		// --- パイプを通さずに呼ぶ ---
		/// <summary>パイプを通さずに呼んだ命令の答え</summary>
		struct LocalResult {
			bool ok = false;
			Json value;
			std::string error;
		};

		/// <summary>
		/// 登録表の命令を、パイプを通さずにその場で呼ぶ（台本のテスト用。パイプが開いていなくてよい）。番号を返す。
		/// </summary>
		/// <remarks>
		/// すぐ答える命令は、呼んだ直後に `TakeLocal` で答えが取れる。あとで答える命令（screenshot など）は、
		/// 答えが出るまで `TakeLocal` が nullopt を返す。**メインスレッドから、命令を実行してよい所（フレームの頭）で呼ぶこと。**
		/// Release では窓口が無いので、いつも「使えない」の失敗。
		/// </remarks>
		static uint64_t Invoke(const std::string& name, const Json& args);
		static std::optional<LocalResult> TakeLocal(uint64_t requestId);
	};
}
