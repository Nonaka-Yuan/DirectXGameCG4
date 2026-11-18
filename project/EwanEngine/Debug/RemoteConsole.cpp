#include "RemoteConsole.h"

#include <array>
#include <atomic>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <thread>

#include <Windows.h>

#include "Base/Logger.h"

using nlohmann::json;

namespace EwanEngine {

#ifndef NDEBUG
	namespace {
		struct Request {
			uint64_t id = 0;     // 中で振る番号（あとで答えるときの鍵）
			json clientId;       // 相手が付けた id。答えにそのまま返す
			std::string cmd;
			json args;
		};

		struct Entry {
			std::string description;
			RemoteConsole::Handler handler;
		};

		std::mutex g_mutex;
		std::deque<Request> g_requests;
		std::deque<std::string> g_responses;
		/// <summary>あとで答える命令の、相手の id</summary>
		std::map<uint64_t, json> g_pending;
		std::map<std::string, Entry> g_commands;
		std::atomic<uint64_t> g_nextId{ 1 };
		/// <summary>パイプを通さずに呼んだ命令（Invoke）。答えはパイプへ返さずにここへ置く。メインスレッドだけが触る</summary>
		std::set<uint64_t> g_localPending;
		std::map<uint64_t, RemoteConsole::LocalResult> g_localResults;

		std::thread g_thread;
		HANDLE g_stopEvent = nullptr;
		HANDLE g_responseEvent = nullptr;
		std::wstring g_pipeName;
		std::atomic<bool> g_running{ false };

		//=============================================================================
		// パイプのスレッド（エンジンの状態には触らない）
		//=============================================================================


		// ===== 答えを返す列に積む =====
		void PushResponse(const json& clientId, bool ok, const json& payload) {
			json response = { { "id", clientId }, { "ok", ok } };
			response[ok ? "result" : "error"] = payload;
			{
				std::lock_guard lock(g_mutex);
				g_responses.push_back(response.dump(-1, ' ', false, json::error_handler_t::replace) + "\n");
			}
			SetEvent(g_responseEvent);
		}

		// ===== 届いた1行を命令の列に積む =====
		/// <summary>1行を命令にして列に積む（パイプのスレッド。エンジンには触らない）</summary>
		void Enqueue(const std::string& line) {
			const json message = json::parse(line, nullptr, false);
			Request request;
			request.id = g_nextId++;
			if (message.is_discarded() || !message.is_object()) {
				PushResponse(nullptr, false, "not a JSON object: " + line.substr(0, 200));
				return;
			}
			request.clientId = message.contains("id") ? message["id"] : json(nullptr);
			request.cmd = message.value("cmd", std::string());
			request.args = message.contains("args") ? message["args"] : json::object();
			std::lock_guard lock(g_mutex);
			g_requests.push_back(std::move(request));
		}

		// ===== 読み書きの終わりを待つ =====
		/// <summary>非同期の読み書きを、止める合図と一緒に待つ。止めるなら false</summary>
		bool WaitIo(HANDLE pipe, OVERLAPPED& ov, DWORD& transferred) {
			const std::array<HANDLE, 2> handles = { ov.hEvent, g_stopEvent };
			const DWORD r = WaitForMultipleObjects(static_cast<DWORD>(handles.size()), handles.data(), FALSE, INFINITE);
			if (r != WAIT_OBJECT_0) {
				CancelIoEx(pipe, &ov);
				return false;
			}
			return GetOverlappedResult(pipe, &ov, &transferred, FALSE) != FALSE;
		}

