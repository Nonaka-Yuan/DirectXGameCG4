#pragma once
#include <array>
#include <cstdint>
#include <string>

/// エディタのパネルどうしのドラッグ＆ドロップで運ぶもの（ImGui の payload）。ImGui の有無に依存しない形だけ。
///
/// - エンティティ: Hierarchy の木から。Hierarchy（親を変える）・Assets（プレハブとして書き出す）が受ける。
/// - アセット: Assets から。Hierarchy（置く）・Inspector の文字の欄（model / texture / font / prefab などに入れる）が受ける。

namespace EwanEngine::EditorDragDrop {

	inline constexpr const char* kEntity = "EW_ENTITY";
	inline constexpr const char* kAsset = "EW_ASSET";

	enum class AssetKind : int32_t { Prefab, Model, Texture, Font, Scene, Effect, Sound, Script };

	/// <summary>アセット1つ。`reference` は JSON の欄にそのまま書ける値（"Coin"・"engine:cube"・"resources/ui/x.png" など）</summary>
	struct AssetPayload {
		AssetKind kind = AssetKind::Prefab;
		std::array<char, 260> reference{}; // 終わりに 0 を置いた文字（ImGui が中身をそのまま写すので std::string にしない）
	};

	const char* ToString(AssetKind kind);

#ifdef USE_IMGUI
	/// <summary>
	/// 直前に描いた欄にアセットが落とされたら、その `reference` を `value` に入れて true（Inspector の文字の欄が呼ぶ）
	/// </summary>
	bool AcceptAssetInto(std::string& value);
#endif
}
