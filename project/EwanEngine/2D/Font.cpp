#include "Font.h"

#include <algorithm>
#include <array>
#include <cmath>

#include <dwrite_3.h>

#include "Base/Logger.h"
#include "Graphics/TextureManager.h"

#pragma comment(lib, "dwrite.lib")

using Microsoft::WRL::ComPtr;

namespace EwanEngine {

	//=============================================================================
	// 内部の道具
	//=============================================================================


	namespace {
		/// <summary>字と字の間の隙間（ピクセル）。拡大・縮小したときに隣の字がにじみ出ないように</summary>
		constexpr uint32_t kGlyphPadding = 2;

		// ===== 置き場の大きさを決める =====
		/// <summary>置き場を一辺いくつにするか（字の大きさから）</summary>
		uint32_t ChooseAtlasSize(float pixelSize) {
			// 1024 角で 64px の字がおよそ 250 字入る。大きい字（見出しなど）は字の数が少ないので、足りなければ呼ぶ側で指定する
			return pixelSize <= 64.0f ? 1024u : 2048u;
		}

		// ===== UTF-8 をワイド文字に直す =====
		std::wstring ToWide(const std::string& text) {
			if (text.empty()) {
				return std::wstring();
			}
			const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
			std::wstring result(size, L'\0');
			MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size);
			return result;
		}

