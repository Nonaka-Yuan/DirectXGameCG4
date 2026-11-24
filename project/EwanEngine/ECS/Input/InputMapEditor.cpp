#include "InputMapEditor.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <set>
#include <stdexcept>

#include "InputMapLibrary.h"
#include "ECS/EditorView.h"
#include "Base/Logger.h"
#include "Debug/RemoteConsole.h"
#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

namespace fs = std::filesystem;
using nlohmann::json;

namespace EwanEngine {

	//=============================================================================
	// 内部の道具
	//=============================================================================

	namespace {
		/// <summary>押して決めるときに読むパッドの番号（PlayerInput の既定と同じ）</summary>
		constexpr int kPad = 0;
		/// <summary>押して決めるのを待つ秒（過ぎたらやめる。Escape でやめないのは、Escape も割り当てられるように）</summary>
		constexpr float kCaptureSeconds = 5.0f;
		/// <summary>上下左右の4つの名前（part の 0〜3）</summary>
		constexpr std::array<const char*, 4> kPartNames = { "上", "下", "左", "右" };
		/// <summary>載せる窓口の命令の名前（壊すときにこの表を回して外す）</summary>
		constexpr std::array<const char*, 3> kCommandNames = { "inputmap.editor", "inputmap.editor.state", "inputmap.capture" };

		// ===== 割り当ての中の1つを取る =====
		/// <summary>part が -1 なら割り当て1つぶん（control）、0〜3 なら上下左右の1つ。const でも書き換えでも使えるよう template にする</summary>
		template <class Binding>
		auto& PartOf(Binding& binding, int part) {
			switch (part) {
			case 0: return binding.up;
			case 1: return binding.down;
			case 2: return binding.left;
			case 3: return binding.right;
			default: return binding.control;
			}
		}

		// ===== 押して決めるときにスティックを拾うか =====
		/// <summary>2軸の1つぶんはスティックだけ（ReadAxis2 は1つぶんならスティックしか読まない）。ほかはスティック以外</summary>
		bool WantsStick(const InputActionDef& def, int part) { return part < 0 && def.type == InputActionType::Axis2; }

		// ===== 2つ以上の操作に入っている物 =====
		/// <summary>名前 → それを使っている操作の名前。同じ操作の中で重なっているのは数えない</summary>
		std::map<std::string, std::vector<std::string>> FindShared(const InputMap& map) {
			std::map<std::string, std::vector<std::string>> users;
			for (const InputActionDef& def : map.GetActions()) {
				std::set<std::string> mine; // 同じ操作の中では1回だけ数える
				for (const InputBinding& binding : def.bindings) {
					for (int part = -1; part < 4; ++part) {
						const InputControl& control = PartOf(binding, part);
						if (control.IsValid()) { mine.insert(ControlName(control)); }
					}
				}
				for (const std::string& name : mine) { users[name].push_back(def.name); }
			}
			// std::erase_if は map からも条件に合う要素を全部取り除く（C++20）
			std::erase_if(users, [](const auto& item) { return item.second.size() < 2; });
			return users;
		}

		// ===== UTF-8 の文字とパス =====
		fs::path ToPath(const std::string& utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); }
		std::string ToUtf8(const fs::path& path) {
			const std::u8string text = path.generic_u8string(); // 区切りは / にそろえる
			return std::string(text.begin(), text.end());
		}

		// ===== ファイルに文字があるか =====
		bool FileContains(const fs::path& path, const std::string& text) {
			std::ifstream file(path, std::ios::binary);
			// istreambuf_iterator はファイルを1文字ずつ読む。始まりと終わりの2つで挟むと、全部を string にできる
			const std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
			return content.find(text) != std::string::npos;
		}