		// ===== つながった相手と話す =====
		/// <summary>つながった相手と話す。切れたら戻る</summary>
		void ServeClient(HANDLE pipe) {
			OVERLAPPED readOv{};
			readOv.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
			std::array<char, 4096> buffer; // 非同期の読み込み先（読み終わるまで同じ場所を使い続ける）
			std::string pending;
			bool reading = false;
			bool alive = true;

			while (alive && g_running) {
				// --- 読み始める ---
				if (!reading) {
					ResetEvent(readOv.hEvent);
					if (!ReadFile(pipe, buffer.data(), static_cast<DWORD>(buffer.size()), nullptr, &readOv) && GetLastError() != ERROR_IO_PENDING) {
						break;
					}
					reading = true;
				}
				// --- 届いた行を命令にする ---
				// 届いた行・返す答え・止める合図のどれかを待つ
				const std::array<HANDLE, 3> handles = { readOv.hEvent, g_responseEvent, g_stopEvent };
				const DWORD r = WaitForMultipleObjects(static_cast<DWORD>(handles.size()), handles.data(), FALSE, INFINITE);
				if (r == WAIT_OBJECT_0 + 2) { CancelIoEx(pipe, &readOv); break; }
				if (r == WAIT_OBJECT_0) {
					reading = false;
					DWORD got = 0;
					if (!GetOverlappedResult(pipe, &readOv, &got, FALSE) || got == 0) { break; }
					pending.append(buffer.data(), got);
					size_t newline;
					while ((newline = pending.find('\n')) != std::string::npos) {
						std::string line = pending.substr(0, newline);
						pending.erase(0, newline + 1);
						if (!line.empty() && line.back() == '\r') { line.pop_back(); }
						if (!line.empty()) { Enqueue(line); }
					}
				}
				// --- 答えを書く ---
				std::deque<std::string> out;
				{
					std::lock_guard lock(g_mutex);
					out.swap(g_responses);
				}
				for (const std::string& text : out) {
					OVERLAPPED writeOv{};
					writeOv.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
					DWORD written = 0;
					const BOOL ok = WriteFile(pipe, text.data(), static_cast<DWORD>(text.size()), nullptr, &writeOv);
					const bool done = ok || (GetLastError() == ERROR_IO_PENDING && WaitIo(pipe, writeOv, written));
					CloseHandle(writeOv.hEvent);
					if (!done) { alive = false; break; }
				}
			}
			if (reading) { CancelIoEx(pipe, &readOv); }
			CloseHandle(readOv.hEvent);
		}

		// ===== パイプを作って相手を待つ（スレッドの本体） =====
		void PipeThreadMain() {
			const std::wstring path = L"\\\\.\\pipe\\" + g_pipeName;
			while (g_running) {
				HANDLE pipe = CreateNamedPipeW(path.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
					PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, 1, 64 * 1024, 64 * 1024, 0, nullptr);
				if (pipe == INVALID_HANDLE_VALUE) {
					// 同じ名前のエンジンがもう動いている、など。少し待ってやり直す
					if (WaitForSingleObject(g_stopEvent, 1000) == WAIT_OBJECT_0) { return; }
					continue;
				}
				OVERLAPPED connectOv{};
				connectOv.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
				bool connected = ConnectNamedPipe(pipe, &connectOv) != FALSE;
				if (!connected) {
					const DWORD e = GetLastError();
					DWORD unused = 0;
					connected = (e == ERROR_PIPE_CONNECTED) || (e == ERROR_IO_PENDING && WaitIo(pipe, connectOv, unused));
				}
				CloseHandle(connectOv.hEvent);
				if (connected) { ServeClient(pipe); }
				DisconnectNamedPipe(pipe);
				CloseHandle(pipe);
			}
		}
	}

	//=============================================================================
	// 始める・止める
	//=============================================================================


	// ===== 受け始める =====
	void RemoteConsole::Start(const std::wstring& pipeName) {
		if (g_running) { return; }
		g_pipeName = pipeName;
		g_stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
		g_responseEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
		g_running = true;
		g_thread = std::thread(PipeThreadMain);
		Log("[Remote] listening on \\\\.\\pipe\\" + ConvertString(pipeName) + "\n");

		Register("help", "list commands", [](const json&, uint64_t) -> std::optional<json> {
			json list = json::object();
			for (const auto& [name, entry] : g_commands) { list[name] = entry.description; }
			return list;
		});
	}

	// ===== 止める =====
	void RemoteConsole::Stop() {
		if (!g_running) { return; }
		g_running = false;
		SetEvent(g_stopEvent);
		if (g_thread.joinable()) { g_thread.join(); }
		CloseHandle(g_stopEvent);
		CloseHandle(g_responseEvent);
		g_stopEvent = g_responseEvent = nullptr;
		std::lock_guard lock(g_mutex);
		g_requests.clear();
		g_responses.clear();
		g_pending.clear();
	}

	// ===== 受けているか =====
	bool RemoteConsole::IsRunning() { return g_running; }

	//=============================================================================
	// 命令を実行する（メインスレッドのフレームの頭）
	//=============================================================================


