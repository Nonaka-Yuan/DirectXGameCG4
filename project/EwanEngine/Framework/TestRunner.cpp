#include "TestRunner.h"
#include "Base/Logger.h"
#include "Debug/RemoteConsole.h"
#include "ECS/GameClock.h"
#include "ECS/SceneFlow.h"
#include "LaunchOptions.h"
#include "externals/nlohmann/json.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <optional>
#include <vector>

using nlohmann::json;
namespace fs = std::filesystem;

namespace EwanEngine::TestRunner {

	namespace {
		/// <summary>1つの台本がこれより長く掛かったら打ち切る（待ちっぱなしの台本で終わらなくならないように）</summary>
		/// <summary>台本1本の時間の上限（秒）。超えたら打ち切って落とす</summary>
		constexpr double kDefaultMaxSeconds = 60.0;
		constexpr double kDefaultTolerance = 1e-4;

		struct Test {
			std::string name;
			json script;
			std::vector<std::string> failures;
			int frames = 0;
			bool done = false;
		};

		std::vector<Test> g_tests;
		size_t g_current = 0;
		size_t g_step = 0;
		bool g_started = false;     // 今の台本の頭の読み直しを済ませたか
		int g_waitFrames = 0;
		std::optional<uint64_t> g_pending;
		size_t g_problemsAtStart = 0;
		bool g_loaded = false;

		std::string StepLabel(size_t index, const json& step) {
			std::string text = step.dump();
			if (text.size() > 120) { text = text.substr(0, 117) + "..."; }
			return "step " + std::to_string(index + 1) + " " + text;
		}

		/// <summary>"components.Label.text" や "worldPosition.1" の場所の値。無ければ nullopt。キーの中の点は "\." と書く（"UIStates.hover.UIRect\.scale"）</summary>
		std::optional<json> ValueAt(const json& root, const std::string& path) {
			if (path.empty()) { return root; }
			// 点で区切る（"\." は区切らずに点そのもの）
			std::vector<std::string> keys(1);
			for (size_t i = 0; i < path.size(); ++i) {
				if (path[i] == '\\' && i + 1 < path.size() && path[i + 1] == '.') { keys.back() += '.'; ++i; }
				else if (path[i] == '.') { keys.emplace_back(); }
				else { keys.back() += path[i]; }
			}
			const json* current = &root;
			for (const std::string& key : keys) {
				if (current->is_array()) {
					char* parsedEnd = nullptr;
					const long index = std::strtol(key.c_str(), &parsedEnd, 10);
					if (*parsedEnd != '\0' || index < 0 || static_cast<size_t>(index) >= current->size()) { return std::nullopt; }
					current = &(*current)[static_cast<size_t>(index)];
				} else if (current->is_object() && current->contains(key)) {
					current = &(*current)[key];
				} else {
					return std::nullopt;
				}
			}
			return *current;
		}

		/// <summary>expect の比べ方。合っていれば空、違えばその説明</summary>
		std::string Compare(const json& step, const json& actual) {
			const double tolerance = step.value("tolerance", step.contains("near") ? 0.01 : kDefaultTolerance);
			auto number = [](const json& j) { return j.get<double>(); };
			if (step.contains("equals")) {
				const json& expected = step["equals"];
				if (expected.is_number() && actual.is_number()) {
					if (std::abs(number(expected) - number(actual)) <= tolerance) { return {}; }
				} else if (expected == actual) {
					return {};
				}
				return "expected " + expected.dump() + " but was " + actual.dump();
			}
			if (step.contains("near")) {
				const json& expected = step["near"];
				// 配列どうしなら要素ごと（位置など）
				if (expected.is_array() && actual.is_array() && expected.size() == actual.size()) {
					for (size_t i = 0; i < expected.size(); ++i) {
						if (!actual[i].is_number() || std::abs(number(expected[i]) - number(actual[i])) > tolerance) {
							return "expected near " + expected.dump() + " (±" + std::to_string(tolerance) + ") but was " + actual.dump();
						}
					}
					return {};
				}
				if (actual.is_number() && std::abs(number(expected) - number(actual)) <= tolerance) { return {}; }
				return "expected near " + expected.dump() + " (±" + std::to_string(tolerance) + ") but was " + actual.dump();
			}
			if (step.contains("greater")) {
				if (actual.is_number() && number(actual) > number(step["greater"])) { return {}; }
				return "expected > " + step["greater"].dump() + " but was " + actual.dump();
			}
			if (step.contains("less")) {
				if (actual.is_number() && number(actual) < number(step["less"])) { return {}; }
				return "expected < " + step["less"].dump() + " but was " + actual.dump();
			}
			if (step.contains("contains")) {
				const json& needle = step["contains"];
				if (actual.is_string() && needle.is_string() && actual.get<std::string>().find(needle.get<std::string>()) != std::string::npos) { return {}; }
				if (actual.is_array() && std::find(actual.begin(), actual.end(), needle) != actual.end()) { return {}; }
				return "expected to contain " + needle.dump() + " but was " + actual.dump();
			}
			return {}; // 比べ方が無ければ、命令が通ったことだけを確かめる
		}

