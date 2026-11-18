#pragma once
#include "externals/nlohmann/json.hpp"

#include "Math/MyMath.h"

namespace EwanEngine {
	MyMath::Vector3 ReadVector3(const nlohmann::json& json, const char* key, const MyMath::Vector3& defaultValue);
	nlohmann::json WriteVector3(const MyMath::Vector3& value);
}

