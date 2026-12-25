// エフェクトエディタ（Debug だけ）。ファイル・元に戻す・再生・プレビュー・ノードの木・時間軸・メニュー・小窓・窓口の命令。
// 値の欄（インスペクタ・カーブ）は EffectEditorFields.cpp
#include "EffectEditor.h"
#ifdef USE_IMGUI
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <numbers>

#include "externals/imgui/imgui.h"
#include "externals/imgui/imgui_internal.h"

#include "EffectAsset.h"
#include "EffectInstance.h"
#include "ECS/SceneSerializer.h"
#include "Base/Logger.h"
#include "Debug/RemoteConsole.h"
#include "Framework/EngineCommands.h"
#include "Base/GraphicsDevice.h"

using nlohmann::json;
using nlohmann::ordered_json;
using MyMath::Matrix4x4;
using MyMath::Vector3;

namespace EwanEngine {

	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		EffectEditor* g_active = nullptr;
		bool g_focused = false;

		constexpr const char* kUnsavedPopup = "保存していない変更###EffectUnsaved";
		constexpr const char* kNewPopup = "新しいエフェクト###EffectNew";
		constexpr const char* kSaveAsPopup = "エフェクトを別名で保存###EffectSaveAs";
		constexpr size_t kMaxRecent = 5;
		constexpr size_t kMaxUndo = 200;
		/// <summary>時間軸で飛べるいちばん先（頭から進め直すので、長すぎると重い）</summary>
		constexpr float kMaxSeekFrames = 600.0f;
		/// <summary>終わってから頭に戻るまでの間（フレーム）</summary>
		constexpr float kLoopWaitFrames = 20.0f;

		/// <summary>窓口の命令の名前（壊すときに外す。RegisterRemoteCommands で載せる物と同じ 16 個）</summary>
		constexpr std::array<const char*, 16> kCommandNames = {
			"effecteditor.show", "effecteditor.open", "effecteditor.new", "effecteditor.state", "effecteditor.select",
			"effecteditor.set", "effecteditor.add", "effecteditor.remove", "effecteditor.save", "effecteditor.undo",
			"effecteditor.redo", "effecteditor.time", "effecteditor.play", "effecteditor.camera", "effecteditor.hide", "effecteditor.capture",
		};

		// ===== UTF-8 の文字をパスに =====
		std::filesystem::path ToPath(const std::string& utf8) { return std::filesystem::path(std::u8string(utf8.begin(), utf8.end())); }

		// ===== 新しいノードの中身 =====
		/// <summary>新しいノードの中身（何か見える物が出るように）</summary>
		ordered_json DefaultNode(const std::string& name) {
			ordered_json node = ordered_json::object();
			node["name"] = name;
			node["spawn"] = { { "count", 12 } };
			node["shape"] = { { "spreadDegrees", 180 } };
			node["lifeFrames"] = 30;
			node["speed"] = { { "from", 3.0 }, { "to", 0.0 }, { "ease", "out" } };
			node["size"] = { { "from", 0.25 }, { "to", 0.0 } };
			node["color"] = ordered_json::array({ 1.0, 0.8, 0.4, 1.0 });
			node["intensity"] = 3;
			return node;
		}

		// ===== JSON の場所を親の配列と番号に分ける =====
		/// <summary>"/nodes/0/children/1" → 親の配列 "/nodes/0/children" と番号 1</summary>
		bool SplitPath(const std::string& path, std::string& parent, size_t& index) {
			const size_t slash = path.find_last_of('/');
			if (slash == std::string::npos || slash == 0) { return false; }
			parent = path.substr(0, slash);
			try { index = static_cast<size_t>(std::stoul(path.substr(slash + 1))); } catch (...) { return false; }
			return true;
		}

		// ===== JSON の場所で引く（無ければ nullptr） =====
		ordered_json* At(ordered_json& root, const std::string& path) {
			try {
				ordered_json& j = root.at(ordered_json::json_pointer(path));
				return &j;
			} catch (...) {
				return nullptr;
			}
		}

		//=============================================================================
		// imgui.ini に覚える状態
		//=============================================================================


		// imgui.ini の [EwanEffectEditor][State]: 開いていたか・開いていたエフェクト・最近開いた物
		// 窓の場所とドックは ImGui が覚えるが、窓を出すかはこの窓が決めるので、別に覚える（配布物にパネルの配置を入れたときも同じ形で開くように）
		struct SavedState {
			bool loaded = false;
			bool open = false;
			std::string effect;
			std::vector<std::string> recent;
		};
		SavedState g_saved;

		// ===== imgui.ini の節の始まり =====
		void* ReadStateOpen(ImGuiContext*, ImGuiSettingsHandler*, const char* name) {
			// 返した値が ReadStateLine に渡る。null 以外なら「この節を読む」の印なので 1 を返す
			return std::strcmp(name, "State") == 0 ? reinterpret_cast<void*>(1) : nullptr;
		}

		// ===== imgui.ini の1行を読む =====
		void ReadStateLine(ImGuiContext*, ImGuiSettingsHandler*, void*, const char* line) {
			const std::string text = line;
			const size_t equal = text.find('=');
			if (equal == std::string::npos) { return; }
			const std::string key = text.substr(0, equal), value = text.substr(equal + 1);
			g_saved.loaded = true;
			if (key == "Open") { g_saved.open = value != "0"; }
			else if (key == "Effect") { g_saved.effect = value; }
			else if (key == "Recent") {
				g_saved.recent.clear();
				for (size_t start = 0; start < value.size();) {
					const size_t bar = value.find('|', start);
					const std::string name = value.substr(start, bar == std::string::npos ? std::string::npos : bar - start);
					if (!name.empty()) { g_saved.recent.push_back(name); }
					if (bar == std::string::npos) { break; }
					start = bar + 1;
				}
			}
		}

		// ===== imgui.ini に書く =====
		void WriteState(ImGuiContext*, ImGuiSettingsHandler* handler, ImGuiTextBuffer* out) {
			out->appendf("[%s][State]\n", handler->TypeName);
			out->appendf("Open=%d\n", g_saved.open ? 1 : 0);
			out->appendf("Effect=%s\n", g_saved.effect.c_str());
			std::string recent;
			for (const std::string& name : g_saved.recent) { recent += (recent.empty() ? "" : "|") + name; }
			out->appendf("Recent=%s\n\n", recent.c_str());
		}

		// ===== imgui.ini を読み書きする係を足す =====
		void InstallStateHandler() {
			static bool installed = false;
			if (installed || !ImGui::GetCurrentContext()) { return; }
			installed = true;
			ImGuiSettingsHandler handler;
			handler.TypeName = "EwanEffectEditor";
			handler.TypeHash = ImHashStr("EwanEffectEditor");
			handler.ReadOpenFn = ReadStateOpen;
			handler.ReadLineFn = ReadStateLine;
			handler.WriteAllFn = WriteState;
			ImGui::AddSettingsHandler(&handler);
		}

