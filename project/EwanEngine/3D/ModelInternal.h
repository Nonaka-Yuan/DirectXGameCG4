#pragma once
#include "Model.h"
#include <string>
#include <unordered_map>

// Model を分けたファイルどうしで共有する、外には見せないもの

namespace EwanEngine::detail {
	/// <summary>パス → 解析済みのモデル。キーは作業ディレクトリからの相対パスなので、ゲームを替えたら必ず空にする</summary>
	std::unordered_map<std::string, ModelData>& ModelDataCache();
}