#include "EngineCommands.h"

#include <array>
#include <filesystem>
#include <vector>

#include "Base/GraphicsDevice.h"
#include "Base/Logger.h"
#include "Debug/RemoteConsole.h"
#include "Framework/EngineContext.h"
#include "Graphics/SceneRenderTargets.h"
#include "Graphics/TextureCapture.h"
#include "Graphics/TextureManager.h"

using nlohmann::json;

namespace EwanEngine::EngineCommands {

	namespace {
		//=============================================================================
		// 内部の状態
		//=============================================================================


		struct FrameWait {
			uint64_t request;
			int untilFrame;
		};
		struct Capture {
			uint64_t request;
			std::wstring path;
		};

		std::wstring g_title;
		int g_frames = 0;
		bool g_quit = false;
		std::vector<FrameWait> g_waits;
		std::vector<Capture> g_captures;
		/// <summary>エディタ込み（画面に出す絵そのもの）の取り込み</summary>
		std::vector<Capture> g_screenCaptures;
		std::vector<std::function<void()>> g_afterFinalImage;

		// 載せた命令の名前（外すときに使う）
		constexpr std::array kNames = { "ping", "stats", "log.tail", "problems", "screenshot", "frame.wait", "quit" };
	}

	//=============================================================================
	// 窓口の命令
	//=============================================================================


	// ===== エンジンの命令を載せる =====
	void RegisterAll(const std::wstring& gameTitle) {
		g_title = gameTitle;
		using Result = std::optional<json>;

		RemoteConsole::Register("ping", "engine name, game title and frame count", [](const json&, uint64_t) -> Result {
			return json{ { "engine", "EwanEngine" }, { "game", ConvertString(g_title) }, { "frame", g_frames } };
		});

		RemoteConsole::Register("stats", "frame, problems, GPU memory in use", [](const json&, uint64_t) -> Result {
			GraphicsDevice* dx = GraphicsDevice::GetInstance();
			TextureManager* textures = TextureManager::GetInstance();
			return json{
				{ "frame", g_frames },
				{ "problems", GetProblemCount() },
				{ "srvInUse", dx->GetSrvInUseCount() },
				{ "uploadBytesLastFrame", dx->GetUploadBytesLastFrame() },
				{ "texturesEngine", textures->GetLoadedCount(true) },
				{ "texturesGame", textures->GetLoadedCount(false) },
			};
		});

		RemoteConsole::Register("log.tail", "last N log lines. args: {lines: 50}", [](const json& args, uint64_t) -> Result {
			return json(GetRecentLog(args.value("lines", 50)));
		});

		RemoteConsole::Register("problems", "problems reported since start ([Problem] lines)", [](const json&, uint64_t) -> Result {
			return json{ { "count", GetProblemCount() }, { "items", GetProblems() } };
		});

		RemoteConsole::Register("screenshot",
			"write the final game image (after post effects, without ImGui) to a PNG. args: {path: \"logs/remote.png\", editor?: true}. "
			"editor: the whole window with the ImGui panels instead. returns the absolute path",
			[](const json& args, uint64_t request) -> Result {
				// 取り込めるのはポストエフェクトを描いた後（エディタ込みなら ImGui を描いた後）。このフレームの描画で取り込んで、そこで答える
				Capture capture{ request, ConvertString(args.value("path", std::string("logs/remote.png"))) };
				(args.value("editor", false) ? g_screenCaptures : g_captures).push_back(capture);
				return std::nullopt;
			});

		RemoteConsole::Register("frame.wait", "answer after N rendered frames. args: {frames: 60}", [](const json& args, uint64_t request) -> Result {
			g_waits.push_back({ request, g_frames + (std::max)(1, args.value("frames", 1)) });
			return std::nullopt;
		});

		RemoteConsole::Register("quit", "close the engine normally (same as the window's close button)", [](const json&, uint64_t) -> Result {
			g_quit = true;
			return json{ { "quitting", true } };
		});
	}

	// ===== 命令を外し、待っている答えを断る =====
	void UnregisterAll() {
		for (const char* name : kNames) { RemoteConsole::Unregister(name); }
		for (const FrameWait& w : g_waits) { RemoteConsole::Fail(w.request, "engine is shutting down"); }
		for (const Capture& c : g_captures) { RemoteConsole::Fail(c.request, "engine is shutting down"); }
		for (const Capture& c : g_screenCaptures) { RemoteConsole::Fail(c.request, "engine is shutting down"); }
		g_waits.clear();
		g_captures.clear();
		g_screenCaptures.clear();
	}

	//=============================================================================
	// フレームの節目で呼ぶ
	//=============================================================================


	// ===== フレームの頭（frame.wait の数え） =====
	void BeginFrame() {
		++g_frames;
		for (auto it = g_waits.begin(); it != g_waits.end();) {
			if (g_frames < it->untilFrame) { ++it; continue; }
			RemoteConsole::Complete(it->request, json{ { "frame", g_frames } });
			it = g_waits.erase(it);
		}
	}

	namespace {
		// ===== 待っている取り込みを済ませて答える =====
		template <class CaptureFn>
		void RunCaptures(std::vector<Capture>& pending, CaptureFn capture) {
			if (pending.empty()) { return; }
			std::vector<Capture> captures;
			captures.swap(pending);
			for (const Capture& c : captures) {
				std::string error;
				if (capture(c.path, error)) {
					const std::wstring absolute = std::filesystem::absolute(c.path).wstring();
					RemoteConsole::Complete(c.request, json{ { "path", ConvertString(absolute) }, { "frame", g_frames } });
				} else {
					RemoteConsole::Fail(c.request, error);
				}
			}
		}
	}

	// ===== 最終の絵の後に1回だけ呼ぶ物を積む =====
	void RunAfterFinalImage(std::function<void()> fn) { g_afterFinalImage.push_back(std::move(fn)); }

	// ===== 最終の絵ができた所 =====
	void AfterFinalImage() {
		std::vector<std::function<void()>> calls;
		calls.swap(g_afterFinalImage);
		for (auto& call : calls) { call(); }
		RunCaptures(g_captures, [](const std::wstring& path, std::string& error) { return SaveTextureToPng(EngineContext::Get().SceneTargets().GetFinalImage(), path, error); });
	}

	// ===== 画面へ出す直前（エディタ込みの取り込み） =====
	void BeforePresent() {
		RunCaptures(g_screenCaptures, [](const std::wstring& path, std::string& error) { return SaveTextureToPng(EngineContext::Get().Gpu().GetBackBuffer(), path, error); });
	}

	//=============================================================================
	// 状態を読む
	//=============================================================================


	// ===== quit を受けたか =====
	bool QuitRequested() { return g_quit; }

	// ===== 描いたフレームの数 =====
	int GetRenderedFrames() { return g_frames; }
}
