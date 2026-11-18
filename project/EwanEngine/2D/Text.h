#pragma once
#include <memory>
#include <string>
#include <vector>

#include "Math/MyMath.h"

namespace EwanEngine {

	class Font;
	class Sprite;

	/// <summary>
	/// 画面に出す文字列。`Font` の字を Sprite で並べて描きます。座標は描画先のピクセル（1920x1080 なら左上が (0, 0)）。
	/// </summary>
	/// <remarks>
	/// 使い方は Sprite と同じです。毎フレーム `Update` で並べ、`Sprite::PreDraw` と `PostDraw` の間で `Draw` を呼びます。
	///
	/// - 文字列は UTF-8 です（日本語も可）。"\n" で改行します。
	/// - 位置は文字列全体の基準点です。基準点は `SetAnchor` で、(0, 0) が左上・(0.5, 0.5) が真ん中です（既定は左上）。
	/// - 影をつけると、同じ字を少しずらして下に描きます（明るい背景の上でも読めるように）。
	/// - Font は借りるだけです。Text より長く生かしておいてください。
	/// </remarks>
	class Text {
	public:
		/// <summary>行の揃え方（複数行のとき、各行を文字列全体の幅のどこに寄せるか）</summary>
		enum class Align {
			kLeft,
			kCenter,
			kRight,
		};

		// --- 作る・壊す ---
		Text();
		~Text();
		Text(const Text&) = delete;
		Text& operator=(const Text&) = delete;

		// --- 中身と見た目の設定 ---
		/// <summary>使うフォント。nullptr なら何も出しません</summary>
		void SetFont(Font* font) { font_ = font; }
		Font* GetFont() const { return font_; }

		void SetText(const std::string& utf8) { text_ = utf8; }
		const std::string& GetText() const { return text_; }

		void SetPosition(const MyMath::Vector2& position) { position_ = position; }
		const MyMath::Vector2& GetPosition() const { return position_; }

		/// <summary>文字列全体のどこを位置に合わせるか（0〜1）</summary>
		void SetAnchor(const MyMath::Vector2& anchor) { anchor_ = anchor; }

		/// <summary>拡大率。1 でフォントを作ったときの大きさ</summary>
		void SetScale(float scale) { scale_ = scale; }
		float GetScale() const { return scale_; }

		void SetColor(const MyMath::Vector4& color) { color_ = color; }
		const MyMath::Vector4& GetColor() const { return color_; }

		void SetAlign(Align align) { align_ = align; }

		/// <summary>字と字の間に足す幅（ピクセル。拡大前）</summary>
		void SetLetterSpacing(float spacing) { letterSpacing_ = spacing; }

		/// <summary>行の送りの倍率（1 でフォントの行の高さ）</summary>
		void SetLineSpacing(float spacing) { lineSpacing_ = spacing; }

		/// <summary>影。offset はずらす量（ピクセル）。色の A が 0 なら影を描きません</summary>
		void SetShadow(const MyMath::Vector2& offset, const MyMath::Vector4& color) {
			shadowOffset_ = offset;
			shadowColor_ = color;
		}

		/// <summary>文字列全体の大きさ（拡大後のピクセル）。Update の後で正しい値になります</summary>
		const MyMath::Vector2& GetSize() const { return size_; }

		// --- 更新・描画 ---
		/// <summary>字を並べ直します。新しい字があればフォントに描かせて送ります（描画より前に呼んでください）</summary>
		void Update();

		/// <summary>描きます。Sprite::PreDraw と PostDraw の間で呼んでください</summary>
		void Draw();

	private:
		/// <summary>並べた字1つ（拡大前、文字列の左上が原点）</summary>
		struct Placed {
			MyMath::Vector2 leftTop;
			MyMath::Vector2 size;
			MyMath::Vector2 uv;
			MyMath::Vector2 uvSize;
		};

		/// <summary>字を並べて placed_ と size_ を作る</summary>
		void Layout();

		/// <summary>index 番目の Sprite（足りなければ作る）</summary>
		Sprite* GetSprite(size_t index);

		// --- 設定の値 ---
		Font* font_ = nullptr;
		std::string text_;
		MyMath::Vector2 position_ = { 0.0f, 0.0f };
		MyMath::Vector2 anchor_ = { 0.0f, 0.0f };
		float scale_ = 1.0f;
		MyMath::Vector4 color_ = { 1.0f, 1.0f, 1.0f, 1.0f };
		Align align_ = Align::kLeft;
		float letterSpacing_ = 0.0f;
		float lineSpacing_ = 1.0f;
		MyMath::Vector2 shadowOffset_ = { 0.0f, 0.0f };
		MyMath::Vector4 shadowColor_ = { 0.0f, 0.0f, 0.0f, 0.0f };

		// --- 並べた結果 ---
		std::vector<Placed> placed_;
		MyMath::Vector2 size_ = { 0.0f, 0.0f };

		/// <summary>字ごとの Sprite。使い回して、足りなくなったら増やす</summary>
		std::vector<std::unique_ptr<Sprite>> sprites_;
		/// <summary>今回描く Sprite の数（影を含む）</summary>
		size_t drawCount_ = 0;
	};
}