		// ===== 寿命のいちばん長い値 =====
		/// <summary>寿命のいちばん長い値（フレーム）</summary>
		float MaxLife(const EffectNode& node) {
			const auto& v = node.lifeFrames;
			return v.kind == EffectValue<float>::Kind::kRandom ? (std::max)(v.a, v.b) : v.a;
		}
	}

	//=============================================================================
	// 作る・壊す
	//=============================================================================


	// ===== 今のエディタ =====
	EffectEditor* EffectEditor::Active() { return g_active; }

	// ===== エディタの窓に触っているか =====
	bool EffectEditor::HasFocus() { return g_active && g_focused; }

	// ===== 作る =====
	EffectEditor::EffectEditor() {
		g_active = this;
		RegisterRemoteCommands();
		// imgui.ini を読むのは最初の NewFrame。ゲームを作るのはその前なので、ここで係を足せば読める
		InstallStateHandler();
	}

	// ===== 壊す（窓口の命令を外す） =====
	EffectEditor::~EffectEditor() {
		if (commandsRegistered_) {
			for (const char* name : kCommandNames) { RemoteConsole::Unregister(name); }
		}
		if (g_active == this) { g_active = nullptr; }
		g_focused = false;
	}

	//=============================================================================
	// ファイル
	//=============================================================================


	// ===== 保存していない変更があるか =====
	bool EffectEditor::IsDirty() const { return !path_.empty() && doc_.dump() != savedText_; }

	// ===== すぐ開く =====
	bool EffectEditor::OpenNow(const std::string& name, std::string* error) {
		// --- ファイルを探して読む ---
		std::string path;
		for (const EffectLibrary::Entry& e : EffectLibrary::List()) {
			if (e.name == name) {
				if (e.duplicate) { if (error) { *error = "the name " + name + " is used twice; rename one of the files"; } return false; }
				path = e.path;
			}
		}
		if (path.empty()) { if (error) { *error = "effect not found: " + name; } return false; }
		std::ifstream file(ToPath(path), std::ios::binary);
		ordered_json j = ordered_json::parse(file, nullptr, false, true);
		if (j.is_discarded() || !j.is_object()) { if (error) { *error = "broken JSON: " + path; } return false; }

		// --- 開いている物を入れ替える ---
		name_ = name;
		path_ = path;
		doc_ = std::move(j);
		savedText_ = committedText_ = doc_.dump();
		parsedText_.clear();
		undo_.clear();
		redo_.clear();
		hidden_.clear();
		selected_ = doc_.contains("nodes") && doc_["nodes"].is_array() && !doc_["nodes"].empty() ? "/nodes/0" : "";
		playing_ = true;
		loopWait_ = 0.0f;
		// --- 最近開いた物の頭へ ---
		recent_.erase(std::remove(recent_.begin(), recent_.end(), name), recent_.end());
		recent_.insert(recent_.begin(), name);
		if (recent_.size() > kMaxRecent) { recent_.resize(kMaxRecent); }
		visible_ = true;
		ReparseIfChanged();
		Rebuild(0.0f);
		Log("[EffectEditor] opened " + path + "\n");
		return true;
	}

	// ===== 新しい名前を確かめる（よければ空） =====
	std::string EffectEditor::ValidateNewName(const std::string& nameWithFolder) const {
		if (nameWithFolder.empty()) { return "enter a name"; }
		for (unsigned char c : nameWithFolder) {
			if (!(std::isalnum(c) || c == '_' || c == '-' || c == '/')) { return "use only A-Z a-z 0-9 _ - (and / for a folder)"; }
		}
		if (nameWithFolder.front() == '/' || nameWithFolder.back() == '/' || nameWithFolder.find("//") != std::string::npos) { return "a folder or the name is empty"; }
		const std::string name = nameWithFolder.substr(nameWithFolder.find_last_of('/') + 1);
		for (const EffectLibrary::Entry& e : EffectLibrary::List()) {
			if (e.name == name) { return "an effect named " + name + " already exists (" + e.path + ")"; }
		}
		return {};
	}

	// ===== 新しいエフェクトを作って開く =====
	bool EffectEditor::CreateNow(const std::string& nameWithFolder, std::string* error) {
		if (const std::string problem = ValidateNewName(nameWithFolder); !problem.empty()) { if (error) { *error = problem; } return false; }
		ordered_json doc = ordered_json::object();
		doc["description"] = "";
		doc["nodes"] = ordered_json::array({ DefaultNode("Sparks") });
		const std::string path = std::string(EffectLibrary::kFolder) + "/" + nameWithFolder + EffectLibrary::kExtension;
		std::error_code ec;
		std::filesystem::create_directories(ToPath(path).parent_path(), ec);
		std::ofstream file(ToPath(path), std::ios::binary);
		if (!file) { if (error) { *error = "cannot write " + path; } return false; }
		file << SceneSerializer::ToText(doc);
		file.close();
		return OpenNow(nameWithFolder.substr(nameWithFolder.find_last_of('/') + 1), error);
	}

	// ===== 保存する =====
	bool EffectEditor::SaveNow(std::string* error) {
		if (path_.empty()) { if (error) { *error = "no effect is open"; } return false; }
		std::ofstream file(ToPath(path_), std::ios::binary);
		if (!file) { if (error) { *error = "cannot write " + path_; } return false; }
		file << SceneSerializer::ToText(doc_);
		file.close();
		savedText_ = doc_.dump();
		// ゲームのシーンで動いている同じエフェクトは、EffectLibrary がファイルの書き換えを見て読み直す
		Log("[EffectEditor] saved " + path_ + "\n");
		return true;
	}

	// ===== 別名で保存する =====
	bool EffectEditor::SaveAsNow(const std::string& nameWithFolder, std::string* error) {
		if (const std::string problem = ValidateNewName(nameWithFolder); !problem.empty()) { if (error) { *error = problem; } return false; }
		const std::string path = std::string(EffectLibrary::kFolder) + "/" + nameWithFolder + EffectLibrary::kExtension;
		std::error_code ec;
		std::filesystem::create_directories(ToPath(path).parent_path(), ec);
		path_ = path;
		name_ = nameWithFolder.substr(nameWithFolder.find_last_of('/') + 1);
		return SaveNow(error);
	}

	// ===== 保存した物に戻す =====
	void EffectEditor::Revert() {
		if (path_.empty()) { return; }
		std::string error;
		const std::string selected = selected_;
		if (OpenNow(name_, &error)) {
			if (FindNode(selected)) { selected_ = selected; }
		} else {
			Log("[EffectEditor] revert failed: " + error + "\n");
		}
	}

	// ===== 保存の確認をしてから実行する =====
	void EffectEditor::RunAfterSaveCheck(std::function<void()> action) {
		if (!IsDirty()) { action(); return; }
		pending_ = std::move(action);
		openRequest_ = kUnsavedPopup;
	}

	// ===== 開くのを頼む =====
	void EffectEditor::RequestOpen(const std::string& name) {
		RunAfterSaveCheck([this, name] {
			std::string error;
			if (!OpenNow(name, &error)) { ReportProblem("[EffectEditor] " + error + "\n"); }
		});
	}

	//=============================================================================
	// 元に戻す
	//=============================================================================


	// ===== 変更を1手として積む =====
	void EffectEditor::CommitIfChanged(bool force) {
		const std::string now = doc_.dump();
		if (now == committedText_) { return; }
		// ドラッグの途中は積まない（離したときに1手）
		if (!force && ImGui::IsAnyItemActive()) { return; }
		undo_.push_back(committedText_);
		if (undo_.size() > kMaxUndo) { undo_.erase(undo_.begin()); }
		redo_.clear();
		committedText_ = now;
	}

	// ===== 元に戻す =====
	void EffectEditor::Undo() {
		CommitIfChanged(true);
		if (undo_.empty()) { return; }
		redo_.push_back(committedText_);
		committedText_ = undo_.back();
		undo_.pop_back();
		doc_ = ordered_json::parse(committedText_);
		if (!FindNode(selected_)) { selected_.clear(); }
	}

	// ===== やり直す =====
	void EffectEditor::Redo() {
		CommitIfChanged(true);
		if (redo_.empty()) { return; }
		undo_.push_back(committedText_);
		committedText_ = redo_.back();
		redo_.pop_back();
		doc_ = ordered_json::parse(committedText_);
		if (!FindNode(selected_)) { selected_.clear(); }
	}

	//=============================================================================
	// 読み直しとプレビュー
	//=============================================================================


	// ===== JSON が変わっていたら読み直す =====
	void EffectEditor::ReparseIfChanged() {
		if (path_.empty()) { return; }
		const std::string text = doc_.dump();
		if (text == parsedText_) { return; }
		parsedText_ = text;
		problems_.clear();
		const json plain = json::parse(text);
		asset_ = EffectAsset::Parse(plain, name_, path_, problems_);
		drawer_.Prepare(*asset_);
		// 今見ている時刻のまま、新しい値で作り直す（同じ種なので、値の違いだけが見える）
		Rebuild(time_);
	}

	// ===== プレビューの中の親の置き方 =====
	MyMath::Matrix4x4 EffectEditor::RootFrame(float frames) const {
		constexpr float kPeriod = 120.0f; // 2 秒で1周・1往復
		const float a = 2.0f * std::numbers::pi_v<float> * frames / kPeriod;
		if (motion_ == 1) {
			// 半径 2.5m の円。進む向きを前（+Z）に
			const float r = 2.5f;
			return MyMath::MakeAffineMatrix(Vector3{ 1.0f, 1.0f, 1.0f }, Vector3{ 0.0f, -a, 0.0f }, Vector3{ std::cos(a) * r, 0.0f, std::sin(a) * r });
		}
		if (motion_ == 2) {
			// 左右に 3m の往復。進む向きを前（+Z）に
			const float x = 3.0f * std::sin(a);
			const float yaw = std::cos(a) >= 0.0f ? std::numbers::pi_v<float> * 0.5f : -std::numbers::pi_v<float> * 0.5f;
			return MyMath::MakeAffineMatrix(Vector3{ 1.0f, 1.0f, 1.0f }, Vector3{ 0.0f, yaw, 0.0f }, Vector3{ x, 0.0f, 0.0f });
		}
		return MyMath::MakeIdentity4x4();
	}

	// ===== 頭から frames まで進め直す =====
	void EffectEditor::Rebuild(float frames) {
		instance_.reset();
		loopWait_ = 0.0f;
		frames = (std::clamp)(frames, 0.0f, kMaxSeekFrames);
		time_ = 0.0f;
		if (!asset_) { return; }
		instance_ = std::make_unique<EffectInstance>(asset_, seed_, RootFrame(0.0f));
		// GPU の粒は巻き戻せないので、消して頭から計算し直す（次の Draw でまとめて）
		drawer_.ClearGpu();
		// 1 フレームずつ進める（遊んでいるときと同じ刻みにして、同じ絵にする）
		instance_->Advance(0.0f, RootFrame(0.0f));
		drawer_.CollectGpu(*instance_);
		drawer_.EndGpuStep(0.0f, 0.0f, 0.0f);
		while (time_ < frames) {
			const float step = (std::min)(1.0f, frames - time_);
			instance_->Advance(step, RootFrame(time_));
			drawer_.CollectGpu(*instance_);
			drawer_.EndGpuStep(step, step, step);
			time_ += step;
		}
	}

	// ===== 時間軸の幅を見積もる =====
	float EffectEditor::EstimatedLength() const {
		if (!asset_) { return 60.0f; }
		float length = 30.0f;
		bool endless = false;
		std::vector<float> starts(asset_->nodes.size(), 0.0f);
		for (size_t i = 0; i < asset_->nodes.size(); ++i) {
			const EffectNode& node = asset_->nodes[i];
			const float base = node.parent >= 0 ? starts[node.parent] : 0.0f;
			starts[i] = base + node.spawn.delayFrames;
			if (node.spawn.count < 0) { endless = true; continue; }
			const int batches = node.spawn.intervalFrames > 0.0f ? (node.spawn.count + node.spawn.perSpawn - 1) / node.spawn.perSpawn : 1;
			const float emitEnd = starts[i] + node.spawn.intervalFrames * static_cast<float>((std::max)(batches - 1, 0));
			// 子は親の粒が生きている間ずっと出るかもしれないので、親の寿命も足しておく
			const float parentLife = node.parent >= 0 ? MaxLife(asset_->nodes[node.parent]) : 0.0f;
			length = (std::max)(length, emitEnd + MaxLife(node) + parentLife);
		}
		if (endless) { length = (std::max)(length, 180.0f); }
		return (std::min)(length + 10.0f, kMaxSeekFrames);
	}

	// ===== プレビューを進める =====
	void EffectEditor::Update() {
		if (!visible_ || !asset_) { return; }
		if (!instance_) { Rebuild(0.0f); }
		if (!playing_) { return; }
		if (loopWait_ > 0.0f) {
			loopWait_ -= speed_;
			if (loopWait_ <= 0.0f) { Rebuild(0.0f); }
			return;
		}
		instance_->Advance(speed_, RootFrame(time_));
		drawer_.CollectGpu(*instance_);
		drawer_.EndGpuStep(speed_, speed_, speed_);
		time_ += speed_;
		if (instance_->IsFinished()) {
			if (loop_) { loopWait_ = kLoopWaitFrames; } else { playing_ = false; }
		}
	}

	// ===== プレビューを描く =====
	void EffectEditor::Draw() {
		if (!visible_ || previewSize_ <= 0) { return; }
		std::vector<const EffectInstance*> instances;
		if (instance_ && loopWait_ <= 0.0f) { instances.push_back(instance_.get()); }
		preview_.Render(previewSize_, view_, instances, &hiddenIndices_, grid_, background_, drawer_);
		lastDrawn_ = preview_.GetLastDrawn();
		if (captureRequest_ != 0) {
			// GPU を待って読むので、描画の途中ではなく、フレームの絵ができた後で
			EngineCommands::RunAfterFinalImage([this, request = captureRequest_, path = capturePath_] {
				std::string error;
				if (preview_.Capture(path, error)) {
					RemoteConsole::Complete(request, json{ { "path", std::filesystem::absolute(path).string() } });
				} else {
					RemoteConsole::Fail(request, error);
				}
			});
			captureRequest_ = 0;
		}
	}

	//=============================================================================
	// ノード
	//=============================================================================


	// ===== ノードを木の順に並べる =====
	std::vector<EffectEditor::NodeRef> EffectEditor::CollectNodes() {
		std::vector<NodeRef> out;
		int index = 0;
		std::function<void(ordered_json&, const std::string&, int)> walk = [&](ordered_json& array, const std::string& path, int depth) {
			if (!array.is_array()) { return; }
			for (size_t i = 0; i < array.size(); ++i) {
				const std::string p = path + "/" + std::to_string(i);
				out.push_back({ p, &array[i], depth, index++ });
				if (array[i].is_object() && array[i].contains("children")) { walk(array[i]["children"], p + "/children", depth + 1); }
			}
		};
		if (doc_.is_object() && doc_.contains("nodes")) { walk(doc_["nodes"], "/nodes", 0); }
		return out;
	}

	// ===== JSON の場所でノードを引く =====
	ordered_json* EffectEditor::FindNode(const std::string& path) {
		if (path.empty()) { return nullptr; }
		ordered_json* j = At(doc_, path);
		return j && j->is_object() ? j : nullptr;
	}

	// ===== 名前か場所でノードを探す =====
	std::string EffectEditor::ResolveNode(const std::string& nameOrPath) {
		if (nameOrPath.starts_with("/")) { return FindNode(nameOrPath) ? nameOrPath : std::string(); }
		for (const NodeRef& n : CollectNodes()) {
			if (n.json->value("name", std::string()) == nameOrPath) { return n.path; }
		}
		return {};
	}

	// ===== ノードを足す =====
	void EffectEditor::AddNode(bool asChild) {
		if (path_.empty()) { return; }
		const int count = static_cast<int>(CollectNodes().size());
		ordered_json node = DefaultNode("Node" + std::to_string(count + 1));
		ordered_json* selected = FindNode(selected_);
		if (asChild && selected) {
			ordered_json& children = (*selected)["children"];
			if (!children.is_array()) { children = ordered_json::array(); }
			children.push_back(node);
			selected_ += "/children/" + std::to_string(children.size() - 1);
		} else if (selected) {
			std::string parent;
			size_t index = 0;
			SplitPath(selected_, parent, index);
			ordered_json* array = At(doc_, parent);
			array->insert(array->begin() + static_cast<std::ptrdiff_t>(index + 1), node);
			selected_ = parent + "/" + std::to_string(index + 1);
		} else {
			ordered_json& nodes = doc_["nodes"];
			if (!nodes.is_array()) { nodes = ordered_json::array(); }
			nodes.push_back(node);
			selected_ = "/nodes/" + std::to_string(nodes.size() - 1);
		}
		hidden_.clear();
		CommitIfChanged(true);
	}

	// ===== ノードを写す =====
	void EffectEditor::DuplicateNode() {
		ordered_json* selected = FindNode(selected_);
		std::string parent;
		size_t index = 0;
		if (!selected || !SplitPath(selected_, parent, index)) { return; }
		ordered_json copy = *selected;
		copy["name"] = copy.value("name", std::string("Node")) + " copy";
		ordered_json* array = At(doc_, parent);
		array->insert(array->begin() + static_cast<std::ptrdiff_t>(index + 1), copy);
		selected_ = parent + "/" + std::to_string(index + 1);
		hidden_.clear();
		CommitIfChanged(true);
	}

	// ===== ノードを消す =====
	void EffectEditor::DeleteNode() {
		std::string parent;
		size_t index = 0;
		if (!FindNode(selected_) || !SplitPath(selected_, parent, index)) { return; }
		ordered_json* array = At(doc_, parent);
		array->erase(array->begin() + static_cast<std::ptrdiff_t>(index));
		// 子が無くなった "children" は消す（ファイルを手で書いた形に近く保つ）
		if (array->empty() && parent.ends_with("/children")) {
			if (ordered_json* owner = At(doc_, parent.substr(0, parent.size() - std::string("/children").size()))) { owner->erase("children"); }
		}
		if (!array->empty()) {
			selected_ = parent + "/" + std::to_string(index > 0 ? index - 1 : 0);
		} else {
			selected_ = parent.ends_with("/children") ? parent.substr(0, parent.size() - std::string("/children").size()) : std::string();
		}
		if (!FindNode(selected_)) { selected_.clear(); }
		hidden_.clear();
		CommitIfChanged(true);
	}

	// ===== ノードを上下に動かす =====
	void EffectEditor::MoveNode(int direction) {
		std::string parent;
		size_t index = 0;
		if (!FindNode(selected_) || !SplitPath(selected_, parent, index)) { return; }
		ordered_json* array = At(doc_, parent);
		const long long to = static_cast<long long>(index) + direction;
		if (to < 0 || to >= static_cast<long long>(array->size())) { return; }
		std::swap((*array)[index], (*array)[static_cast<size_t>(to)]);
		selected_ = parent + "/" + std::to_string(to);
		hidden_.clear();
		CommitIfChanged(true);
	}

	//=============================================================================
	// メニューと小窓
	//=============================================================================


	// ===== 開けるエフェクトの一覧 =====
	void EffectEditor::DrawOpenList(bool forMenu) {
		ImGui::SetNextItemWidth(220.0f);
		ImGui::InputTextWithHint("##effectSearch", "探す", search_.data(), search_.size());
		std::string filter = search_.data();
		std::transform(filter.begin(), filter.end(), filter.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		const auto entries = EffectLibrary::List();
		if (entries.empty()) { ImGui::TextDisabled("（%s にエフェクトがありません）", EffectLibrary::kFolder); }
		for (const EffectLibrary::Entry& e : entries) {
			std::string lower = e.name;
			std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			if (!filter.empty() && lower.find(filter) == std::string::npos) { continue; }
			ImGui::BeginDisabled(e.duplicate);
			const bool current = e.name == name_;
			const bool clicked = forMenu ? ImGui::MenuItem(e.name.c_str(), e.duplicate ? "（名前が2つある）" : nullptr, current)
				: ImGui::Selectable(e.name.c_str(), current);
			if (clicked && !current) { RequestOpen(e.name); }
			if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) { ImGui::SetTooltip("%s", e.path.c_str()); }
			ImGui::EndDisabled();
		}
	}

	// ===== メニューバーの Effect =====
	void EffectEditor::DrawMainMenu() {
		if (!ImGui::BeginMenu("Effect")) { return; }
		if (ImGui::MenuItem("Effect Editor", nullptr, visible_)) { visible_ = !visible_; }
		ImGui::Separator();
		if (ImGui::MenuItem("新しいエフェクト...")) {
			RunAfterSaveCheck([this] { nameInput_[0] = '\0'; nameError_.clear(); openRequest_ = kNewPopup; });
		}
		if (ImGui::BeginMenu("開く")) {
			DrawOpenList(true);
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu("最近開いたエフェクト", !recent_.empty())) {
			for (const std::string& name : recent_) {
				if (ImGui::MenuItem(name.c_str(), nullptr, name == name_) && name != name_) { RequestOpen(name); }
			}
			ImGui::EndMenu();
		}
		ImGui::Separator();
		if (ImGui::MenuItem("保存", "Ctrl+S（窓の中で）", false, !path_.empty())) {
			std::string error;
			if (!SaveNow(&error)) { ReportProblem("[EffectEditor] " + error + "\n"); }
		}
		if (ImGui::MenuItem("別名で保存...", nullptr, false, !path_.empty())) {
			strncpy_s(nameInput_.data(), nameInput_.size(), name_.c_str(), _TRUNCATE);
			nameError_.clear();
			openRequest_ = kSaveAsPopup;
		}
		if (ImGui::MenuItem("保存した形に戻す", nullptr, false, IsDirty())) { Revert(); }
		ImGui::EndMenu();
	}

	// ===== 窓の外の小窓（保存の確認・新しいエフェクト・別名で保存） =====
	void EffectEditor::DrawPopups() {
		if (!openRequest_.empty()) {
			ImGui::OpenPopup(openRequest_.c_str());
			openRequest_.clear();
		}
		const ImVec2 center = ImGui::GetMainViewport()->GetCenter();

		// --- 保存の確認 ---
		ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
		if (ImGui::BeginPopupModal(kUnsavedPopup, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
			ImGui::Text("エフェクト %s に保存していない変更があります。", name_.c_str());
			ImGui::Text("先に保存しますか？");
			ImGui::Separator();
			if (ImGui::Button("保存する", ImVec2(110, 0))) {
				std::string error;
				if (SaveNow(&error)) {
					if (pending_) { auto action = std::move(pending_); pending_ = nullptr; action(); }
				} else {
					ReportProblem("[EffectEditor] " + error + "\n");
				}
				ImGui::CloseCurrentPopup();
			}
			ImGui::SameLine();
			if (ImGui::Button("保存しない", ImVec2(110, 0))) {
				// 変更を捨てる（保存した形へ戻してから、頼まれたことをする）
				savedText_ = doc_.dump();
				if (pending_) { auto action = std::move(pending_); pending_ = nullptr; action(); }
				ImGui::CloseCurrentPopup();
			}
			ImGui::SameLine();
			if (ImGui::Button("やめる", ImVec2(110, 0))) {
				pending_ = nullptr;
				wantClose_ = false;
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();
		}

		// --- 新しいエフェクト・別名で保存（名前を聞く） ---
		for (const char* popup : { kNewPopup, kSaveAsPopup }) {
			const bool isNew = popup == kNewPopup;
			ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
			if (!ImGui::BeginPopupModal(popup, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) { continue; }
			ImGui::Text(isNew ? "新しいエフェクトの名前（resources/effects/<名前>.effect.json）" : "別の名前で保存（resources/effects/<名前>.effect.json）");
			if (ImGui::IsWindowAppearing()) { ImGui::SetKeyboardFocusHere(); }
			const bool enter = ImGui::InputText("##name", nameInput_.data(), nameInput_.size(), ImGuiInputTextFlags_EnterReturnsTrue);
			ImGui::TextDisabled("A-Z a-z 0-9 _ -   フォルダは / で（fx/hit）");
			if (!nameError_.empty()) { ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%s", nameError_.c_str()); }
			if (ImGui::Button(isNew ? "作る" : "保存する", ImVec2(110, 0)) || enter) {
				std::string error;
				if (isNew ? CreateNow(nameInput_.data(), &error) : SaveAsNow(nameInput_.data(), &error)) {
					ImGui::CloseCurrentPopup();
				} else {
					nameError_ = error;
				}
			}
			ImGui::SameLine();
			if (ImGui::Button("やめる", ImVec2(110, 0))) { ImGui::CloseCurrentPopup(); }
			ImGui::EndPopup();
		}
	}

	//=============================================================================
	// 窓（ImGui）
	//=============================================================================


	// ===== 窓を描く =====
	void EffectEditor::DrawImGui() {
		// --- 前に開いていた形に戻す ---
		// 前に開いていた形に戻す（imgui.ini は今フレームの NewFrame で読んである）。ゲームを作り直したときは覚えている値から
		if (!settingsApplied_) {
			settingsApplied_ = true;
			if (g_saved.loaded) {
				recent_ = g_saved.recent;
				if (g_saved.open && !g_saved.effect.empty()) {
					std::string error;
					if (!OpenNow(g_saved.effect, &error)) { Log("[EffectEditor] cannot reopen " + g_saved.effect + ": " + error + "\n"); }
				} else {
					visible_ = g_saved.open;
				}
			}
		}
		// 変わったら覚え直す（imgui.ini に書くのは ImGui が数秒おきに）
		if (g_saved.open != visible_ || g_saved.effect != name_ || g_saved.recent != recent_) {
			g_saved.loaded = true;
			g_saved.open = visible_;
			g_saved.effect = name_;
			g_saved.recent = recent_;
			ImGui::MarkIniSettingsDirty();
		}

		// --- 小窓と窓 ---
		DrawPopups();
		g_focused = false;
		if (!visible_) { previewSize_ = 0; return; }

		ImGui::SetNextWindowSize(ImVec2(1100, 720), ImGuiCond_FirstUseEver);
		const std::string title = (name_.empty() ? std::string("Effect Editor") : "Effect Editor - " + name_ + (IsDirty() ? " *" : "")) + "###EffectEditor";
		bool open = true;
		if (!ImGui::Begin(title.c_str(), &open)) {
			previewSize_ = 0;
			ImGui::End();
			if (!open) { RunAfterSaveCheck([this] { visible_ = false; }); }
			return;
		}
		g_focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);

		// --- ショートカット ---
		// ショートカット（この窓に触っている間だけ。シーンの Ctrl+S / Ctrl+Z はこの間は効かない）
		if (g_focused && !ImGui::GetIO().WantTextInput) {
			if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S)) {
				std::string error;
				if (!SaveNow(&error)) { Log("[EffectEditor] " + error + "\n"); }
			}
			if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z)) { Undo(); }
			if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y) || ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z)) { Redo(); }
		}

		// --- 何も開いていないとき ---
		if (path_.empty()) {
			ImGui::TextWrapped("エフェクトを開いていません。メニューの Effect（新しいエフェクト / 開く）か、Assets パネルのエフェクトをダブルクリックで開きます。");
			if (ImGui::Button("新しいエフェクト...")) { nameInput_[0] = '\0'; nameError_.clear(); openRequest_ = kNewPopup; }
			ImGui::SameLine();
			if (ImGui::Button("開く...")) { ImGui::OpenPopup("##openList"); }
			if (ImGui::BeginPopup("##openList")) { DrawOpenList(false); ImGui::EndPopup(); }
			previewSize_ = 0;
			ImGui::End();
			if (!open) { visible_ = false; }
			return;
		}

		// --- 並べ方（上: 左にプレビューと木・右にインスペクタ、下: 時間軸） ---
		DrawToolbar();

		const ImVec2 avail = ImGui::GetContentRegionAvail();
		const float timelineHeight = (std::clamp)(avail.y * 0.25f, 110.0f, 220.0f);
		const float upperHeight = (std::max)(avail.y - timelineHeight - ImGui::GetStyle().ItemSpacing.y, 100.0f);
		const float leftWidth = (std::max)(avail.x * 0.45f, 260.0f);

		ImGui::BeginChild("##left", ImVec2(leftWidth, upperHeight), ImGuiChildFlags_ResizeX);
		{
			const ImVec2 leftAvail = ImGui::GetContentRegionAvail();
			const float treeHeight = (std::clamp)(leftAvail.y * 0.3f, 120.0f, 260.0f);
			DrawPreview(leftAvail.x, leftAvail.y - treeHeight - ImGui::GetStyle().ItemSpacing.y);
			ImGui::BeginChild("##tree", ImVec2(0, 0), ImGuiChildFlags_Borders);
			DrawTree();
			ImGui::EndChild();
		}
		ImGui::EndChild();
		ImGui::SameLine();
		ImGui::BeginChild("##inspector", ImVec2(0, upperHeight), ImGuiChildFlags_Borders);
		DrawInspector();
		if (inspectorScroll_ >= 0.0f) { ImGui::SetScrollY(inspectorScroll_); inspectorScroll_ = -1.0f; }
		ImGui::EndChild();

		ImGui::BeginChild("##timeline", ImVec2(0, 0), ImGuiChildFlags_Borders);
		DrawTimeline(timelineHeight);
		ImGui::EndChild();

		ImGui::End();

		// --- 変わった値をプレビューへ ---
		// 変わった値を読み直してプレビューへ。離したときに元に戻すの1手にする
		ReparseIfChanged();
		CommitIfChanged(false);
		// 隠しているノードの番号（プレビューで描かない）
		const std::vector<NodeRef> nodes = CollectNodes();
		hiddenIndices_.assign(nodes.size(), false);
		for (const NodeRef& n : nodes) { if (hidden_.contains(n.path)) { hiddenIndices_[n.index] = true; } }

		if (!open) { RunAfterSaveCheck([this] { visible_ = false; }); }
	}

	// ===== 上の操作の列 =====
	void EffectEditor::DrawToolbar() {
		// --- ファイルと元に戻す ---
		// 1 行目: ファイル
		ImGui::Text("%s%s", name_.c_str(), IsDirty() ? " *" : "");
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("%s", path_.c_str()); }
		ImGui::SameLine();
		if (ImGui::Button("保存")) {
			std::string error;
			if (!SaveNow(&error)) { ReportProblem("[EffectEditor] " + error + "\n"); }
		}
		ImGui::SameLine();
		ImGui::BeginDisabled(undo_.empty() && doc_.dump() == committedText_);
		if (ImGui::Button("元に戻す")) { Undo(); }
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled(redo_.empty());
		if (ImGui::Button("やり直す")) { Redo(); }
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::TextDisabled("|");
		ImGui::SameLine();
		// --- 再生とプレビュー ---
		// 2 行目に分けず、再生の操作も同じ行に
		if (ImGui::Button(playing_ ? "一時停止" : "再生")) {
			playing_ = !playing_;
			if (playing_ && instance_ && instance_->IsFinished()) { Rebuild(0.0f); }
		}
		ImGui::SameLine();
		if (ImGui::Button("頭から")) { Rebuild(0.0f); playing_ = true; }
		ImGui::SameLine();
		ImGui::Checkbox("繰り返す", &loop_);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(90.0f);
		ImGui::DragFloat("##speed", &speed_, 0.01f, 0.05f, 2.0f, "速さ %.2f", ImGuiSliderFlags_AlwaysClamp);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(80.0f);
		const std::array<const char*, 3> motions = { "止まる", "円を描く", "往復" };
		if (ImGui::Combo("##motion", &motion_, motions.data(), static_cast<int>(motions.size()))) { Rebuild(0.0f); }
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("エフェクトの親を動かす（軌跡や「親に付く」を見る）"); }
		ImGui::SameLine();
		if (ImGui::Button("乱数を変える")) { ++seed_; Rebuild(0.0f); }
		ImGui::SameLine();
		ImGui::Checkbox("床", &grid_);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(80.0f);
		ImGui::DragFloat("##bg", &background_, 0.01f, 0.0f, 1.0f, "背景 %.2f", ImGuiSliderFlags_AlwaysClamp);

		// --- 時刻と数・問題 ---
		ImGui::Text("%.0f フレーム（%.2f 秒）   粒 %d   GPU の粒 %u   描いた数 %d", time_, time_ / 60.0f,
			instance_ ? static_cast<int>(instance_->AliveCount()) : 0, drawer_.GetGpuAlive(), lastDrawn_);
		if (!problems_.empty()) {
			ImGui::SameLine();
			ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.4f, 1.0f), "  問題 %d 件: %s", static_cast<int>(problems_.size()), problems_.front().c_str());
			if (ImGui::IsItemHovered()) {
				ImGui::BeginTooltip();
				for (const std::string& p : problems_) { ImGui::TextUnformatted(p.c_str()); }
				ImGui::EndTooltip();
			}
		}
	}

	// ===== プレビューの絵と見回す操作 =====
	void EffectEditor::DrawPreview(float width, float height) {
		// --- 絵 ---
		// 正方形。32 画素ごとに丸めて、窓の大きさを少し変えるたびに作り直さないようにする
		const float side = (std::max)((std::min)(width, height), 64.0f);
		previewSize_ = (std::max)(64, static_cast<int>(side) / 32 * 32);
		const ImVec2 cursor = ImGui::GetCursorScreenPos();
		ImGui::InvisibleButton("##preview", ImVec2(side, side),
			ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
		ImDrawList* draw = ImGui::GetWindowDrawList();
		const D3D12_GPU_DESCRIPTOR_HANDLE image = preview_.GetImage();
		if (image.ptr != 0) {
			draw->AddImage(static_cast<ImTextureID>(image.ptr), cursor, ImVec2(cursor.x + side, cursor.y + side));
		} else {
			draw->AddRectFilled(cursor, ImVec2(cursor.x + side, cursor.y + side), IM_COL32(30, 30, 34, 255));
		}

		// --- 見回す ---
		// 見回す: 左か右のドラッグで回る、中のドラッグで動かす、ホイールで近づく、ダブルクリックで戻す
		const ImGuiIO& io = ImGui::GetIO();
		if (ImGui::IsItemActive()) {
			if (ImGui::IsMouseDown(ImGuiMouseButton_Left) || ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
				view_.yawDegrees += io.MouseDelta.x * 0.4f;
				view_.pitchDegrees = (std::clamp)(view_.pitchDegrees + io.MouseDelta.y * 0.4f, -89.0f, 89.0f);
			}
			if (ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
				// 見ている向きの右と上（行ベクトルの流儀なので1行目と2行目）に沿って、注視点をずらす
				const Matrix4x4 r = MyMath::MakeAffineMatrix(Vector3{ 1.0f, 1.0f, 1.0f },
					Vector3{ view_.pitchDegrees * std::numbers::pi_v<float> / 180.0f, view_.yawDegrees * std::numbers::pi_v<float> / 180.0f, 0.0f }, Vector3{});
				const Vector3 right = { r.m[0][0], r.m[0][1], r.m[0][2] };
				const Vector3 up = { r.m[1][0], r.m[1][1], r.m[1][2] };
				const float k = view_.distance * 0.002f;
				view_.target = view_.target - right * (io.MouseDelta.x * k) + up * (io.MouseDelta.y * k);
			}
		}
		if (ImGui::IsItemHovered()) {
			if (io.MouseWheel != 0.0f) { view_.distance = (std::clamp)(view_.distance * (1.0f - io.MouseWheel * 0.1f), 0.5f, 200.0f); }
			if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) { view_ = EffectPreview::View{}; }
			ImGui::SetTooltip("ドラッグ: 回る   中ボタンのドラッグ: 動かす   ホイール: 近づく   ダブルクリック: 元の見え方");
		}
	}

	// ===== ノードの木 =====
	void EffectEditor::DrawTree() {
		// --- 操作のボタン ---
		if (ImGui::Button("+ ノード")) { AddNode(false); }
		ImGui::SameLine();
		ImGui::BeginDisabled(!FindNode(selected_));
		if (ImGui::Button("+ 子")) { AddNode(true); }
		ImGui::SameLine();
		if (ImGui::Button("複製")) { DuplicateNode(); }
		ImGui::SameLine();
		if (ImGui::Button("消す")) { DeleteNode(); }
		ImGui::SameLine();
		if (ImGui::ArrowButton("##up", ImGuiDir_Up)) { MoveNode(-1); }
		ImGui::SameLine();
		if (ImGui::ArrowButton("##down", ImGuiDir_Down)) { MoveNode(+1); }
		ImGui::EndDisabled();
		ImGui::Separator();

		if (ImGui::Selectable("（エフェクト全体の設定）", selected_.empty())) { selected_.clear(); }

		// --- 木 ---
		// 木: 親子の深さで字下げ。左の [o] / [-] でプレビューに出す・隠す
		std::string action;
		for (const NodeRef& n : CollectNodes()) {
			ImGui::PushID(n.path.c_str());
			const bool hidden = hidden_.contains(n.path);
			if (ImGui::SmallButton(hidden ? "-" : "o")) {
				if (hidden) { hidden_.erase(n.path); } else { hidden_.insert(n.path); }
			}
			if (ImGui::IsItemHovered()) { ImGui::SetTooltip(hidden ? "プレビューで隠している（押すと出す）" : "プレビューに出している（押すと隠す）"); }
			ImGui::SameLine();
			ImGui::Indent(static_cast<float>(n.depth) * 16.0f);
			const std::string name = n.json->value("name", std::string("（名前なし）"));
			const std::string type = n.json->contains("renderer") && (*n.json)["renderer"].is_object()
				? (*n.json)["renderer"].value("type", std::string("sprite")) : std::string("sprite");
			const std::string label = name + "  [" + type + "]";
			if (hidden) { ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled)); }
			if (ImGui::Selectable(label.c_str(), selected_ == n.path)) { selected_ = n.path; }
			if (hidden) { ImGui::PopStyleColor(); }
			if (ImGui::BeginPopupContextItem("##ctx")) {
				selected_ = n.path;
				if (ImGui::MenuItem("子を足す")) { action = "child"; }
				if (ImGui::MenuItem("後ろに足す")) { action = "sibling"; }
				if (ImGui::MenuItem("複製")) { action = "dup"; }
				if (ImGui::MenuItem("上へ")) { action = "up"; }
				if (ImGui::MenuItem("下へ")) { action = "down"; }
				ImGui::Separator();
				if (ImGui::MenuItem("消す")) { action = "delete"; }
				ImGui::EndPopup();
			}
			ImGui::Unindent(static_cast<float>(n.depth) * 16.0f);
			ImGui::PopID();
		}
		// --- 右クリックで選んだ操作 ---
		// 木を回し終えてから構造を変える（回している途中で JSON の配列を変えると、指している所が外れる）
		if (action == "child") { AddNode(true); }
		else if (action == "sibling") { AddNode(false); }
		else if (action == "dup") { DuplicateNode(); }
		else if (action == "up") { MoveNode(-1); }
		else if (action == "down") { MoveNode(+1); }
		else if (action == "delete") { DeleteNode(); }
	}

	// ===== 時間軸 =====
	void EffectEditor::DrawTimeline(float height) {
		(void)height;
		if (!asset_) { ImGui::TextDisabled("（エフェクトを読めない）"); return; }
		const float length = EstimatedLength();
		const std::vector<NodeRef> nodes = CollectNodes();
		const ImVec2 origin = ImGui::GetCursorScreenPos();
		const float width = ImGui::GetContentRegionAvail().x;
		constexpr float kLabelWidth = 150.0f;
		constexpr float kRuler = 18.0f;
		constexpr float kRow = 17.0f;
		const float barLeft = origin.x + kLabelWidth;
		const float barWidth = (std::max)(width - kLabelWidth - 8.0f, 50.0f);
		const float rowsHeight = kRuler + kRow * static_cast<float>((std::max)(nodes.size(), size_t{ 1 }));
		const auto toX = [&](float frame) { return barLeft + frame / length * barWidth; };
		ImDrawList* draw = ImGui::GetWindowDrawList();

		// --- 目盛り ---
		// 目盛り（フレーム）。幅に合わせて間隔を選ぶ
		float step = 10.0f;
		for (float s : { 5.0f, 10.0f, 30.0f, 60.0f, 120.0f }) { step = s; if (barWidth / (length / s) >= 40.0f) { break; } }
		draw->AddRectFilled(ImVec2(barLeft, origin.y), ImVec2(barLeft + barWidth, origin.y + kRuler), IM_COL32(45, 45, 50, 255));
		for (float f = 0.0f; f <= length; f += step) {
			const float x = toX(f);
			draw->AddLine(ImVec2(x, origin.y + kRuler - 6.0f), ImVec2(x, origin.y + rowsHeight), IM_COL32(70, 70, 76, 255));
			std::array<char, 16> text = {};
			snprintf(text.data(), text.size(), "%.0f", f);
			draw->AddText(ImVec2(x + 2.0f, origin.y + 1.0f), IM_COL32(170, 170, 170, 255), text.data());
		}
		draw->AddText(ImVec2(origin.x, origin.y + 1.0f), IM_COL32(150, 150, 150, 255), "フレーム（60 で1秒）");

		// --- ノードごとの帯 ---
		// ノードごとの帯: 出している間（濃い）と、最後の粒が消えるまで（薄い）。子は親の出始めからの目安
		std::vector<float> starts(asset_->nodes.size(), 0.0f);
		for (const NodeRef& n : nodes) {
			if (n.index >= static_cast<int>(asset_->nodes.size())) { break; }
			const EffectNode& node = asset_->nodes[n.index];
			const float y = origin.y + kRuler + kRow * static_cast<float>(&n - nodes.data());
			const float base = node.parent >= 0 ? starts[node.parent] : 0.0f;
			const float start = base + node.spawn.delayFrames;
			starts[n.index] = start;
			const bool endless = node.spawn.count < 0;
			const int batches = node.spawn.intervalFrames > 0.0f && !endless ? (node.spawn.count + node.spawn.perSpawn - 1) / node.spawn.perSpawn : 1;
			const float emitEnd = endless ? length : start + node.spawn.intervalFrames * static_cast<float>((std::max)(batches - 1, 0));
			const float lifeEnd = (std::min)(emitEnd + MaxLife(node), length);
			const bool selected = n.path == selected_;
			const bool hidden = hidden_.contains(n.path);
			const ImU32 strong = hidden ? IM_COL32(90, 90, 90, 255) : selected ? IM_COL32(255, 170, 60, 255) : IM_COL32(90, 150, 230, 255);
			const ImU32 weak = hidden ? IM_COL32(60, 60, 60, 255) : selected ? IM_COL32(120, 85, 40, 255) : IM_COL32(50, 75, 110, 255);
			draw->AddRectFilled(ImVec2(toX(start), y + 3.0f), ImVec2((std::max)(toX(lifeEnd), toX(start) + 2.0f), y + kRow - 3.0f), weak, 2.0f);
			draw->AddRectFilled(ImVec2(toX(start), y + 3.0f), ImVec2((std::max)(toX(emitEnd), toX(start) + 3.0f), y + kRow - 3.0f), strong, 2.0f);
			if (endless) { draw->AddText(ImVec2(barLeft + barWidth - 22.0f, y), IM_COL32(220, 220, 220, 255), "∞"); }

			// 名前（押すと選ぶ）
			ImGui::SetCursorScreenPos(ImVec2(origin.x + static_cast<float>(n.depth) * 10.0f, y));
			ImGui::PushID(n.path.c_str());
			const std::string name = n.json->value("name", std::string("（名前なし）"));
			if (ImGui::Selectable(name.c_str(), selected, 0, ImVec2(kLabelWidth - 6.0f - static_cast<float>(n.depth) * 10.0f, kRow - 2.0f))) { selected_ = n.path; }
			ImGui::PopID();
		}

		// --- 今の時刻と、押して飛ぶ ---
		// 今の時刻（終わって待っている間は端に）
		const float playhead = (std::min)(loopWait_ > 0.0f ? length : time_, length);
		draw->AddLine(ImVec2(toX(playhead), origin.y), ImVec2(toX(playhead), origin.y + rowsHeight), IM_COL32(255, 80, 80, 255), 2.0f);

		// 帯の所を押す・ドラッグすると、その時刻へ飛ぶ（止めてから）
		ImGui::SetCursorScreenPos(ImVec2(barLeft, origin.y));
		ImGui::InvisibleButton("##scrub", ImVec2(barWidth, rowsHeight));
		if (ImGui::IsItemActive()) {
			const float frame = (std::clamp)((ImGui::GetIO().MousePos.x - barLeft) / barWidth * length, 0.0f, length);
			playing_ = false;
			if (std::abs(frame - time_) >= 0.5f || loopWait_ > 0.0f) { Rebuild(std::round(frame)); }
		}
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("押す・ドラッグでその時刻へ飛ぶ（止まる）"); }
	}

	//=============================================================================
	// 窓口の命令
	//=============================================================================


	// ===== 今の状態を JSON で =====
	json EffectEditor::StateJson() {
		json nodes = json::array();
		for (const NodeRef& n : CollectNodes()) {
			nodes.push_back({ { "path", n.path }, { "name", n.json->value("name", std::string()) }, { "index", n.index },
				{ "depth", n.depth }, { "hidden", hidden_.contains(n.path) } });
		}
		return json{
			{ "visible", visible_ }, { "name", name_ }, { "path", path_ }, { "dirty", IsDirty() }, { "selected", selected_ },
			{ "nodes", nodes }, { "timeFrames", time_ }, { "playing", playing_ }, { "loop", loop_ }, { "seed", seed_ },
			{ "particles", instance_ ? static_cast<int>(instance_->AliveCount()) : 0 }, { "gpuAlive", drawer_.GetGpuAlive() }, { "drawn", lastDrawn_ },
			{ "previewSize", previewSize_ }, { "problems", problems_ }, { "undo", undo_.size() }, { "redo", redo_.size() },
			{ "camera", { { "yaw", view_.yawDegrees }, { "pitch", view_.pitchDegrees }, { "distance", view_.distance } } },
		};
	}

	// ===== effecteditor.* を載せる =====
	void EffectEditor::RegisterRemoteCommands() {
		using Result = std::optional<json>;
		commandsRegistered_ = true;
		RemoteConsole::Register("effecteditor.show", "show or hide the Effect Editor window. args: {visible?: bool} (default true)", [this](const json& args, uint64_t) -> Result {
			visible_ = args.value("visible", true);
			return StateJson();
		});
		RemoteConsole::Register("effecteditor.open", "open an effect by name. args: {name, discard?: bool} (unsaved changes are an error unless discard)", [this](const json& args, uint64_t) -> Result {
			if (IsDirty() && !args.value("discard", false)) { throw std::runtime_error("unsaved changes in " + name_ + " (save, or pass discard: true)"); }
			std::string error;
			if (!OpenNow(args.at("name").get<std::string>(), &error)) { throw std::runtime_error(error); }
			return StateJson();
		});
		RemoteConsole::Register("effecteditor.new", "create a new effect file and open it. args: {name} (\"fx/hit\" for a folder)", [this](const json& args, uint64_t) -> Result {
			if (IsDirty() && !args.value("discard", false)) { throw std::runtime_error("unsaved changes in " + name_ + " (save, or pass discard: true)"); }
			std::string error;
			if (!CreateNow(args.at("name").get<std::string>(), &error)) { throw std::runtime_error(error); }
			return StateJson();
		});
		RemoteConsole::Register("effecteditor.state", "the open effect, nodes, selection, time, particles, problems", [this](const json&, uint64_t) -> Result {
			return StateJson();
		});
		RemoteConsole::Register("effecteditor.select", "select a node. args: {node: name or JSON path (\"/nodes/0\")} or {} for the effect settings", [this](const json& args, uint64_t) -> Result {
			if (!args.contains("node")) { selected_.clear(); return StateJson(); }
			const std::string path = ResolveNode(args["node"].get<std::string>());
			if (path.empty()) { throw std::runtime_error("node not found: " + args["node"].get<std::string>()); }
			selected_ = path;
			return StateJson();
		});
		RemoteConsole::Register("effecteditor.set",
			"set a value like the editor fields do. args: {node?: name or path (default selected; \"\" = effect), key: \"size\" or \"renderer/type\", value} (value null removes the key)",
			[this](const json& args, uint64_t) -> Result {
				std::string base = selected_;
				if (args.contains("node")) {
					const std::string node = args["node"].get<std::string>();
					base = node.empty() ? std::string() : ResolveNode(node);
					if (!node.empty() && base.empty()) { throw std::runtime_error("node not found: " + node); }
				}
				const std::string key = args.at("key").get<std::string>();
				ordered_json* owner = base.empty() ? &doc_ : FindNode(base);
				if (!owner) { throw std::runtime_error("no node selected"); }
				// "renderer/type" → renderer の中の type。途中のオブジェクトは無ければ作る
				std::string rest = key;
				while (rest.find('/') != std::string::npos) {
					const std::string part = rest.substr(0, rest.find('/'));
					rest = rest.substr(rest.find('/') + 1);
					ordered_json& next = (*owner)[part];
					if (!next.is_object()) { next = ordered_json::object(); }
					owner = &next;
				}
				const json& value = args.at("value");
				if (value.is_null()) { owner->erase(rest); } else { (*owner)[rest] = ordered_json::parse(value.dump()); }
				CommitIfChanged(true);
				ReparseIfChanged();
				return StateJson();
			});
		RemoteConsole::Register("effecteditor.add", "add a node after the selected one (or a child). args: {child?: bool}", [this](const json& args, uint64_t) -> Result {
			AddNode(args.value("child", false));
			ReparseIfChanged();
			return StateJson();
		});
		RemoteConsole::Register("effecteditor.remove", "delete the selected node (and its children)", [this](const json&, uint64_t) -> Result {
			DeleteNode();
			ReparseIfChanged();
			return StateJson();
		});
		RemoteConsole::Register("effecteditor.save", "save the open effect (scenes playing it reload it)", [this](const json&, uint64_t) -> Result {
			std::string error;
			if (!SaveNow(&error)) { throw std::runtime_error(error); }
			return StateJson();
		});
		RemoteConsole::Register("effecteditor.undo", "undo in the effect editor", [this](const json&, uint64_t) -> Result { Undo(); ReparseIfChanged(); return StateJson(); });
		RemoteConsole::Register("effecteditor.redo", "redo in the effect editor", [this](const json&, uint64_t) -> Result { Redo(); ReparseIfChanged(); return StateJson(); });
		RemoteConsole::Register("effecteditor.time", "jump to a frame in the preview (pauses). args: {frames}", [this](const json& args, uint64_t) -> Result {
			playing_ = false;
			Rebuild(args.at("frames").get<float>());
			return StateJson();
		});
		RemoteConsole::Register("effecteditor.play", "play or pause the preview. args: {on?: bool, restart?: bool, loop?: bool, motion?: 0|1|2}", [this](const json& args, uint64_t) -> Result {
			if (args.contains("loop")) { loop_ = args["loop"].get<bool>(); }
			if (args.contains("motion")) { motion_ = (std::clamp)(args["motion"].get<int>(), 0, 2); Rebuild(0.0f); }
			if (args.value("restart", false)) { Rebuild(0.0f); }
			playing_ = args.value("on", true);
			return StateJson();
		});
		RemoteConsole::Register("effecteditor.camera", "the preview camera and background. args: {yaw?, pitch?, distance?, target?: [x,y,z], background?: 0-1, grid?: bool, inspectorScroll?: pixels}", [this](const json& args, uint64_t) -> Result {
			view_.yawDegrees = args.value("yaw", view_.yawDegrees);
			view_.pitchDegrees = args.value("pitch", view_.pitchDegrees);
			view_.distance = args.value("distance", view_.distance);
			background_ = args.value("background", background_);
			inspectorScroll_ = args.value("inspectorScroll", -1.0f);
			grid_ = args.value("grid", grid_);
			if (args.contains("target")) { const json& t = args["target"]; view_.target = { t.at(0).get<float>(), t.at(1).get<float>(), t.at(2).get<float>() }; }
			return StateJson();
		});
		RemoteConsole::Register("effecteditor.capture", "write the preview image (after the finish: bloom and tonemap) to a PNG. args: {path}", [this](const json& args, uint64_t requestId) -> Result {
			if (!visible_ || path_.empty()) { throw std::runtime_error("the Effect Editor is not open"); }
			const std::string path = args.at("path").get<std::string>();
			capturePath_ = std::filesystem::path(std::u8string(path.begin(), path.end())).wstring();
			captureRequest_ = requestId;
			return std::nullopt; // 次に描いたときに答える
		});
		RemoteConsole::Register("effecteditor.hide", "hide or show a node in the preview. args: {node, hidden: bool}", [this](const json& args, uint64_t) -> Result {
			const std::string path = ResolveNode(args.at("node").get<std::string>());
			if (path.empty()) { throw std::runtime_error("node not found"); }
			if (args.value("hidden", true)) { hidden_.insert(path); } else { hidden_.erase(path); }
			return StateJson();
		});
	}
}
#else
// ImGui の無い構成（Development・Release）では作らない（DataDrivenGame が作らない）。リンクのための空の物だけ
#include "EffectAsset.h"
#include "EffectInstance.h"
namespace EwanEngine {

	//=============================================================================
	// 空の物（ImGui の無い構成）
	//=============================================================================


	// ===== 今のエディタ（いつも無い） =====
	EffectEditor* EffectEditor::Active() { return nullptr; }

	// ===== 窓に触っているか（いつも触っていない） =====
	bool EffectEditor::HasFocus() { return false; }

	// ===== 作る =====
	EffectEditor::EffectEditor() = default;

	// ===== 壊す =====
	EffectEditor::~EffectEditor() = default;

	// ===== プレビューを進める（何もしない） =====
	void EffectEditor::Update() {}

	// ===== プレビューを描く（何もしない） =====
	void EffectEditor::Draw() {}

	// ===== 窓を描く（何もしない） =====
	void EffectEditor::DrawImGui() {}

	// ===== メニューバーの Effect（何もしない） =====
	void EffectEditor::DrawMainMenu() {}

	// ===== 開くのを頼む（何もしない） =====
	void EffectEditor::RequestOpen(const std::string&) {}

	// ===== 保存の確認をしてから実行する（確かめる物が無いのですぐ） =====
	void EffectEditor::RunAfterSaveCheck(std::function<void()> action) { action(); }
}
#endif
