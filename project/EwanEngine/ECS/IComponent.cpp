#include "IComponent.h"

#include "JsonInspector.h"

namespace EwanEngine {

	//=============================================================================
	// エディタ（ImGui）
	//=============================================================================


	// ===== Inspector の欄（既定は JSON から自動で作る） =====
	void IComponent::Inspect() {
		nlohmann::json data = Save();
		if (InspectJson(data)) {
			Load(data);
		}
	}
}