		// ===== 読めなかった理由をログに出す =====
		void LogFailure(const std::string& path, const char* what) {
			Log("[Font] " + path + ": " + what + "\n");
		}
	}

	//=============================================================================
	// 読み込み・作る・壊す
	//=============================================================================


	// ===== フォントファイルを読む =====
	std::unique_ptr<Font> Font::Load(const std::string& path, float pixelSize, int weight, uint32_t atlasSize) {
		auto font = std::make_unique<Font>(Key{});

		// --- DirectWrite を用意する ---
		HRESULT hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory5), reinterpret_cast<IUnknown**>(font->factory_.GetAddressOf()));
		if (FAILED(hr)) {
			LogFailure(path, "DirectWrite (IDWriteFactory5) is not available");
			return nullptr;
		}

		// --- ファイルを開いてフォントの形を選ぶ ---
		// DirectWrite は相対パスを作業ディレクトリから引かないことがあるので、絶対パスにして渡す
		const std::wstring widePath = ToWide(path);
		std::array<wchar_t, MAX_PATH> fullPath{};
		if (GetFullPathNameW(widePath.c_str(), static_cast<DWORD>(fullPath.size()), fullPath.data(), nullptr) == 0) {
			LogFailure(path, "bad path");
			return nullptr;
		}

		ComPtr<IDWriteFontFile> file;
		hr = font->factory_->CreateFontFileReference(fullPath.data(), nullptr, &file);
		if (FAILED(hr)) {
			LogFailure(path, "file not found");
			return nullptr;
		}

		// ファイルを1つだけ持つフォント集を作る。可変フォントは名前付きの形（Thin〜Black）がそれぞれ1つのフォントとして入る
		ComPtr<IDWriteFontSetBuilder1> builder;
		ComPtr<IDWriteFontSet> fontSet;
		ComPtr<IDWriteFontCollection1> collection;
		if (FAILED(font->factory_->CreateFontSetBuilder(&builder)) ||
			FAILED(builder->AddFontFile(file.Get())) ||
			FAILED(builder->CreateFontSet(&fontSet)) ||
			FAILED(font->factory_->CreateFontCollectionFromFontSet(fontSet.Get(), &collection)) ||
			collection->GetFontFamilyCount() == 0) {
			LogFailure(path, "not a font file");
			return nullptr;
		}

		ComPtr<IDWriteFontFamily> family;
		ComPtr<IDWriteFont> matched;
		if (FAILED(collection->GetFontFamily(0, &family)) ||
			FAILED(family->GetFirstMatchingFont(static_cast<DWRITE_FONT_WEIGHT>(weight), DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &matched)) ||
			FAILED(matched->CreateFontFace(&font->face_))) {
			LogFailure(path, "no usable face");
			return nullptr;
		}

		// --- 寸法をピクセルに直す ---
		DWRITE_FONT_METRICS metrics{};
		font->face_->GetMetrics(&metrics);
		font->pixelSize_ = pixelSize;
		font->designScale_ = pixelSize / static_cast<float>(metrics.designUnitsPerEm);
		font->ascent_ = metrics.ascent * font->designScale_;
		font->descent_ = metrics.descent * font->designScale_;
		font->lineGap_ = metrics.lineGap * font->designScale_;

		// --- 字の置き場を作る ---
		// 置き場は透明な白で始める（色は Text の色をそのまま掛けたいので、RGB は白にして濃さを A に入れる）
		font->atlasSize_ = atlasSize != 0 ? atlasSize : ChooseAtlasSize(pixelSize);
		font->atlas_.resize(static_cast<size_t>(font->atlasSize_) * font->atlasSize_ * 4);
		for (size_t i = 0; i < font->atlas_.size(); i += 4) {
			font->atlas_[i + 0] = 255;
			font->atlas_[i + 1] = 255;
			font->atlas_[i + 2] = 255;
			font->atlas_[i + 3] = 0;
		}
		font->penX_ = kGlyphPadding;
		font->penY_ = kGlyphPadding;

		// 同じフォントを2つ作っても置き場が混ざらないように、作るたびに別の名前にする
		static uint32_t serial = 0;
		const std::string key = "font:" + path + "#" + std::to_string(static_cast<int>(pixelSize)) + "#" + std::to_string(weight) + "#" + std::to_string(serial++);
		font->texture_ = TextureManager::GetInstance()->CreateFromPixels(key, font->atlas_.data(), font->atlasSize_, font->atlasSize_);
		return font;
	}

	// ===== 作る（Load の中だけ） =====
	Font::Font(Key) {}

	// ===== 壊す =====
	Font::~Font() = default;

	//=============================================================================
	// 字を描く
	//=============================================================================


	// ===== 字の形を引く（無ければ描く） =====
	const Font::Glyph& Font::GetGlyph(char32_t codepoint) {
		auto it = glyphs_.find(codepoint);
		if (it != glyphs_.end()) {
			return it->second;
		}
		return glyphs_.emplace(codepoint, Rasterize(codepoint)).first->second;
	}

	// ===== 字を描いて置き場に置く =====
	Font::Glyph Font::Rasterize(char32_t codepoint) {
		Glyph glyph;

		// --- 字の番号と送り幅 ---
		const UINT32 codepoint32 = static_cast<UINT32>(codepoint);
		UINT16 index = 0;
		face_->GetGlyphIndices(&codepoint32, 1, &index);

		DWRITE_GLYPH_METRICS metrics{};
		face_->GetDesignGlyphMetrics(&index, 1, &metrics);
		glyph.advance = metrics.advanceWidth * designScale_;

		// --- DirectWrite で濃淡を描く ---
		// 1字だけの並びとして描く。濃淡（グレースケール）で、ピクセルの格子には合わせない（拡大縮小しても形が崩れないように）
		const FLOAT zeroAdvance = 0.0f;
		const DWRITE_GLYPH_OFFSET zeroOffset{};
		DWRITE_GLYPH_RUN run{};
		run.fontFace = face_.Get();
		run.fontEmSize = pixelSize_;
		run.glyphCount = 1;
		run.glyphIndices = &index;
		run.glyphAdvances = &zeroAdvance;
		run.glyphOffsets = &zeroOffset;

		ComPtr<IDWriteGlyphRunAnalysis> analysis;
		HRESULT hr = factory_->CreateGlyphRunAnalysis(&run, nullptr,
			DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC, DWRITE_MEASURING_MODE_NATURAL,
			DWRITE_GRID_FIT_MODE_DISABLED, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE,
			0.0f, 0.0f, &analysis);
		if (FAILED(hr)) {
			return glyph;
		}

		RECT bounds{};
		analysis->GetAlphaTextureBounds(DWRITE_TEXTURE_ALIASED_1x1, &bounds);
		const uint32_t width = static_cast<uint32_t>((std::max)(0L, bounds.right - bounds.left));
		const uint32_t height = static_cast<uint32_t>((std::max)(0L, bounds.bottom - bounds.top));
		// 空白は形が無い。送り幅だけ持つ
		if (width == 0 || height == 0) {
			return glyph;
		}

		// --- 置き場の空きを探す ---
		// 今の段に入らなければ次の段へ。段も無くなったら置けない
		if (penX_ + width + kGlyphPadding > atlasSize_) {
			penX_ = kGlyphPadding;
			penY_ += rowHeight_ + kGlyphPadding;
			rowHeight_ = 0;
		}
		if (penY_ + height + kGlyphPadding > atlasSize_) {
			if (!hasReportedFull_) {
				Log("[Font] atlas is full. Use a bigger atlasSize or a smaller pixelSize.\n");
				hasReportedFull_ = true;
			}
			return glyph;
		}

		// --- 濃さを置き場の A に写す ---
		std::vector<BYTE> coverage(static_cast<size_t>(width) * height);
		hr = analysis->CreateAlphaTexture(DWRITE_TEXTURE_ALIASED_1x1, &bounds, coverage.data(), static_cast<UINT32>(coverage.size()));
		if (FAILED(hr)) {
			return glyph;
		}

		for (uint32_t y = 0; y < height; ++y) {
			for (uint32_t x = 0; x < width; ++x) {
				const size_t dst = ((static_cast<size_t>(penY_) + y) * atlasSize_ + penX_ + x) * 4;
				atlas_[dst + 3] = coverage[static_cast<size_t>(y) * width + x];
			}
		}

		// --- 置き場の中の位置を覚えて、ペンを進める ---
		const float atlas = static_cast<float>(atlasSize_);
		glyph.u = penX_ / atlas;
		glyph.v = penY_ / atlas;
		glyph.uSize = width / atlas;
		glyph.vSize = height / atlas;
		glyph.width = static_cast<float>(width);
		glyph.height = static_cast<float>(height);
		glyph.offsetX = static_cast<float>(bounds.left);
		glyph.offsetY = static_cast<float>(bounds.top);

		penX_ += width + kGlyphPadding;
		rowHeight_ = (std::max)(rowHeight_, height);
		isDirty_ = true;
		return glyph;
	}

	// ===== 描いた字をテクスチャへ送る =====
	void Font::Flush() {
		if (!isDirty_) {
			return;
		}
		TextureManager::GetInstance()->UpdatePixels(texture_, atlas_.data());
		isDirty_ = false;
	}
}