	// ===== 届いた命令を実行する =====
	void RemoteConsole::Poll() {
		if (!g_running) { return; }
		for (int i = 0; i < 8; ++i) {
			Request request;
			{
				std::lock_guard lock(g_mutex);
				if (g_requests.empty()) { return; }
				request = std::move(g_requests.front());
				g_requests.pop_front();
			}
			auto it = g_commands.find(request.cmd);
			if (it == g_commands.end()) {
				PushResponse(request.clientId, false, "unknown command '" + request.cmd + "' (try 'help')");
				continue;
			}
			// あとで答えるときに相手の id が要るので、先に預けておく
			{
				std::lock_guard lock(g_mutex);
				g_pending[request.id] = request.clientId;
			}
			try {
				std::optional<json> result = it->second.handler(request.args, request.id);
				if (result) { Complete(request.id, std::move(*result)); }
			} catch (const std::exception& e) {
				// 引数の形が違う（json の型の違い）など。エンジンは止めない
				Fail(request.id, std::string("exception: ") + e.what());
			}
		}
	}

	// ===== 命令を登録する =====
	void RemoteConsole::Register(const std::string& name, const std::string& description, Handler handler) {
		g_commands[name] = Entry{ description, std::move(handler) };
	}

	// ===== 命令を外す =====
	void RemoteConsole::Unregister(const std::string& name) {
		g_commands.erase(name);
	}

	// ===== パイプを通さずに命令を呼ぶ =====
	uint64_t RemoteConsole::Invoke(const std::string& name, const json& args) {
		const uint64_t id = g_nextId++;
		auto it = g_commands.find(name);
		if (it == g_commands.end()) {
			g_localResults[id] = { false, nullptr, "unknown command '" + name + "'" };
			return id;
		}
		g_localPending.insert(id);
		try {
			std::optional<json> result = it->second.handler(args, id);
			if (result) { Complete(id, std::move(*result)); }
		} catch (const std::exception& e) {
			Fail(id, std::string("exception: ") + e.what());
		}
		return id;
	}

	// ===== パイプを通さずに呼んだ命令の答えを取る =====
	std::optional<RemoteConsole::LocalResult> RemoteConsole::TakeLocal(uint64_t requestId) {
		auto it = g_localResults.find(requestId);
		if (it == g_localResults.end()) { return std::nullopt; }
		LocalResult result = std::move(it->second);
		g_localResults.erase(it);
		return result;
	}

	//=============================================================================
	// あとで答える
	//=============================================================================


	// ===== 成功を答える =====
	void RemoteConsole::Complete(uint64_t requestId, json result) {
		// パイプを通さずに呼んだものは、ここに置いて終わり
		if (g_localPending.erase(requestId) > 0) {
			g_localResults[requestId] = { true, std::move(result), {} };
			return;
		}
		json clientId;
		{
			std::lock_guard lock(g_mutex);
			auto it = g_pending.find(requestId);
			if (it == g_pending.end()) { return; }
			clientId = it->second;
			g_pending.erase(it);
		}
		PushResponse(clientId, true, result);
	}

	// ===== 失敗を答える =====
	void RemoteConsole::Fail(uint64_t requestId, const std::string& error) {
		if (g_localPending.erase(requestId) > 0) {
			g_localResults[requestId] = { false, nullptr, error };
			return;
		}
		json clientId;
		{
			std::lock_guard lock(g_mutex);
			auto it = g_pending.find(requestId);
			if (it == g_pending.end()) { return; }
			clientId = it->second;
			g_pending.erase(it);
		}
		PushResponse(clientId, false, error);
	}
#else
	//=============================================================================
	// 製品版（窓口を入れない。何もしない）
	//=============================================================================


	// ===== 受け始める（無し） =====
	void RemoteConsole::Start(const std::wstring&) {}

	// ===== 止める（無し） =====
	void RemoteConsole::Stop() {}

	// ===== 受けているか（いつも false） =====
	bool RemoteConsole::IsRunning() { return false; }

	// ===== 届いた命令を実行する（無し） =====
	void RemoteConsole::Poll() {}

	// ===== 命令を登録する（無し） =====
	void RemoteConsole::Register(const std::string&, const std::string&, Handler) {}

	// ===== 命令を外す（無し） =====
	void RemoteConsole::Unregister(const std::string&) {}

	// ===== 成功を答える（無し） =====
	void RemoteConsole::Complete(uint64_t, Json) {}

	// ===== 失敗を答える（無し） =====
	void RemoteConsole::Fail(uint64_t, const std::string&) {}

	// ===== パイプを通さずに命令を呼ぶ（番号だけ返す） =====
	uint64_t RemoteConsole::Invoke(const std::string&, const Json&) { return 1; }

	// ===== 呼んだ命令の答え（いつも「使えない」） =====
	std::optional<RemoteConsole::LocalResult> RemoteConsole::TakeLocal(uint64_t) {
		return LocalResult{ false, nullptr, "commands are not available in Release (run tests in Debug or Development)" };
	}
#endif
}
