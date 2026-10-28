#include "IComponent.h"
#include "JsonInspector.h"

namespace EwanEngine {

	void IComponent::Inspect() {
		nlohmann::json data = Save();
		if (InspectJson(data)) {
			Load(data);
		}
	}
}
