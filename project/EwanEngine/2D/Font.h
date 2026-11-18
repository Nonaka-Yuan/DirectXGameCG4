#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <wrl.h>

struct IDWriteFactory5;
struct IDWriteFontFace;

namespace EwanEngine {

	/// <summary>
	/// フォント1つ（ファイル・太さ・大きさの組）。字を1つずつ描いて、1枚のテクスチャ（字の置き場）に並べて持ちます。
	/// </summary>
	/// <remarks>
	/// 画面に出すのは `Text` です。Font は字の形を用意するだけです。
	///
	/// - 字は**初めて使われたときに描きます**（日本語のように字の数が多くても、使う字だけで済むように）。
	///   描いた字はテクスチャへの転送を待つので、`Text::Update` が `Flush` を呼んで送ります。
	/// - 描くのは Windows の DirectWrite です。**可変フォント（NotoSansJP-VF.ttf など）は太さで名前付きの形を選べます**
	///   （500 = Medium、700 = Bold）。
	/// - 字は作ったときの大きさ（pixelSize）で描きます。`Text` で拡大すると少しぼやけるので、
	///   大きく出したい字は大きさを変えて別の Font を作ってください。
	/// - 置き場がいっぱいになったら、それ以降の新しい字は出ません（ログに出します）。
	/// </remarks>
	class Font {
	public:
		// --- 字1つの寸法 ---
		/// <summary>描いた字1つ。置き場の中の位置と、並べるときの寸法（ピクセル）</summary>
		struct Glyph {
			/// <summary>置き場の中の左上と大きさ（0〜1）</summary>
			float u = 0.0f;
			float v = 0.0f;
			float uSize = 0.0f;
			float vSize = 0.0f;
			/// <summary>絵の大きさ。空白なら0</summary>
			float width = 0.0f;
			float height = 0.0f;
			/// <summary>ペン位置（ベースライン上）から絵の左上まで。上は負</summary>
			float offsetX = 0.0f;
			float offsetY = 0.0f;
			/// <summary>次の字までの送り幅</summary>
			float advance = 0.0f;
		};

		// --- 読み込み・作る・壊す ---
		/// <summary>
		/// フォントファイルを読みます。読めなければ nullptr（理由はログに出します）。
		/// </summary>
		/// <param name="path">.ttf / .otf のパス</param>
		/// <param name="pixelSize">字の大きさ（1em のピクセル数）</param>
		/// <param name="weight">太さ。400 = Regular、500 = Medium、700 = Bold。近いものが選ばれます</param>
		/// <param name="atlasSize">置き場の一辺（ピクセル）。0 なら字の大きさから決めます</param>
		static std::unique_ptr<Font> Load(const std::string& path, float pixelSize, int weight = 400, uint32_t atlasSize = 0);

		/// <summary>Load の中でだけ作れるようにする鍵（make_unique から呼べるよう、作る関数は public に置く）</summary>
		class Key {
			friend class Font;
			Key() = default;
		};
		explicit Font(Key);
		~Font();
		Font(const Font&) = delete;
		Font& operator=(const Font&) = delete;

		// --- 字を引く・送る ---
		/// <summary>字の形。まだ描いていなければここで描きます。フォントに無い字は豆腐（□）になります</summary>
		const Glyph& GetGlyph(char32_t codepoint);

		/// <summary>描いた字がまだ送られていなければ、テクスチャへ送ります。**その字を使う描画より前に呼んでください**</summary>
		void Flush();

		// --- 値を見る ---
		/// <summary>字の置き場のテクスチャ</summary>
		uint32_t GetTexture() const { return texture_; }

		float GetPixelSize() const { return pixelSize_; }
		/// <summary>ベースラインから上の高さ</summary>
		float GetAscent() const { return ascent_; }
		/// <summary>ベースラインから下の深さ（正の値）</summary>
		float GetDescent() const { return descent_; }
		/// <summary>行の送り（上の行のベースラインから次の行のベースラインまで）</summary>
		float GetLineHeight() const { return ascent_ + descent_ + lineGap_; }

	private:
		/// <summary>字を描いて置き場に置く。置けなければ空の字</summary>
		Glyph Rasterize(char32_t codepoint);

		// --- DirectWrite ---
		Microsoft::WRL::ComPtr<IDWriteFactory5> factory_;
		Microsoft::WRL::ComPtr<IDWriteFontFace> face_;

		// --- 寸法 ---
		float pixelSize_ = 0.0f;
		/// <summary>フォントの設計単位からピクセルへの倍率</summary>
		float designScale_ = 0.0f;
		float ascent_ = 0.0f;
		float descent_ = 0.0f;
		float lineGap_ = 0.0f;

		// --- 描いた字と置き場 ---
		std::unordered_map<char32_t, Glyph> glyphs_;

		/// <summary>置き場のピクセル（RGBA。色は白で、字の濃さを A に入れる）</summary>
		std::vector<uint8_t> atlas_;
		uint32_t atlasSize_ = 0;
		uint32_t texture_ = 0;
		/// <summary>描いたがまだ送っていない字がある</summary>
		bool isDirty_ = false;
		/// <summary>置き場がいっぱいだとログに出したか（1回だけ出す）</summary>
		bool hasReportedFull_ = false;

		// 置き場には段ごとに左から詰めていく
		uint32_t penX_ = 0;
		uint32_t penY_ = 0;
		uint32_t rowHeight_ = 0;
	};
}