		Test& Current() { return g_tests[g_current]; }

		void Fail(const std::string& message) {
			Current().failures.push_back(message);
			Log("[Test] " + Current().name + ": FAILED " + message + "\n");
		}

		/// <summary>命令の答えを受けて、その手順を締める（do は失敗だけ見る。expect は比べる）</summary>
		void Finish(size_t index, const json& step, const RemoteConsole::LocalResult& result) {
			if (step.contains("expect")) {
				const bool wantError = step.contains("error") && !(step["error"].is_boolean() && !step["error"].get<bool>());
				if (wantError) {
					if (result.ok) { Fail(StepLabel(index, step) + ": expected an error but it succeeded"); }
					else if (step["error"].is_string() && result.error.find(step["error"].get<std::string>()) == std::string::npos) {
						Fail(StepLabel(index, step) + ": expected error containing " + step["error"].dump() + " but was \"" + result.error + "\"");
					}
					return;
				}
				if (!result.ok) { Fail(StepLabel(index, step) + ": " + result.error); return; }
				const std::string at = step.value("at", std::string());
				const std::optional<json> actual = at.empty() ? std::optional<json>(result.value) : ValueAt(result.value, at);
				// "missing": true は「その場所に値が無い」ことを確かめる（消えたキー）
				if (step.value("missing", false)) {
					if (actual) { Fail(StepLabel(index, step) + ": expected nothing at \"" + at + "\" but found " + actual->dump().substr(0, 120)); }
					return;
				}
				if (!actual) { Fail(StepLabel(index, step) + ": nothing at \"" + at + "\" in " + result.value.dump().substr(0, 200)); return; }
				if (const std::string mismatch = Compare(step, *actual); !mismatch.empty()) { Fail(StepLabel(index, step) + ": " + mismatch); }
				return;
			}
			if (!result.ok) { Fail(StepLabel(index, step) + ": " + result.error); }
		}

		/// <summary>台本の頭: シーンを読み直す（"scene" があればそれを開く）。問題の数を覚えておく</summary>
		void BeginTest() {
			const json& script = Current().script;
			Log("[Test] " + Current().name + ": start\n");
			// 前は時間をフレーム数で書いていた。書いたままだと黙って既定の上限になるので知らせる
			if (script.contains("maxFrames")) { Fail("\"maxFrames\" is now \"maxSeconds\" (seconds)"); }
			// 流すシーン: 台本の "scene"。無ければ起動シーン（-scene で渡したならそのシーン。前の台本が開いたシーンに左右されない）
			std::string target = script.contains("scene") && script["scene"].is_string() ? script["scene"].get<std::string>() : GetLaunchOptions().scene;
			if (target.empty() && SceneFlow::Active()) { target = SceneFlow::Active()->StartupScene(); }
			// 名前で比べる（"resources/scenes/main.json" と "main" を同じとみなす）
			// （std::filesystem::path に UTF-8 の std::string を渡すと日本語の名前が化けるので、文字で切る）
			std::string targetName = target.substr(target.find_last_of("/\\") == std::string::npos ? 0 : target.find_last_of("/\\") + 1);
			if (targetName.ends_with(".json")) { targetName.resize(targetName.size() - 5); }
			const auto state = RemoteConsole::TakeLocal(RemoteConsole::Invoke("scene.state", json::object()));
			const bool elsewhere = !target.empty() && state && state->ok && state->value.value("name", std::string()) != targetName;
			// もうそのシーンなら読み直す（その場で済む）。別のシーンなら開き直す（次の更新の頭で入れ替わる）
			const auto result = elsewhere
				? RemoteConsole::TakeLocal(RemoteConsole::Invoke("scene.open", { { "path", target } }))
				: RemoteConsole::TakeLocal(RemoteConsole::Invoke("scene.reload", json::object()));
			if (result && !result->ok) { Fail("open the scene " + target + ": " + result->error); }
			// 前の台本が途中で落ちても持ち越さないよう、エディタは Game ビューに戻す（命令が無いゲームなら何もしない）
			RemoteConsole::TakeLocal(RemoteConsole::Invoke("editor.view", { { "mode", "game" } }));
			// 読み直した直後は Transform がまだ一度も回っていない（ワールドの位置が無い）。1回回してから手順に入る
			// （このすぐ後で1つ減るので 2）。開き直したときは入れ替わる更新がもう1回要るので 3
			g_waitFrames = elsewhere ? 3 : 2;
			g_problemsAtStart = GetProblemCount();
			g_started = true;
		}

