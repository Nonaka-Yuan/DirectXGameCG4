#include "GameFonts.h"

using namespace EwanEngine;

namespace {
	constexpr const char* kFontPath = "resources/fonts/NotoSansJP-VF.ttf";
	/// <summary>Medium（可変フォントの太さ 500）</summary>
	constexpr int kWeight = 500;
}

void GameFonts::Load() {
	// 大きい字は種類が少ない（ロゴ・見出しの英字だけ）ので、置き場は小さめでよい
	title = Font::Load(kFontPath, 200.0f, kWeight, 1024);
	heading = Font::Load(kFontPath, 140.0f, kWeight, 1024);
	menu = Font::Load(kFontPath, 60.0f, kWeight);
	caption = Font::Load(kFontPath, 34.0f, kWeight);
}
