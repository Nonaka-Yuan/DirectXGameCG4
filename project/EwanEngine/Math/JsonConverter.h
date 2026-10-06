#pragma once
#include "Math/MyMath.h"
#include "externals/nlohmann/json.hpp"

namespace EwanEngine {
	MyMath::Vector3 ReadVector3(const nlohmann::json& json, const char* key, const MyMath::Vector3& defaultValue);
	nlohmann::json WriteVector3(const MyMath::Vector3& value);
}