		void EndTest() {
			Test& test = Current();
			// 台本の間に出た「問題」も落ちた理由に入れる（"allowProblems": true なら見逃す）
			const auto problems = GetProblems();
			if (!test.script.value("allowProblems", false)) {
				for (size_t i = g_problemsAtStart; i < problems.size(); ++i) { Fail("problem: " + problems[i]); }
			}
			test.done = true;
			Log("[Test] " + test.name + ": " + (test.failures.empty() ? "passed" : "FAILED") + " (" + std::to_string(test.frames) + " frames)\n");
			++g_current;
			g_step = 0;
			g_started = false;
			g_waitFrames = 0;
			g_pending.reset();
		}
	}

	bool Load(const std::string& path) {
		std::vector<fs::path> files;
		std::error_code ec;
		if (fs::is_directory(path, ec)) {
			for (const auto& entry : fs::directory_iterator(path, ec)) {
				if (entry.path().extension() == ".json") { files.push_back(entry.path()); }
			}
			std::sort(files.begin(), files.end());
		} else {
			files.push_back(path);
		}
		for (const fs::path& file : files) {
			std::ifstream stream(file);
			const json script = stream ? json::parse(stream, nullptr, false) : json();
			if (script.is_discarded() || !script.is_object() || !script.contains("steps") || !script["steps"].is_array()) {
				ReportProblem("[Test] not a test script (needs { \"steps\": [ ... ] }): " + file.generic_string());
				continue;
			}
			g_tests.push_back({ file.stem().string(), script });
		}
		g_loaded = !g_tests.empty();
		if (!g_loaded) { ReportProblem("[Test] no test scripts in " + path); }
		Log("[Test] " + std::to_string(g_tests.size()) + " script(s) from " + path + "\n");
		return g_loaded;
	}

	bool IsRunning() { return g_loaded && g_current < g_tests.size(); }
	bool IsFinished() { return g_loaded && g_current >= g_tests.size(); }

	void Tick() {
		if (!IsRunning()) { return; }
		Test& test = Current();
		++test.frames;
		if (test.frames > GameClock::SecondsToUpdates(test.script.value("maxSeconds", kDefaultMaxSeconds))) {
			Fail("timed out after " + std::to_string(test.frames - 1) + " frames (at step " + std::to_string(g_step + 1) + ")");
			EndTest();
			return;
		}
		if (!g_started) { BeginTest(); }
		if (g_waitFrames > 0 && --g_waitFrames > 0) { return; }

		const json& steps = test.script["steps"];
		// あとで答える命令（screenshot）の答えを待っている
		if (g_pending) {
			const auto result = RemoteConsole::TakeLocal(*g_pending);
			if (!result) { return; }
			Finish(g_step, steps[g_step], *result);
			g_pending.reset();
			++g_step;
		}

		// 待つ手順か、答えを待つ命令に当たるまで、このフレームで進める
		while (g_step < steps.size()) {
			const json& step = steps[g_step];
			if (step.contains("wait")) {
				// 待つのは秒（いちばん近い更新の回数に直す。最低1回）
				g_waitFrames = GameClock::SecondsToUpdates(step["wait"].get<double>());
				++g_step;
				return;
			}
			if (step.contains("log")) {
				Log("[Test] " + test.name + ": " + step["log"].get<std::string>() + "\n");
				++g_step;
				continue;
			}
			std::string command;
			json args = step.value("args", json::object());
			if (step.contains("do")) {
				command = step["do"].get<std::string>();
			} else if (step.contains("expect")) {
				command = step["expect"].get<std::string>();
			} else if (step.contains("screenshot")) {
				command = "screenshot";
				args = { { "path", step["screenshot"] } };
			} else {
				Fail(StepLabel(g_step, step) + ": unknown step (use do / expect / wait / screenshot / log)");
				++g_step;
				continue;
			}
			const uint64_t id = RemoteConsole::Invoke(command, args);
			const auto result = RemoteConsole::TakeLocal(id);
			if (!result) {
				g_pending = id; // 次のフレーム以降で答えが出る
				return;
			}
			Finish(g_step, step, *result);
			++g_step;
		}
		EndTest();
	}

	int Report() {
		json tests = json::array();
		int failed = 0;
		for (const Test& test : g_tests) {
			const bool passed = test.done && test.failures.empty();
			if (!passed) { ++failed; }
			tests.push_back({ { "name", test.name }, { "passed", passed }, { "frames", test.frames }, { "failures", test.failures } });
		}
		const bool allPassed = g_loaded && failed == 0;
		json summary = { { "passed", allPassed }, { "failed", failed }, { "tests", tests } };
		fs::create_directories("logs");
		std::ofstream("logs/test.json") << summary.dump(2) << "\n";
		Log("[Test] " + std::string(allPassed ? "all passed" : "FAILED") + " (" + std::to_string(g_tests.size() - failed) + "/" + std::to_string(g_tests.size()) + ")\n");
		return allPassed ? 0 : 1;
	}
}
