#include "SceneCatalog.h"
#include "Base/Logger.h"
#include <algorithm>
#include <filesystem>
#include <map>

namespace fs = std::filesystem;

namespace EwanEngine::SceneCatalog {

	namespace {
		/// <summary>UTF-8 の文字列 ⇔ パス（日本語のフォルダでも壊れないように char8_t を通す）</summary>
		fs::path ToPath(const std::string& utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); }
		std::string ToUtf8(const fs::path& path) {
			const std::u8string s = path.generic_u8string();
			return std::string(s.begin(), s.end());
		}

		std::string Lower(std::string s) {
			std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return s;
		}
	}

	std::vector<Entry> List() {
		std::vector<Entry> entries;
		std::error_code ec;
		const fs::path root = ToPath(kFolder);
		if (!fs::is_directory(root, ec)) { return entries; }
		for (const auto& file : fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec)) {
			if (!file.is_regular_file() || Lower(file.path().extension().string()) != ".json") { continue; }
			Entry entry;
			entry.name = ToUtf8(file.path().stem());
			entry.path = std::string(kFolder) + "/" + ToUtf8(fs::relative(file.path(), root, ec));
			const fs::path folder = fs::relative(file.path().parent_path(), root, ec);
			entry.group = (folder.empty() || folder == ".") ? std::string() : ToUtf8(folder);
			entries.push_back(std::move(entry));
		}

		std::map<std::string, int> counts;
		for (const Entry& e : entries) { ++counts[e.name]; }
		for (Entry& e : entries) { e.duplicate = counts[e.name] > 1; }

		std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
			return a.group != b.group ? a.group < b.group : a.name < b.name;
		});
		return entries;
	}

	std::optional<std::string> Find(const std::string& name, std::string* error) {
		std::optional<std::string> found;
		int count = 0;
		for (const Entry& e : List()) {
			if (e.name != name) { continue; }
			++count;
			if (!found) { found = e.path; }
		}
		if (count == 0) {
			if (error) { *error = "scene not found: " + name + " (no " + name + ".json under " + kFolder + ")"; }
			return std::nullopt;
		}
		if (count > 1) {
			if (error) { *error = "scene name used twice: " + name + " (rename one of the files under " + kFolder + ")"; }
			return std::nullopt;
		}
		return found;
	}

	std::optional<std::string> Resolve(const std::string& nameOrPath, std::string* error) {
		if (Lower(nameOrPath).ends_with(".json")) {
			std::error_code ec;
			if (fs::is_regular_file(ToPath(nameOrPath), ec)) { return nameOrPath; }
			if (error) { *error = "scene file not found: " + nameOrPath; }
			return std::nullopt;
		}
		return Find(nameOrPath, error);
	}

	std::string NameOf(const std::string& path) {
		return ToUtf8(ToPath(path).stem());
	}

	std::string ValidateNewName(const std::string& nameWithFolder) {
		if (nameWithFolder.empty()) { return "enter a name"; }
		for (unsigned char c : nameWithFolder) {
			if (!(std::isalnum(c) || c == '_' || c == '-' || c == '/')) { return "use only A-Z a-z 0-9 _ - (and / for a folder)"; }
		}
		if (nameWithFolder.front() == '/' || nameWithFolder.back() == '/' || nameWithFolder.find("//") != std::string::npos) {
			return "a folder or the name is empty";
		}
		const std::string name = NameOf(nameWithFolder + ".json");
		for (const Entry& e : List()) {
			if (e.name == name) { return "a scene named " + name + " already exists (" + e.path + ")"; }
		}
		return {};
	}

	std::string PathForNewName(const std::string& nameWithFolder) {
		return std::string(kFolder) + "/" + nameWithFolder + ".json";
	}

	void ReportDuplicates() {
		std::map<std::string, std::vector<std::string>> byName;
		for (const Entry& e : List()) {
			if (e.duplicate) { byName[e.name].push_back(e.path); }
		}
		for (const auto& [name, paths] : byName) {
			std::string list;
			for (const std::string& p : paths) { list += (list.empty() ? "" : ", ") + p; }
			ReportProblem("[Scene] the scene name \"" + name + "\" is used twice; neither can be opened by name: " + list + "\n");
		}
	}
}