		// ===== 新しいファイルの名前を確かめる =====
		/// <summary>問題が無ければ空</summary>
		std::string ValidateFileName(const std::string& name) {
			if (name.empty()) { return "名前を入れてください"; }
			for (char c : name) {
				if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_') { return "使えるのは A-Z a-z 0-9 _ だけです"; }
			}
			if (fs::exists(ToPath(std::string(InputMapLibrary::kDirectory) + "/" + name + ".json"))) { return "同じ名前のファイルがあります"; }
			return {};
		}
	}

	//=============================================================================
	// 作る・壊す
	//=============================================================================


	// ===== 作る（窓口の命令を載せる） =====
	InputMapEditor::InputMapEditor() {
		// --- 出す・開く ---
		RemoteConsole::Register("inputmap.editor", "show or hide the Input Map Editor (Debug) and open a file. args: {visible?: true, file?: \"resources/input/default.json\"}",
			[this](const json& args, uint64_t) -> std::optional<json> {
				Show(args.value("visible", true));
				if (args.contains("file")) {
					const std::string file = args["file"].get<std::string>();
					if (!InputMapLibrary::IsEditablePath(file) || !fs::exists(ToPath(file))) { throw std::runtime_error("no input map: " + file); }
					Open(file);
				}
				return StateJson();
			});

		// --- 今の様子 ---
		RemoteConsole::Register("inputmap.editor.state", "what the Input Map Editor is editing, and whether it is waiting for a key (and blocking the game input)",
			[this](const json&, uint64_t) -> std::optional<json> { return StateJson(); });

		// --- 押して決める ---
		RemoteConsole::Register("inputmap.capture",
			"in the Input Map Editor: wait for a key or pad button for an action (like clicking a binding), or decide it at once with control (no OS keys). "
			"args: {action, binding?: index (none = add), part?: 0-3 (up, down, left, right of four keys), control?: \"Key.K\", cancel?: true}",
			[this](const json& args, uint64_t) -> std::optional<json> {
				if (args.value("cancel", false)) {
					CancelCapture();
					return StateJson();
				}
				const std::string name = args.at("action").get<std::string>();
				const int action = map_.FindIndex(name);
				if (action < 0) { throw std::runtime_error("no action " + name + " in " + path_); }
				const int binding = args.value("binding", -1);
				const int part = args.value("part", -1);
				const auto& bindings = map_.GetActions()[action].bindings;
				if (binding >= static_cast<int>(bindings.size()) || part < -1 || part > 3) { throw std::runtime_error("binding or part is out of range"); }
				if (binding >= 0 && bindings[binding].isComposite != (part >= 0)) { throw std::runtime_error("part (0-3) is only for four-key bindings"); }

				if (args.contains("control")) {
					const std::string controlName = args["control"].get<std::string>();
					const InputControl control = FindControl(controlName);
					if (!control.IsValid()) { throw std::runtime_error("unknown control: " + controlName); }
					ApplyControl(action, binding, part, control);
				} else {
					StartCapture(action, binding, part, false);
				}
				return StateJson();
			});
	}

	// ===== 壊す（窓口の命令を外す） =====
	InputMapEditor::~InputMapEditor() {
		for (const char* name : kCommandNames) { RemoteConsole::Unregister(name); }
		// 待っている途中で壊れても、ゲームへの入力を止めたままにしない
		EditorView::SetCapturingInput(false);
	}

	//=============================================================================
	// 出す・開く・保存
	//=============================================================================


	// ===== 窓を出す・隠す =====
	void InputMapEditor::Show(bool visible) {
		if (visible && !visible_) {
			files_ = InputMapLibrary::ListFiles();
			if (path_.empty() && !files_.empty()) {
				// 初めは default.json（無ければ一覧の最初）
				const std::string defaultPath = std::string(InputMapLibrary::kDirectory) + "/default.json";
				const auto it = std::find(files_.begin(), files_.end(), defaultPath);
				Open(it != files_.end() ? *it : files_.front());
			}
		}
		if (!visible) { CancelCapture(); }
		visible_ = visible;
	}

	// ===== ファイルを開く =====
	void InputMapEditor::Open(const std::string& path) {
		// 前のファイルの直しかけは、移る前に保存する
		if (changed_) {
			changed_ = false;
			Commit();
		}
		CancelCapture();
		path_ = path;
		source_ = InputMapLibrary::Get(path);
		readable_ = source_ != nullptr;
		map_ = source_ ? *source_ : InputMap{};
		selected_ = map_.GetActions().empty() ? -1 : 0;
		usagesOf_.clear();
		usages_.clear();
		renameError_.clear();
	}

	// ===== 外で書き換わった表を写し直す =====
	void InputMapEditor::SyncFromLibrary() {
		// こちらで直している・待っている間は写さない（直しかけを消さない。保存すれば外の変更より後になる）
		if (path_.empty() || changed_ || capture_.phase != Capture::Phase::None) { return; }
		std::shared_ptr<InputMap> now = InputMapLibrary::Get(path_);
		if (now == source_) { return; }
		source_ = std::move(now);
		readable_ = source_ != nullptr;
		map_ = source_ ? *source_ : InputMap{};
		if (selected_ >= static_cast<int>(map_.GetActions().size())) { selected_ = map_.GetActions().empty() ? -1 : 0; }
	}

	// ===== 写しを保存する =====
	void InputMapEditor::Commit() {
		// 読めないファイルは書かない（空の表で上書きして、手で書いた中身を消さないように）
		if (path_.empty() || !readable_) { return; }
		std::string error;
		if (!InputMapLibrary::Save(path_, map_, &error)) {
			ReportProblem("[Input] " + error + "\n");
			return;
		}
		// 保存した表を Library が配るので、それを元として覚える（自分の保存で写し直さないように）
		source_ = InputMapLibrary::Get(path_);
	}

	// ===== 新しいファイルを作る =====
	bool InputMapEditor::CreateMapFile(const std::string& name) {
		const std::string path = std::string(InputMapLibrary::kDirectory) + "/" + name + ".json";
		// 今のファイルを写して作る（ゲームごと・シーンごとに少し違う割り当てを作ることが多いため）
		std::string error;
		if (!InputMapLibrary::Save(path, readable_ ? map_ : InputMap{}, &error)) {
			newFileError_ = error;
			return false;
		}
		files_ = InputMapLibrary::ListFiles();
		Open(path);
		return true;
	}
	
	//=============================================================================
	// 編集
	//=============================================================================


	// ===== 操作を足す（空いている名前で） =====
	void InputMapEditor::AddAction() {
		std::string name = "Action";
		for (int n = 2; map_.FindIndex(name) >= 0; ++n) { name = "Action" + std::to_string(n); }
		InputActionDef def;
		def.name = name;
		map_.EditActions().push_back(def);
		selected_ = static_cast<int>(map_.GetActions().size()) - 1;
		renameError_.clear();
		changed_ = true;
	}

	// ===== 操作を消す =====
	void InputMapEditor::RemoveAction(int index) {
		auto& actions = map_.EditActions();
		if (index < 0 || index >= static_cast<int>(actions.size())) { return; }
		CancelCapture();
		actions.erase(actions.begin() + index);
		selected_ = -1;
		changed_ = true;
	}

	// ===== 名前を変える =====
	bool InputMapEditor::RenameAction(int index, const std::string& name) {
		auto& actions = map_.EditActions();
		if (index < 0 || index >= static_cast<int>(actions.size())) { return false; }
		if (name.empty()) {
			renameError_ = "名前が空です";
			return false;
		}
		const int other = map_.FindIndex(name);
		if (other >= 0 && other != index) {
			renameError_ = name + " はもうあります";
			return false;
		}
		actions[index].name = name;
		renameError_.clear();
		changed_ = true;
		return true;
	}

	// ===== 決めた物を写しに入れる =====
	int InputMapEditor::ApplyControl(int action, int binding, int part, const InputControl& control) {
		auto& actions = map_.EditActions();
		if (action < 0 || action >= static_cast<int>(actions.size())) { return -1; }
		auto& bindings = actions[action].bindings;
		if (binding < 0 || binding >= static_cast<int>(bindings.size())) {
			// 新しい割り当て（part があれば上下左右の4つの形で、その向きだけ入れる）
			InputBinding added;
			added.isComposite = part >= 0;
			bindings.push_back(added);
			binding = static_cast<int>(bindings.size()) - 1;
		}
		PartOf(bindings[binding], part) = control;
		changed_ = true;
		return binding;
	}

	//=============================================================================
	// 押して決める
	//=============================================================================


	// ===== 待ち始める =====
	void InputMapEditor::StartCapture(int action, int binding, int part, bool chain) {
		capture_ = {};
		capture_.phase = Capture::Phase::Waiting;
		capture_.action = action;
		capture_.binding = binding;
		capture_.part = part;
		capture_.chain = chain;
		capture_.secondsLeft = kCaptureSeconds;
		// この後の更新から、ゲームへの入力を止める
		EditorView::SetCapturingInput(true);
	}

	// ===== やめる =====
	void InputMapEditor::CancelCapture() {
		capture_ = {};
		EditorView::SetCapturingInput(false);
	}

	// ===== 毎フレームの押して決める =====
	void InputMapEditor::UpdateCapture(float deltaSeconds) {
		// --- 待っている: 押し始めた物を拾う ---
		if (capture_.phase == Capture::Phase::Waiting) {
			const auto& actions = map_.GetActions();
			if (capture_.action < 0 || capture_.action >= static_cast<int>(actions.size())) {
				CancelCapture();
				return;
			}
			const bool sticks = WantsStick(actions[capture_.action], capture_.part);
			const std::string name = FindTriggeredControl(kPad, sticks);
			if (!name.empty()) {
				capture_.decided = FindControl(name);
				capture_.binding = ApplyControl(capture_.action, capture_.binding, capture_.part, capture_.decided);
				capture_.phase = Capture::Phase::Releasing;
			} else if ((capture_.secondsLeft -= deltaSeconds) <= 0.0f) {
				CancelCapture();
			}
			return;
		}

		// --- 決めた: 離すまでゲームへ渡さない ---
		if (capture_.phase == Capture::Phase::Releasing) {
			InputBinding held;
			held.control = capture_.decided;
			if (ReadButton(held, kPad)) { return; }
			const Capture done = capture_;
			CancelCapture();
			// 「+ 上下左右（4つ）」は、離したら次の向きへ
			if (done.chain && done.part >= 0 && done.part < 3) { StartCapture(done.action, done.binding, done.part + 1, true); }
		}
	}

	//=============================================================================
	// 調べる
	//=============================================================================


	// ===== 名前を使っている所を探す =====
	void InputMapEditor::FindUsages(const std::string& name) {
		usagesOf_ = name;
		usages_.clear();
		// 名前は "Jump" のように引用符で書かれる（JSON の値・C# の文字）。引用符ごと探すと Jump2 などを拾わない
		const std::string needle = "\"" + name + "\"";
		auto scan = [&](const char* root, const char* extension, std::initializer_list<const char*> skipFolders) {
			std::error_code ec;
			// recursive_directory_iterator は下のフォルダまで1つずつ回る。increment(ec) は投げずに進む
			for (auto it = fs::recursive_directory_iterator(ToPath(root), ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
				std::error_code entryError;
				if (it->is_directory(entryError)) {
					const std::string folder = ToUtf8(it->path().filename());
					for (const char* skip : skipFolders) {
						// disable_recursion_pending は、このフォルダの中へは入らないようにする
						if (folder == skip) { it.disable_recursion_pending(); }
					}
					continue;
				}
				if (it->path().extension() == extension && FileContains(it->path(), needle)) { usages_.push_back(ToUtf8(it->path())); }
			}
			};
		// 割り当ての表そのもの（resources/input）と、C# のビルドの出力は見ない
		scan("resources", ".json", { "input" });
		scan("scripts", ".cs", { "bin", "obj" });
	}

	// ===== 窓口の答え =====
	json InputMapEditor::StateJson() const {
		static constexpr std::array<const char*, 3> kPhases = { "none", "waiting", "releasing" };
		json actions = json::array();
		for (const InputActionDef& def : map_.GetActions()) { actions.push_back(def.name); }
		return json{
			{ "visible", visible_ },
			{ "file", path_ },
			{ "readable", readable_ },
			{ "actions", actions },
			{ "selected", selected_ },
			{ "unsaved", changed_ },
			{ "capture", {
				{ "phase", kPhases[static_cast<int>(capture_.phase)] },
				{ "action", capture_.action },
				{ "binding", capture_.binding },
				{ "part", capture_.part },
			} },
			{ "gameInputBlocked", EditorView::IsCapturingInput() },
		};
	}

#ifdef USE_IMGUI
	//=============================================================================
	// エディタ（ImGui）
	//=============================================================================


	namespace {
		const ImVec4 kWarnColor(1.0f, 0.55f, 0.45f, 1.0f);
		const ImVec4 kCaptureColor(1.0f, 0.85f, 0.35f, 1.0f);
		const ImVec4 kSharedColor(1.0f, 0.7f, 0.35f, 1.0f);
	}

	// ===== メニューバーの Game =====
	void InputMapEditor::DrawMainMenu() {
		// 同じ名前の BeginMenu は ImGui がまとめるので、Game Flow Editor と同じ Game の下に並ぶ
		if (!ImGui::BeginMenu("Game")) { return; }
		if (ImGui::MenuItem("Input Map Editor", nullptr, visible_)) { Show(!visible_); }
		ImGui::SetItemTooltip("キーとパッドの割り当て（resources/input/*.json）を直します");
		ImGui::EndMenu();
	}

	// ===== 窓 =====
	void InputMapEditor::DrawImGui() {
		// --- 押して決める・写し直す・保存（窓を閉じていても回す） ---
		UpdateCapture(ImGui::GetIO().DeltaTime);
		SyncFromLibrary();
		// 変えた値は、触り終わってから1回だけ保存する（文字を打っている間・ドラッグの間は書かない）
		if (changed_ && !ImGui::IsAnyItemActive() && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
			changed_ = false;
			Commit();
		}
		if (!visible_) { return; }

		// --- 帯・操作の一覧・選んだ操作の欄 ---
		shared_ = FindShared(map_);
		ImGui::SetNextWindowSize(ImVec2(960, 560), ImGuiCond_FirstUseEver);
		bool open = true;
		if (ImGui::Begin("Input Map Editor###InputMapEditor", &open)) {
			DrawToolbar();
			if (path_.empty()) {
				ImGui::TextWrapped("%s にファイルがありません。「新しいファイル...」で作ります。", InputMapLibrary::kDirectory);
			} else if (!readable_) {
				ImGui::TextColored(kWarnColor, "%s を読めません。JSON を直して保存すると、ここに出ます（ログの [Problem] を見てください）", path_.c_str());
			} else {
				ImGui::BeginChild("##actions", ImVec2(260.0f, 0.0f), ImGuiChildFlags_Borders);
				DrawActionList();
				ImGui::EndChild();
				ImGui::SameLine();
				ImGui::BeginChild("##fields", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders);
				if (selected_ >= 0 && selected_ < static_cast<int>(map_.GetActions().size())) {
					DrawActionFields(selected_);
				} else {
					ImGui::TextWrapped("左の一覧から操作を選んでください。ゲーム（C#）は操作の名前で読みます（Input(\"Jump\")）。");
				}
				ImGui::EndChild();
			}
		}
		ImGui::End();
		// 窓の外（いちばん上）で開く。OpenPopup と BeginPopupModal を同じ場所で呼ぶため
		DrawNewFilePopup();
		if (!open) { Show(false); }
	}

	// ===== 上の帯 =====
	void InputMapEditor::DrawToolbar() {
		// --- ファイルを選ぶ ---
		ImGui::SetNextItemWidth(320.0f);
		if (ImGui::BeginCombo("##file", path_.empty() ? "（ファイルが無い）" : path_.c_str())) {
			for (const std::string& file : files_) {
				if (ImGui::Selectable(file.c_str(), file == path_) && file != path_) { Open(file); }
			}
			ImGui::EndCombo();
		}
		ImGui::SetItemTooltip("どのファイルを使うかは、エンティティの InputCommand の map で決めます");
		ImGui::SameLine();
		if (ImGui::Button("新しいファイル...")) {
			newFileName_[0] = '\0';
			newFileError_.clear();
			openNewFile_ = true;
		}
		ImGui::SetItemTooltip("今のファイルを写して、%s/<名前>.json を作ります", InputMapLibrary::kDirectory);
		ImGui::SameLine();
		if (ImGui::Button("一覧を読み直す")) { files_ = InputMapLibrary::ListFiles(); }
		ImGui::TextDisabled("札を押してキーかパッドを押すと決まります（右クリック: 一覧から選ぶ）。変えるとすぐ保存し、再生中もすぐ効きます");
	}

	// ===== 操作の一覧 =====
	void InputMapEditor::DrawActionList() {
		const auto& actions = map_.GetActions();
		for (int i = 0; i < static_cast<int>(actions.size()); ++i) {
			const InputActionDef& def = actions[i];
			// 今押している操作は緑（割り当ての確かめ。パッドは 0 番）
			bool held = false;
			for (const InputBinding& binding : def.bindings) { held = held || ReadButton(binding, kPad); }
			const std::string label = def.name + (def.type == InputActionType::Axis2 ? "  [axis2]" : "  [button]") + "##action" + std::to_string(i);
			if (held) { ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.45f, 0.95f, 0.5f, 1.0f)); }
			if (ImGui::Selectable(label.c_str(), i == selected_)) {
				selected_ = i;
				renameError_.clear();
			}
			if (held) { ImGui::PopStyleColor(); }
		}
		if (actions.empty()) { ImGui::TextDisabled("（操作がありません）"); }
		ImGui::Spacing();
		if (ImGui::Button("+ 操作を足す")) { AddAction(); }
	}

	// ===== 選んだ操作の欄 =====
	void InputMapEditor::DrawActionFields(int index) {
		InputActionDef& def = map_.EditActions()[index];
		ImGui::PushID(index);

		// --- 名前 ---
		std::array<char, 64> buffer{};
		strncpy_s(buffer.data(), buffer.size(), def.name.c_str(), _TRUNCATE);
		ImGui::SetNextItemWidth(240.0f);
		if (ImGui::InputText("名前", buffer.data(), buffer.size(), ImGuiInputTextFlags_EnterReturnsTrue)) { RenameAction(index, buffer.data()); }
		ImGui::SetItemTooltip("Enter で決めます。C# の Input(\"...\") やシーンの action に書いた名前は書き換わりません（下の「使っている所」で確かめる）");
		if (!renameError_.empty()) { ImGui::TextColored(kWarnColor, "%s", renameError_.c_str()); }

		// --- 種類と猶予 ---
		int type = def.type == InputActionType::Axis2 ? 1 : 0;
		ImGui::SetNextItemWidth(240.0f);
		// Combo の項目は \0 で区切って並べる（文字の終わりの \0 と合わせて、最後は \0 が2つになる）
		if (ImGui::Combo("type", &type, "button（押す）\0axis2（2軸）\0")) {
			def.type = type == 1 ? InputActionType::Axis2 : InputActionType::Button;
			CancelCapture();
			changed_ = true;
		}
		ImGui::SetNextItemWidth(240.0f);
		if (ImGui::DragFloat("doubleTapSeconds", &def.doubleTapSeconds, 0.01f, 0.0f, 1.0f, "%.2f")) {
			def.doubleTapSeconds = (std::clamp)(def.doubleTapSeconds, 0.0f, 1.0f);
			changed_ = true;
		}
		ImGui::SetItemTooltip("この秒の間に2回でダブルタップ（人の手の速さなので、スローでも伸びない）。0 で数えない");

		// --- 割り当て ---
		ImGui::SeparatorText("割り当て");
		int removeBinding = -1;
		for (int b = 0; b < static_cast<int>(def.bindings.size()); ++b) {
			ImGui::PushID(b);
			const InputBinding& binding = def.bindings[b];
			if (binding.isComposite) {
				for (int part = 0; part < 4; ++part) {
					if (part > 0) { ImGui::SameLine(); }
					ImGui::AlignTextToFramePadding();
					ImGui::TextUnformatted(kPartNames[part]);
					ImGui::SameLine();
					DrawChip(index, b, part);
				}
			} else {
				DrawChip(index, b, -1);
				// 2軸の1つぶんはスティックしか読まれない（キーを入れても動かない）
				if (def.type == InputActionType::Axis2 && !IsAxisControl(binding.control)) {
					ImGui::SameLine();
					ImGui::TextColored(kWarnColor, "axis2 ではスティック・マウスの狙い・上下左右の4つだけが読まれます");
				}
			}
			ImGui::SameLine();
			if (ImGui::SmallButton("x")) { removeBinding = b; }
			ImGui::SetItemTooltip("この割り当てを外す");
			ImGui::PopID();
		}
		if (def.bindings.empty()) { ImGui::TextDisabled("（割り当てがありません。人は押せず、AI の SetInput だけで動きます）"); }
		// 回し終えてから消す（回している間に並びを変えない）
		if (removeBinding >= 0) {
			CancelCapture();
			def.bindings.erase(def.bindings.begin() + removeBinding);
			changed_ = true;
		}

		// --- 足す（押して決める） ---
		// 右クリック: 一覧から選んで足す（押して決めるでは拾わないマウスや、手元に無いパッドの物）。直前に置いたボタンに付く
		auto addFromList = [&](const char* popup, const char* title, bool axis) {
			if (!ImGui::BeginPopupContextItem(popup)) { return; }
			ImGui::TextDisabled("%s", title);
			for (const std::string& candidate : ControlNames()) {
				const InputControl c = FindControl(candidate);
				if (IsAxisControl(c) != axis) { continue; }
				if (ImGui::Selectable(candidate.c_str())) {
					CancelCapture();
					ApplyControl(index, -1, -1, c);
				}
			}
			ImGui::EndPopup();
			};
		if (def.type == InputActionType::Button) {
			if (ImGui::Button("+ キー / ボタン")) { StartCapture(index, -1, -1, false); }
			ImGui::SetItemTooltip("押してから、キーかパッドのボタン・トリガーを押します。右クリック: 一覧から足す（マウスのボタンはこちらから）");
			addFromList("##addbutton", "キー・パッド・マウスのボタン", false);
		} else {
			if (ImGui::Button("+ スティック")) { StartCapture(index, -1, -1, false); }
			ImGui::SetItemTooltip("押してから、スティックを大きく倒します。右クリック: 一覧から足す（マウスの狙い Mouse.Aim はこちらから）");
			addFromList("##addstick", "スティック・マウスの狙い", true);
			ImGui::SameLine();
			if (ImGui::Button("+ 上下左右（4つ）")) {
				InputBinding composite;
				composite.isComposite = true;
				def.bindings.push_back(composite);
				changed_ = true;
				StartCapture(index, static_cast<int>(def.bindings.size()) - 1, 0, true);
			}
			ImGui::SetItemTooltip("押してから、上 → 下 → 左 → 右 の順に押します（WASD・十字キー）");
		}

		// --- 待っている様子 ---
		if (capture_.phase != Capture::Phase::None && capture_.action == index) {
			if (capture_.phase == Capture::Phase::Waiting) {
				const std::string what = capture_.part >= 0 ? std::string("「") + kPartNames[capture_.part] + "」にするキーかボタン"
					: WantsStick(def, -1) ? std::string("スティック（大きく倒す）") : std::string("キーかパッドのボタン");
				ImGui::TextColored(kCaptureColor, "%s を押してください…（あと %.0f 秒。ゲームには渡しません）", what.c_str(), capture_.secondsLeft);
			} else {
				ImGui::TextColored(kCaptureColor, "%s に決めました。離すまでゲームには渡しません", ControlName(capture_.decided).c_str());
			}
			ImGui::SameLine();
			if (ImGui::SmallButton("やめる")) { CancelCapture(); }
		}

		// --- ほかの操作と重なっている物 ---
		bool sharedHeader = false;
		for (const auto& [control, users] : shared_) {
			if (std::find(users.begin(), users.end(), def.name) == users.end()) { continue; }
			if (!sharedHeader) {
				ImGui::SeparatorText("ほかの操作にも入っている");
				sharedHeader = true;
			}
			std::string others;
			for (const std::string& user : users) {
				if (user == def.name) { continue; }
				others += (others.empty() ? "" : "・") + user;
			}
			ImGui::TextColored(kSharedColor, "%s: %s", control.c_str(), others.c_str());
		}
		if (sharedHeader) { ImGui::TextDisabled("わざと重ねてもかまいません（同じキーで2つの操作が同時に立ちます）"); }

		// --- 使っている所 ---
		ImGui::SeparatorText("使っている所");
		if (ImGui::Button("探す")) { FindUsages(def.name); }
		ImGui::SetItemTooltip("resources の JSON（シーン・プレハブ・台本）と scripts の C# から \"%s\" を探します。名前を変える前後に", def.name.c_str());
		if (usagesOf_ == def.name) {
			if (usages_.empty()) { ImGui::TextDisabled("見つかりません"); }
			for (const std::string& file : usages_) { ImGui::BulletText("%s", file.c_str()); }
		}

		// --- 消す ---
		ImGui::Spacing();
		ImGui::Separator();
		const bool remove = ImGui::Button("この操作を消す");
		ImGui::SetItemTooltip("すぐ保存します（元に戻すは無いので、戻すなら git で）");
		ImGui::PopID();
		// 欄を描き終えてから消す（def は消すと指す先が無くなる）
		if (remove) { RemoveAction(index); }
	}

	// ===== 割り当ての札1つ =====
	void InputMapEditor::DrawChip(int action, int binding, int part) {
		const InputActionDef& def = map_.GetActions()[action];
		const InputControl& control = PartOf(def.bindings[binding], part);
		const std::string name = control.IsValid() ? ControlName(control) : std::string();
		const bool waiting = capture_.phase == Capture::Phase::Waiting && capture_.action == action
			&& capture_.binding == binding && capture_.part == part;

		// --- 色: 待っている = 黄・押している = 緑・ほかの操作にも入っている = 橙 ---
		InputBinding single;
		single.control = control;
		const bool held = control.IsValid() && ReadButton(single, kPad);
		const auto shared = name.empty() ? shared_.end() : shared_.find(name);
		const bool isShared = shared != shared_.end();
		int pushed = 0;
		if (waiting || held || isShared) {
			const ImVec4 color = waiting ? ImVec4(0.75f, 0.6f, 0.15f, 1.0f) : held ? ImVec4(0.2f, 0.6f, 0.3f, 1.0f) : ImVec4(0.7f, 0.4f, 0.15f, 1.0f);
			ImGui::PushStyleColor(ImGuiCol_Button, color);
			pushed = 1;
		}

		// --- 札（押すと押して決める） ---
		const std::string text = waiting ? std::string("押してください…") : name.empty() ? std::string("（なし）") : name;
		const std::string label = text + "##chip" + std::to_string(part);
		if (ImGui::Button(label.c_str(), ImVec2(part >= 0 ? 110.0f : 160.0f, 0.0f))) { StartCapture(action, binding, part, false); }
		ImGui::PopStyleColor(pushed);
		if (isShared) {
			std::string others;
			for (const std::string& user : shared->second) {
				if (user == def.name) { continue; }
				others += (others.empty() ? "" : "・") + user;
			}
			ImGui::SetItemTooltip("%s は %s にも入っています。右クリック: 一覧から選ぶ", name.c_str(), others.c_str());
		} else {
			ImGui::SetItemTooltip("押してから、キーかパッドを押すと決まります。右クリック: 一覧から選ぶ");
		}

		// --- 右クリック: 一覧から選ぶ ---
		const std::string popup = "##chipMenu" + std::to_string(part);
		if (ImGui::BeginPopupContextItem(popup.c_str())) {
			const bool sticks = WantsStick(def, part);
			ImGui::TextDisabled("%s", sticks ? "スティック・マウスの狙い" : "キー・パッド・マウスのボタン");
			for (const std::string& candidate : ControlNames()) {
				const InputControl c = FindControl(candidate);
				if (IsAxisControl(c) != sticks) { continue; }
				if (ImGui::Selectable(candidate.c_str(), candidate == name)) { ApplyControl(action, binding, part, c); }
			}
			ImGui::EndPopup();
		}
	}

	// ===== 新しいファイルの窓 =====
	void InputMapEditor::DrawNewFilePopup() {
		constexpr const char* kPopup = "新しい割り当てのファイル";
		if (openNewFile_) {
			ImGui::OpenPopup(kPopup);
			openNewFile_ = false;
		}
		if (!ImGui::BeginPopupModal(kPopup, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) { return; }
		if (ImGui::IsWindowAppearing()) { ImGui::SetKeyboardFocusHere(); }
		ImGui::Text("%s/<名前>.json を、今のファイル（%s）を写して作ります。", InputMapLibrary::kDirectory, path_.empty() ? "なし" : path_.c_str());
		ImGui::SetNextItemWidth(320.0f);
		const bool enter = ImGui::InputTextWithHint("##InputMapName", "名前（A-Z a-z 0-9 _）", newFileName_.data(), newFileName_.size(), ImGuiInputTextFlags_EnterReturnsTrue);
		const std::string problem = ValidateFileName(newFileName_.data());
		if (!problem.empty() && newFileName_[0] != '\0') { ImGui::TextColored(kWarnColor, "%s", problem.c_str()); }
		if (!newFileError_.empty()) { ImGui::TextColored(kWarnColor, "%s", newFileError_.c_str()); }
		ImGui::BeginDisabled(!problem.empty());
		if (ImGui::Button("作って開く", ImVec2(150.0f, 0.0f)) || (enter && problem.empty())) {
			if (CreateMapFile(newFileName_.data())) { ImGui::CloseCurrentPopup(); }
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("やめる", ImVec2(150.0f, 0.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) { ImGui::CloseCurrentPopup(); }
		ImGui::EndPopup();
	}
#else
	//=============================================================================
	// エディタ（ImGui が無い構成）
	//=============================================================================


	// ===== メニューバー（何もしない） =====
	void InputMapEditor::DrawMainMenu() {}

	// ===== 窓（何もしない） =====
	void InputMapEditor::DrawImGui() {}

	// ===== 窓の中身（呼ばれない） =====
	void InputMapEditor::DrawToolbar() {}
	void InputMapEditor::DrawActionList() {}
	void InputMapEditor::DrawActionFields(int) {}
	void InputMapEditor::DrawChip(int, int, int) {}
	void InputMapEditor::DrawNewFilePopup() {}
#endif
}