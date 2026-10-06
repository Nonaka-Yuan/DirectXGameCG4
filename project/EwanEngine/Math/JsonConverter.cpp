#include "JsonConverter.h"

namespace EwanEngine {
    
    MyMath::Vector3 ReadVector3(const nlohmann::json& json, const char* key, const MyMath::Vector3& defaultValue) {
        if (!json.contains(key) || !json.at(key).is_array() || json.at(key).size() != 3) {
            return defaultValue;
        }
        return {
            json.at(key).at(0).get<float>(),
            json.at(key).at(1).get<float>(),
            json.at(key).at(2).get<float>()
        };
    }
    nlohmann::json WriteVector3(const MyMath::Vector3& value) {
        return nlohmann::json::array({ value.x, value.y, value.z });
    }
}