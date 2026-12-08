# UI の文字を拡大してもフォントを作り直さない（手順書）

2026-12-09 に作った手順書。まだ入れていない（今後やること。直下の CLAUDE.md の「これから」に1行）。
今はゲーム側で避けている（Sandbox の `ready_pulse` は拡大をやめて、跳ねる・明るさにした）。

## 何が起きているか（調べた結果）
- 必殺技が初めて溜まったとき、右の「Y 必殺技」を UI の動きで 1 → 1.18 倍にふくらませたら、溜まった直後の 10 フレームが約 300 ms 余計にかかった（2 回目からは出ない。Release でも同じ）。
- 原因は **UI の文字が「画面での実際の字の大きさ（整数のピクセル）」ごとにフォントを作る**こと（`UISystem::GetFont`）。68 の字を 1.18 倍まで動かすと 69〜80 の 12 通りの大きさを通り、フォントが 12 個できた（窓口の `stats` の `texturesGame` が 8 → 20）。
- 1 個作るたびに `Font::Load` が:
  1. DirectWrite でフォントファイルを開き直し、フォント集を作り直す（可変フォントの Noto Sans JP は大きい）
  2. 64 px を超えると 2048×2048×4 = 16 MB の字の置き場を確保して埋める
  3. GPU にテクスチャを作って送る（字を足すたびに 16 MB をまるごと送り直す。`Font::Flush`）
- 作ったフォントはシーンを出るまで捨てない（`UISystem::fonts_`）。今回の 12 個で CPU と GPU のメモリをそれぞれ約 190 MB 使い続けた。
- 同じことは **UI パネル（Debug）の拡大**でも起きる（パネルの倍率を変えるたびに字の大きさが変わる）。
- `UIStates.cpp` の値の表には「字の大きさは、つなぐと大きさごとにフォントができるので切り替えだけ（大きくするなら UIRect.scale で）」と書いてあるが、`UIRect.scale` も同じ道を通っていた。

## 直し方（2つ。1 だけでも効く。2 は 1 の後に）
1. **フォントを作る倍率を段に丸める**: UIRect の拡大（`nodeScale`）を √2 ずつの段（…0.71・1・1.41・2…）に上へ丸めた倍率でフォントを作り、端数は `Text::SetScale` で字の絵ごと縮める。1 → 1.18 倍の動きでは 1 倍と 1.41 倍の 2 個だけになる。上へ丸める（大きく作って縮める）ので、にじまない。等倍（1 倍）は今までどおりぴったりの大きさで作る。
2. **フォントを作る処理を軽くする**: DirectWrite のフォントの形（`IDWriteFontFace`）を「ファイル × 太さ」ごとに1つにして使い回す（ファイルを開き直さない）。

まだやらないこと（測ってから決める）: 使わなくなったフォントを捨てる（古い順に）・大きい字の置き場を小さく始めて、いっぱいになったら広げる。

---

## 1. フォントを作る倍率を段に丸める

### 変えるファイル
- `project/EwanEngine/ECS/UI/UISystem.cpp`

### ① 段に丸める関数を足す
無名の名前空間（`ResolveFont` のあるところ）の最後に足す。

```cpp
		// ===== 字の拡大を、フォントを作る段に丸める =====
		/// <summary>
		/// UIRect の拡大を √2 ずつの段（…0.71・1・1.41・2…）に上へ丸める。フォントはこの倍率で作り、端数は字の絵ごと縮める。
		/// 動きで拡大しても、字の大きさごとにフォント（と 16 MB の置き場）を作らないため。上へ丸めるのは、大きく作って縮めるとにじまないから。
		/// </summary>
		float FontScaleStep(float scale) {
			// 等倍は今までどおり（ぴったりの大きさで作る。ほとんどの文字はここ）
			if (scale <= 0.0f || (std::abs)(scale - 1.0f) < 1e-3f) { return 1.0f; }
			// log2 を2倍すると √2 の段の番号になる。小さすぎる段（1/4 より小さい）は 1/4 にまとめる
			const float step = (std::max)(-4.0f, std::ceil(std::log2(scale) * 2.0f - 1e-4f));
			return std::exp2(step * 0.5f);
		}
```

`<cmath>` が include されていなければ、標準ライブラリの include の所に足す（`std::log2`・`std::exp2`・`std::ceil`）。

### ② 描くときに使う（`UISystem::DrawTo` の文字の所）
今のコード:

```cpp
			if (const LabelComponent* label = item.entity->Get<LabelComponent>(); label && item.proxy->text) {
				// フォントはこの倍率での字の大きさのもの（UI パネルで拡大しても、UIRect の拡大でも、にじまない）
				const float textScale = scale * (std::abs)(item.nodeScale.y);
				Font* font = GetFont(label->font, label->weight, (shown ? shown->fontSize : label->fontSize) * textScale);
				if (!font) { continue; }
				Text& text = *item.proxy->text;
				text.SetFont(font);
```

を、こう置き換える:

```cpp
			if (const LabelComponent* label = item.entity->Get<LabelComponent>(); label && item.proxy->text) {
				// フォントは「画面（パネル）の倍率 × 段に丸めた UIRect の拡大」での字の大きさで作り、端数は字の絵ごと縮める
				// （UIRect の拡大を動きで動かしても、大きさごとにフォントを作らない。FontScaleStep）
				const float nodeScale = (std::abs)(item.nodeScale.y);
				const float fontScale = FontScaleStep(nodeScale);
				const float textScale = scale * nodeScale;
				Font* font = GetFont(label->font, label->weight, (shown ? shown->fontSize : label->fontSize) * scale * fontScale);
				if (!font) { continue; }
				Text& text = *item.proxy->text;
				text.SetFont(font);
				text.SetScale(nodeScale / fontScale);
```

