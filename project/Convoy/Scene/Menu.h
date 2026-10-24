#pragma once
#include "EwanEngine.h"
#include <memory>
#include <string>
#include <vector>

/// <summary>
/// 縦に並んだ選択肢（タイトル・結果の画面で使う）。上下で選んで、決定で選んだ番号を返す。
/// </summary>
/// <remarks>
/// 操作はキーボード（W/S・↑↓で選ぶ、J・Space・Enter で決定）とパッド（十字・左スティックで選ぶ、A・START で決定）。
/// 選んでいる項目は黄色くなり、左に ▶ が出る。
/// </remarks>
class Menu {
public:
	/// <param name="center">1つめの項目の中心（ピクセル）</param>
	/// <param name="spacing">項目の間隔（ピクセル）</param>
	void Initialize(EwanEngine::Font* font, const std::vector<std::string>& items, const MyMath::Vector2& center, float spacing);

	/// <summary>入力を見る。決定したらその番号、まだなら -1。acceptsInput が false なら何も受けない</summary>
	int Update(bool acceptsInput);

	/// <summary>全体の濃さ（0〜1）。出てくるときのフェードに使う</summary>
	void SetAlpha(float alpha) { alpha_ = alpha; }

	/// <summary>Sprite::PreDraw と PostDraw の間で呼ぶ</summary>
	void Draw();

private:
	std::vector<std::unique_ptr<EwanEngine::Text>> items_;
	EwanEngine::Text cursor_;
	int selected_ = 0;
	float alpha_ = 1.0f;
	/// <summary>選んでいる項目の光り（脈打つ）</summary>
	int timer_ = 0;
	/// <summary>前のフレームでスティックを上下に倒していたか（倒した瞬間だけ1つ動かす）</summary>
	int previousStick_ = 0;
};
