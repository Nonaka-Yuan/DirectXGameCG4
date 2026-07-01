#pragma once
#include "EwanEngine.h"
#include <map>
#include "externals/nlohmann/json.hpp"
#include <variant>

class GlobalVariables {
	// 項目
	using Item = std::variant<int32_t, float, MyMath::Vector3, bool>;

	// グループ
	using Group = std::map<std::string, Item>;

	// 全データ
	std::map<std::string, Group> datas_;

public:
	static GlobalVariables* GetInstance();

	void CreateGroup(const std::string& groupName);

	// 値のセット(int)
	void SetValue(const std::string& groupName, const std::string& key, int32_t value);
	// 値のセット(float)
	void SetValue(const std::string& groupName, const std::string& key, float value);
	// 値のセット(Vector3)
	void SetValue(const std::string& groupName, const std::string& key, const MyMath::Vector3& value);
	// 値のセット(bool)
	void SetValue(const std::string& groupName, const std::string& key, bool boolean);

	// 項目の追加(int)
	void AddItem(const std::string& groupName, const std::string& key, int32_t value);
	// 項目の追加(float)
	void AddItem(const std::string& groupName, const std::string& key, float value);
	// 項目の追加(Vector3)
	void AddItem(const std::string& groupName, const std::string& key, const MyMath::Vector3& value);
	// 項目の追加(bool)
	void AddItem(const std::string& groupName, const std::string& key, bool boolean);

	void SetFile(const std::string& groupName);

	// 値の取得
	int32_t GetIntValue(const std::string& groupName, const std::string& key) const;
	float GetFloatValue(const std::string& groupName, const std::string& key) const;
	MyMath::Vector3 GetVector3Value(const std::string& groupName, const std::string& key) const;
	bool GetBoolValue(const std::string& groupName, const std::string& key) const;

	void LoadFiles();
	void LoadFile(const std::string& groupName);

	void Update();

private:
	GlobalVariables() = default;
	~GlobalVariables() = default;
	GlobalVariables(const GlobalVariables&) = delete;
	GlobalVariables& operator=(const GlobalVariables&) = delete;

	using json = nlohmann::json;

	const std::string kDirectoryPath = "Resources/GlobalVariables/";
};