- `textScale` は影のずれ（`SetShadow`）にまだ使っているので残す（値は前と同じ）。
- `SetScale` は毎回呼ぶ（Text は使い回しなので、前の値が残らないように）。等倍のときは 1 になり、`Text::Update` は今までどおりピクセルの格子に合わせる。

### ③ コメントと文書を直す
- `ECS/UI/UIStates.cpp` の `kAll` の `FontSize` の行のコメント: 「大きくするなら UIRect.scale で（フォントは段に丸めて作るので、動かしても増えない）」に。
- `docs/design/ui.md` の 46 行目あたり（`scale` の説明）と 59・64 行目（フォントの作り方）: 「UIRect の拡大は √2 ずつの段に丸めてフォントを作り、端数は字の絵ごと縮める（`FontScaleStep`）。字の大きさ（`fontSize`）を毎フレーム変えると増えるのは今までどおり」に。
- `docs/design/ui_editor.md` の 120 行目（`Label.fontSize` の行）: 同じ趣旨を1文。
- `docs/history.md` に1行。直下の CLAUDE.md の「これから」の 1 の行を消す（2 が残っていれば 2 だけに）。
- ゲーム側: 直したら、`Games/Sandbox/resources/ui/motions/ready_pulse.uimotion.json` を拡大の動き（`UIRect.scale` を 1 → 1.18 → 1）に戻してよい（ユーザーに聞く）。

---

## 2. フォントの形を使い回す（ファイルを開き直さない）

### 変えるファイル
- `project/EwanEngine/2D/Font.cpp`

### ① 使い回す入れ物を足す
無名の名前空間（`ChooseAtlasSize` のあるところ）に足す。

```cpp
		// ===== 開いたフォントの形を覚えておく =====
		/// <summary>DirectWrite の工場と、「ファイル × 太さ」ごとのフォントの形。大きさ違いのフォントを作るたびにファイルを開き直さないため</summary>
		struct FaceCache {
			Microsoft::WRL::ComPtr<IDWriteFactory5> factory;
			std::map<std::string, Microsoft::WRL::ComPtr<IDWriteFontFace>> faces; // キーは "パス|太さ"
		};

		FaceCache& Faces() {
			static FaceCache cache; // 一度作ったら、プログラムが終わるまで持つ（形は CPU の物で、GPU は使っていない）
			return cache;
		}
```

`<map>` が include されていなければ足す。

### ② `Font::Load` の頭（工場を作る〜`CreateFontFace`）を置き換える
今の「`DWriteCreateFactory` から `matched->CreateFontFace(&font->face_)` の失敗の確認まで」を、こう置き換える:

```cpp
		// --- DirectWrite を用意する（工場は1つを使い回す） ---
		FaceCache& cache = Faces();
		if (!cache.factory) {
			HRESULT hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory5), reinterpret_cast<IUnknown**>(cache.factory.GetAddressOf()));
			if (FAILED(hr)) {
				LogFailure(path, "DirectWrite (IDWriteFactory5) is not available");
				return nullptr;
			}
		}
		font->factory_ = cache.factory;

		// --- 前に開いた「ファイル × 太さ」なら、その形を使う ---
		const std::string faceKey = path + "|" + std::to_string(weight);
		if (auto found = cache.faces.find(faceKey); found != cache.faces.end()) {
			font->face_ = found->second;
		} else {
			// ここから下は今までの「ファイルを開いてフォントの形を選ぶ」をそのまま（factory_ は cache.factory を指している）
			// ……（GetFullPathNameW 〜 matched->CreateFontFace(&font->face_) と失敗の確認）……
			cache.faces.emplace(faceKey, font->face_);
		}
```

- 「……」の所には、今のコードの `GetFullPathNameW` から `CreateFontFace` の失敗の確認までを、そのまま移す（中の `font->factory_->` はそのままでよい）。
- 失敗したときは覚えない（`emplace` は成功したときだけ通る）。

### ③ 確かめるときの注意
- 終わるとき（`quit`・ウィンドウを閉じる）に落ちないこと。形は static の中で持つので、プログラムの最後に放される。起動テストの終了コードで見る。
- ファイルを書き換えて読み直す仕組みはフォントには無いので、使い回しで古い形が残る問題は今は無い。

---

## 確かめ方
1. ビルド（3つの構成。CI と同じ）:
   ```
   "C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe" project\DirectXGameCG.slnx /t:EwanEditor /p:Configuration=Debug /p:Platform=x64 /m /v:minimal
   ```
   Development・Release も同じく。
2. 測る（1 の効き目）: `ready_pulse` を拡大の動きに一時的に戻し、`AL4_2_battle` を Development で開いて、窓口で:
   ```
   node project/tools/ewan/ewanctl.mjs entity.set '{"name":"player","component":"TwinBeam","value":{"charge":600}}'
   node project/tools/ewan/ewanctl.mjs frame.wait '{"frames":30}'
   node project/tools/ewan/ewanctl.mjs stats
   ```
   `texturesGame` の増え方が 12 → 1 になること（1.41 倍のフォント1個）。溜まった直後の `frame.wait {"frames":10}` にかかる時間が、溜まる前と同じくらいになること。
3. 見た目: 拡大の途中の字がにじまない・ずれないこと（`screenshot`）。UI パネルで拡大しても字が崩れないこと（`screenshot {"editor": true}`）。
4. 自動テスト（Debug・Development）: `EwanEditor.exe -game Sandbox -test resources/tests`。UI の台本（`ui_*`）が通ること。
5. 起動テスト: `EwanEditor.exe -game Sandbox -smoke -frames 120 -screenshot logs/smoke.png` の終了コード 0。
