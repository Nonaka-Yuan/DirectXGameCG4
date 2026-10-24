#include "Text.h"
#include "2D/Font.h"
#include "2D/Sprite.h"
#include <algorithm>
#include <cmath>

using namespace MyMath;

namespace EwanEngine {

	namespace {
		/// <summary>UTF-8 から1字取り出して、i を次の字の頭へ進める。壊れたバイトは U+FFFD にする</summary>
		char32_t NextCodepoint(const std::string& text, size_t& i) {
			const unsigned char lead = static_cast<unsigned char>(text[i]);
			int length = 1;
			char32_t codepoint = 0xFFFD;
			if (lead < 0x80) {
				codepoint = lead;
			} else if ((lead >> 5) == 0x6) {
				length = 2;
				codepoint = lead & 0x1F;
			} else if ((lead >> 4) == 0xE) {
				length = 3;
				codepoint = lead & 0x0F;
			} else if ((lead >> 3) == 0x1E) {
				length = 4;
				codepoint = lead & 0x07;
			} else {
				++i;
				return 0xFFFD;
			}
			if (i + length > text.size()) {
				i = text.size();
				return 0xFFFD;
			}
			for (int k = 1; k < length; ++k) {
				const unsigned char next = static_cast<unsigned char>(text[i + k]);
				if ((next >> 6) != 0x2) {
					i += k;
					return 0xFFFD;
				}
				codepoint = (codepoint << 6) | (next & 0x3F);
			}
			i += length;
			return codepoint;
		}
	}

	Text::Text() = default;
	Text::~Text() = default;

	void Text::Layout() {
		placed_.clear();
		size_ = { 0.0f, 0.0f };
		if (!font_) {
			return;
		}

		// 1行ずつ並べて、行の幅を覚えておく（揃えは全部並べてから）
		struct Line {
			size_t first = 0;
			float width = 0.0f;
		};
		std::vector<Line> lines(1);
		const float lineAdvance = font_->GetLineHeight() * lineSpacing_;
		float penX = 0.0f;
		float baseline = font_->GetAscent();
		size_t i = 0;
		while (i < text_.size()) {
			const char32_t codepoint = NextCodepoint(text_, i);
			if (codepoint == U'\r') {
				continue;
			}
			if (codepoint == U'\n') {
				lines.back().width = (std::max)(0.0f, penX - letterSpacing_);
				lines.push_back({ placed_.size(), 0.0f });
				penX = 0.0f;
				baseline += lineAdvance;
				continue;
			}
			const Font::Glyph& glyph = font_->GetGlyph(codepoint);
			if (glyph.width > 0.0f) {
				placed_.push_back({
					{ penX + glyph.offsetX, baseline + glyph.offsetY },
					{ glyph.width, glyph.height },
					{ glyph.u, glyph.v },
					{ glyph.uSize, glyph.vSize },
				});
			}
			penX += glyph.advance + letterSpacing_;
		}
		lines.back().width = (std::max)(0.0f, penX - letterSpacing_);

		float width = 0.0f;
		for (const Line& line : lines) {
			width = (std::max)(width, line.width);
		}
		const float height = font_->GetAscent() + font_->GetDescent() + lineAdvance * static_cast<float>(lines.size() - 1);

		// 行を揃える
		if (align_ != Align::kLeft) {
			const float rate = align_ == Align::kCenter ? 0.5f : 1.0f;
			for (size_t l = 0; l < lines.size(); ++l) {
				const size_t end = l + 1 < lines.size() ? lines[l + 1].first : placed_.size();
				const float shift = (width - lines[l].width) * rate;
				for (size_t k = lines[l].first; k < end; ++k) {
					placed_[k].leftTop.x += shift;
				}
			}
		}

		size_ = { width * scale_, height * scale_ };
	}

	Sprite* Text::GetSprite(size_t index) {
		while (sprites_.size() <= index) {
			auto sprite = Sprite::Create(font_->GetTexture(), { 0.0f, 0.0f });
			// 位置を字の左上として扱う
			sprite->SetAnchorPoint({ 0.0f, 0.0f });
			sprites_.push_back(std::move(sprite));
		}
		return sprites_[index].get();
	}

	void Text::Update() {
		Layout();
		drawCount_ = 0;
		if (!font_) {
			return;
		}
		// 新しく描いた字を、描画より前に送っておく
		font_->Flush();

		const Vector2 origin = { position_.x - size_.x * anchor_.x, position_.y - size_.y * anchor_.y };

		auto place = [&](const Vector2& offset, const Vector4& color) {
			for (const Placed& placed : placed_) {
				Sprite* sprite = GetSprite(drawCount_++);
				Vector2 leftTop = { origin.x + offset.x + placed.leftTop.x * scale_, origin.y + offset.y + placed.leftTop.y * scale_ };
				// 等倍ならピクセルの格子に合わせる（字がにじまないように）
				if (scale_ == 1.0f) {
					leftTop = { std::round(leftTop.x), std::round(leftTop.y) };
				}
				sprite->SetPosition(leftTop);
				sprite->SetSize({ placed.size.x * scale_, placed.size.y * scale_ });
				sprite->SetTexBase(placed.uv);
				sprite->SetTexSize(placed.uvSize);
				sprite->SetColor(color);
				sprite->Update();
			}
		};

		if (shadowColor_.w > 0.0f) {
			place(shadowOffset_, { shadowColor_.x, shadowColor_.y, shadowColor_.z, shadowColor_.w * color_.w });
		}
		place({ 0.0f, 0.0f }, color_);
	}

	void Text::Draw() {
		if (!font_) {
			return;
		}
		const uint32_t texture = font_->GetTexture();
		for (size_t i = 0; i < drawCount_; ++i) {
			sprites_[i]->Draw(texture);
		}
	}
}
