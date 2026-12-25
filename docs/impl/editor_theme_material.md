# エディタの見た目を Material Design 3 風にする（`EditorTheme`）

エディタ（ImGui）の色と形を、Material Design 3（MUI や Android の元になっているデザインの決まり）の暗い配色に寄せる。
今の ImGui の既定（青のアクセント・四角い角）にも Engine パネルから戻せるようにし、選んだ方を `imgui.ini` に覚える。
**エンジンの C++ だけ**。ゲームの絵・ゲームの UI は変わらない（Debug の構成のエディタだけ）。

## 作る物
- Engine パネルの「エディタ」の下に **見た目**（`Dark` / `Material`）。既定は `Material`。
- `imgui.ini` の `[EwanEditor][Settings]` に `Theme=Material` の1行（文字の大きさと同じ所）。

---

## 何を・なぜ（設計の要点）

### 1. 色は「役割の名前」で持つ（Material の color role）
Material Design 3 は色を「紫」「灰色」ではなく**役割**で呼ぶ。`primary`（アクセント）・`surface`（地）・`onSurface`（地の上の文字）・`outlineVariant`（弱い線）など。
ImGui の 60 個ほどの色（`ImGuiCol_*`）に直接数字を書くと、あとで色を変えるときに全部を見直すことになる。そこで

- **役割の色を十数個だけ定数にする**（`kPrimary = 0xD0BCFF` など）
- ImGui の色は**その役割から割り当てる**（`ImGuiCol_CheckMark = kPrimary`）

とする。アクセントを青や緑にしたくなったら、[Material Theme Builder](https://material-foundation.github.io/material-theme-builder/) で種の色を選び、出てきた Dark の値（`#D0BCFF` の形）を定数へ写すだけで全体が変わる。今の値は Material 3 の既定（種の色 `#6750A4`）の Dark。

### 2. 乗せた・押した色は計算で作る（状態の層）
Material では、マウスを乗せた・押したときの色を別に選ばず、**下地の上に文字の色を薄く重ねて**作る（乗せる 8%・押す 12%）。
これを関数 `Layer(下地, 文字の色, 割合)` にしておけば、`FrameBgHovered` などを1つずつ選ばなくてよく、色を変えても乗せた色が自動で付いてくる。

### 3. 重なりは影ではなく「地の明るさ」で見せる
Material 3 の暗い配色は、手前の物ほど地を明るくする（`surfaceContainerLowest` → `Low` → … → `Highest`）。ImGui は影を描かないので相性がよい。

| 奥から | 役割 | ImGui で使う所 |
|---|---|---|
| いちばん奥 | `surfaceContainerLowest` | タブの帯・空いたドック |
| パネルの地 | `surfaceContainerLow` | パネル（`WindowBg`）・選んだタブ（地とつなげて見せる） |
| 浮いた物 | `surfaceContainer` | メニューの帯・ポップアップ |
| 入力欄 | `surfaceContainerHighest` | Drag・チェック・文字の入力 |

### 4. ボタンは「ふつう」と「押している・オン」をはっきり分ける
ギズモの切り替え（移動・回転…）や UI エディタのボタンは、**オンの印に `ImGuiCol_ButtonActive` の色を借りている**（`SceneEditorGizmo.cpp`・`UIComponents.cpp`）。そこで

- ふつうのボタン `Button` = `secondaryContainer`（落ち着いた色の付いた地。Material の「tonal button」）
- 押している・オン `ButtonActive` = `primaryContainer`（アクセントの地）

と離しておく。ここを近い色にすると、ギズモがどれを選んでいるか分からなくなる。

### 5. 切り替えは「次のフレームの頭」で行う
スタイルを丸ごと入れ替えるとき、ちょうど `PushStyleColor` / `PushStyleVar` の途中だと、後の `Pop` が**前の見た目の値を書き戻してしまう**。
Engine パネルのコンボはフレームの途中で呼ばれるので、`SetTheme` は覚えるだけにして、`ImGuiManager::Begin()`（`ImGui::NewFrame()` の前。何も Push していない）で入れ替える。

### 6. 入れ替えは既定のスタイルから作り直す
Material → Dark に戻したときに角丸や余白が残らないよう、毎回 `ImGuiStyle`（既定の値）から作り直す。
ただし**文字の大きさ（`FontSizeBase`）と拡大（`FontScaleMain`・`FontScaleDpi`）は引き継ぐ**。前者はエディタの設定、後者はモニターの DPI が決めた物で、見た目とは関係ないため。

### 7. ファイルを分ける（`Debug/EditorTheme`）
色の割り当ては 100 行を超えるので、`ImGuiManager.cpp`（SRV の枠・フォント・ini）とは分ける。
- `EditorTheme`: 見た目の種類と、スタイルの作り方（色・形）だけ。設定は持たない。
- `ImGuiManager`: 今どれを選んでいるかを持ち、`imgui.ini` に読み書きする（文字の大きさと同じ）。

---

## 手順 1. `Debug/EditorTheme.h` と `.cpp` を足す

### 1-a. プロジェクトに足す
Visual Studio のソリューションエクスプローラーで **EwanEngine → Debug のフィルター**を右クリック → 追加 → 新しい項目。
場所を `project\EwanEngine\Debug\` にして `EditorTheme.h` と `EditorTheme.cpp` を作る（VS が `.vcxproj` と `.vcxproj.filters` の両方に足す）。

手で足すときは次のとおり（UTF-8 BOM・CRLF）。

**`project/EwanEngine/EwanEngine.vcxproj`** の `<ClCompile Include="Debug\ImGuiManager.cpp" />` の次の行:
```xml
    <ClCompile Include="Debug\EditorTheme.cpp" />
```
`<ClInclude Include="Debug\ImGuiManager.h" />` の次の行:
```xml
    <ClInclude Include="Debug\EditorTheme.h" />
```
**`project/EwanEngine/EwanEngine.vcxproj.filters`** の `Debug\ImGuiManager.cpp` の塊の次:
```xml
    <ClCompile Include="Debug\EditorTheme.cpp">
      <Filter>Debug</Filter>
    </ClCompile>
```
`Debug\ImGuiManager.h` の塊の次:
```xml
    <ClInclude Include="Debug\EditorTheme.h">
      <Filter>Debug</Filter>
    </ClInclude>
```

### 1-b. `project/EwanEngine/Debug/EditorTheme.h`（新しいファイル。全部）
```cpp
#pragma once
#include <array>

namespace EwanEngine {

	/// <summary>エディタ（ImGui）の見た目。imgui.ini に名前で覚える（ImGuiManager）</summary>
	enum class EditorTheme {
		Dark,     // ImGui の既定（青のアクセント・四角い角）
		Material, // Material Design 3 の暗い配色（紫のアクセント・角丸・広めの余白）
	};

	/// <summary>選べる見た目の全部（Engine パネルのコンボの並び）</summary>
	inline constexpr std::array<EditorTheme, 2> kAllEditorThemes = { EditorTheme::Dark, EditorTheme::Material };

	namespace EditorThemes {
		/// <summary>
		/// ImGui のスタイル（色・角丸・余白・線）を丸ごと入れ替える。文字の大きさと拡大はそのまま。
		/// Push の途中で呼ぶと Pop が前の値を書き戻すので、フレームの頭（NewFrame の前）で呼ぶ
		/// </summary>
		void Apply(EditorTheme theme);

		/// <summary>imgui.ini と画面に出す名前（"Dark" / "Material"）</summary>
		const char* ToName(EditorTheme theme);

		/// <summary>名前から引く。知らない名前なら false を返し、out は変えない</summary>
		bool FromName(const char* name, EditorTheme& out);
	}
} // namespace EwanEngine
```

### 1-c. `project/EwanEngine/Debug/EditorTheme.cpp`（新しいファイル。全部）
```cpp
#include "EditorTheme.h"

#include <cstdint>
#include <cstring>

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

namespace EwanEngine {

#ifdef USE_IMGUI
	namespace {
		//=============================================================================
		// 色の道具
		//=============================================================================


		// ===== 16進の色（0xRRGGBB）を ImVec4 に =====
		// Material Theme Builder が出す "#D0BCFF" を、そのまま 0xD0BCFF と書けるように
		ImVec4 Hex(uint32_t rgb, float alpha = 1.0f) {
			return ImVec4(
				static_cast<float>((rgb >> 16) & 0xFF) / 255.0f,
				static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
				static_cast<float>(rgb & 0xFF) / 255.0f,
				alpha);
		}

		// ===== 状態の層を重ねる =====
		// Material の「状態の層」: 乗せた・押した色は別に選ばず、下地の上に文字の色を薄く重ねて作る
		ImVec4 Layer(uint32_t base, uint32_t content, float opacity) {
			const ImVec4 b = Hex(base);
			const ImVec4 c = Hex(content);
			return ImVec4(
				b.x + (c.x - b.x) * opacity,
				b.y + (c.y - b.y) * opacity,
				b.z + (c.z - b.z) * opacity,
				1.0f);
		}

		constexpr float kHoverLayer = 0.08f;    // 乗せたときに重ねる割合
		constexpr float kPressLayer = 0.12f;    // 押したときに重ねる割合
		constexpr float kDisabledAlpha = 0.38f; // 使えない文字の濃さ

		//=============================================================================
		// Material 3 の色（暗い配色。既定の種の色 #6750A4 から作った値）
		//=============================================================================
		// 名前は Material の色の役割（color role）のまま。別の色にしたいときは
		// Material Theme Builder で種の色を選び、Dark の値をここへ写す（ImGui の色の割り当ては変えなくてよい）


		constexpr uint32_t kPrimary                 = 0xD0BCFF; // アクセント（チェック・つまみ・カーソル・選んだタブの線）
		constexpr uint32_t kPrimaryContainer        = 0x4F378B; // 押している・オンのボタン・チェックの入った地
		constexpr uint32_t kOnPrimaryContainer      = 0xEADDFF; // つまみを掴んでいる間
		constexpr uint32_t kSecondaryContainer      = 0x4A4458; // ふつうのボタン・選んだ行・部品の見出し
		constexpr uint32_t kOnSecondaryContainer    = 0xE8DEF8; // secondaryContainer の上の文字（状態の層に使う）
		constexpr uint32_t kTertiary                = 0xEFB8C8; // グラフに乗せたとき
		constexpr uint32_t kSurfaceContainerLowest  = 0x0F0D13; // いちばん奥（タブの帯・空いたドック）
		constexpr uint32_t kSurfaceContainerLow     = 0x1D1B20; // パネルの地
		constexpr uint32_t kSurfaceContainer        = 0x211F26; // メニューの帯・ポップアップ
		constexpr uint32_t kSurfaceContainerHigh    = 0x2B2930; // 表の見出し
		constexpr uint32_t kSurfaceContainerHighest = 0x36343B; // 入力欄
		constexpr uint32_t kOnSurface               = 0xE6E0E9; // 文字
		constexpr uint32_t kOutline                 = 0x938F99; // 強い線（乗せたスクロールバー・区切り）
		constexpr uint32_t kOutlineVariant          = 0x49454F; // 弱い線（枠・区切り）
		constexpr uint32_t kScrim                   = 0x000000; // 小窓の後ろを暗くする

		//=============================================================================
		// Material の見た目を作る
		//=============================================================================


		// ===== 形（角丸・余白・線の太さ）=====
		void ApplyMaterialSizes(ImGuiStyle& style) {
			// --- 角丸（Material は角を丸める。大きな物ほど大きく）---
			style.WindowRounding = 10.0f;    // 浮いているパネル（ドックに入れると角は出ない）
			style.PopupRounding = 8.0f;
			style.ChildRounding = 8.0f;
			style.FrameRounding = 6.0f;      // 入力欄・ボタン
			style.GrabRounding = 6.0f;
			style.TabRounding = 6.0f;
			style.ScrollbarRounding = 12.0f;

			// --- 余白（押しやすく、詰めすぎない）---
			style.WindowPadding = ImVec2(12.0f, 10.0f);
			style.FramePadding = ImVec2(10.0f, 5.0f);
			style.ItemSpacing = ImVec2(8.0f, 6.0f);
			style.ItemInnerSpacing = ImVec2(6.0f, 4.0f);
			style.ScrollbarSize = 12.0f;
			style.GrabMinSize = 10.0f;

			// --- 線（枠は細く1本。入力欄とボタンは枠を描かず、地の色で見せる）---
			style.WindowBorderSize = 1.0f;
			style.PopupBorderSize = 1.0f;
			style.ChildBorderSize = 1.0f;
			style.FrameBorderSize = 0.0f;
			style.TabBorderSize = 0.0f;
			style.TabBarOverlineSize = 2.0f; // 選んだタブの上の線（アクセントの色）
		}

		// ===== 色 =====
		void ApplyMaterialColors(ImGuiStyle& style) {
			ImVec4* c = style.Colors;

			// --- 文字 ---
			c[ImGuiCol_Text] = Hex(kOnSurface);
			c[ImGuiCol_TextDisabled] = Hex(kOnSurface, kDisabledAlpha);
			c[ImGuiCol_TextLink] = Hex(kPrimary);
			c[ImGuiCol_TextSelectedBg] = Hex(kPrimary, 0.35f);
			c[ImGuiCol_InputTextCursor] = Hex(kPrimary);

			// --- 地（奥ほど暗い。影ではなく地の明るさで重なりを見せる）---
			c[ImGuiCol_WindowBg] = Hex(kSurfaceContainerLow);
			c[ImGuiCol_ChildBg] = Hex(0x000000, 0.0f);
			c[ImGuiCol_PopupBg] = Hex(kSurfaceContainer);
			c[ImGuiCol_MenuBarBg] = Hex(kSurfaceContainer);
			c[ImGuiCol_TitleBg] = Hex(kSurfaceContainerLowest);
			c[ImGuiCol_TitleBgActive] = Hex(kSurfaceContainerLowest);
			c[ImGuiCol_TitleBgCollapsed] = Hex(kSurfaceContainerLowest);
			c[ImGuiCol_DockingEmptyBg] = Hex(kSurfaceContainerLowest);
			c[ImGuiCol_ModalWindowDimBg] = Hex(kScrim, 0.5f);
			c[ImGuiCol_NavWindowingDimBg] = Hex(kScrim, 0.5f);

			// --- 線 ---
			c[ImGuiCol_Border] = Hex(kOutlineVariant);
			c[ImGuiCol_BorderShadow] = Hex(0x000000, 0.0f);
			c[ImGuiCol_Separator] = Hex(kOutlineVariant);
			c[ImGuiCol_SeparatorHovered] = Hex(kOutline);
			c[ImGuiCol_SeparatorActive] = Hex(kPrimary);
			c[ImGuiCol_TreeLines] = Hex(kOutlineVariant);

			// --- 入力欄（Drag・チェック・文字の入力）---
			c[ImGuiCol_FrameBg] = Hex(kSurfaceContainerHighest);
			c[ImGuiCol_FrameBgHovered] = Layer(kSurfaceContainerHighest, kOnSurface, kHoverLayer);
			c[ImGuiCol_FrameBgActive] = Layer(kSurfaceContainerHighest, kOnSurface, kPressLayer);
			c[ImGuiCol_CheckboxSelectedBg] = Hex(kPrimaryContainer); // チェックが入っている箱の地
			c[ImGuiCol_CheckMark] = Hex(kPrimary);                   // チェックの印・ラジオボタンの丸
			c[ImGuiCol_SliderGrab] = Hex(kPrimary);
			c[ImGuiCol_SliderGrabActive] = Hex(kOnPrimaryContainer);

			// --- ボタン（ふつうは落ち着いた地。押している・オンはアクセントの地。ギズモのオンの印がこの差を使う）---
			c[ImGuiCol_Button] = Hex(kSecondaryContainer);
			c[ImGuiCol_ButtonHovered] = Layer(kSecondaryContainer, kOnSecondaryContainer, kHoverLayer);
			c[ImGuiCol_ButtonActive] = Hex(kPrimaryContainer);

			// --- 行（木・選べる行・メニューの項目・部品の見出し）---
			c[ImGuiCol_Header] = Hex(kSecondaryContainer);
			c[ImGuiCol_HeaderHovered] = Layer(kSecondaryContainer, kOnSecondaryContainer, kHoverLayer);
			c[ImGuiCol_HeaderActive] = Layer(kSecondaryContainer, kOnSecondaryContainer, kPressLayer);

			// --- タブ（選んだタブはパネルの地と同じ色にして、つながって見せる）---
			c[ImGuiCol_Tab] = Hex(kSurfaceContainerLowest);
			c[ImGuiCol_TabHovered] = Layer(kSurfaceContainerLow, kOnSurface, kHoverLayer);
			c[ImGuiCol_TabSelected] = Hex(kSurfaceContainerLow);
			c[ImGuiCol_TabSelectedOverline] = Hex(kPrimary);
			c[ImGuiCol_TabDimmed] = Hex(kSurfaceContainerLowest);
			c[ImGuiCol_TabDimmedSelected] = Hex(kSurfaceContainerLow);
			c[ImGuiCol_TabDimmedSelectedOverline] = Hex(0x000000, 0.0f); // 操作していないパネルには線を出さない

			// --- スクロールバー・大きさを変える角 ---
			c[ImGuiCol_ScrollbarBg] = Hex(0x000000, 0.0f);
			c[ImGuiCol_ScrollbarGrab] = Hex(kOutlineVariant);
			c[ImGuiCol_ScrollbarGrabHovered] = Hex(kOutline);
			c[ImGuiCol_ScrollbarGrabActive] = Hex(kPrimary);
			c[ImGuiCol_ResizeGrip] = Hex(0x000000, 0.0f);
			c[ImGuiCol_ResizeGripHovered] = Hex(kOutline);
			c[ImGuiCol_ResizeGripActive] = Hex(kPrimary);

			// --- ドック・ドラッグ＆ドロップ ---
			c[ImGuiCol_DockingPreview] = Hex(kPrimary, 0.4f);
			c[ImGuiCol_DragDropTarget] = Hex(kPrimary);
			c[ImGuiCol_DragDropTargetBg] = Hex(kPrimary, 0.12f);

			// --- 表 ---
			c[ImGuiCol_TableHeaderBg] = Hex(kSurfaceContainerHigh);
			c[ImGuiCol_TableBorderStrong] = Hex(kOutlineVariant);
			c[ImGuiCol_TableBorderLight] = Hex(kOutlineVariant, 0.5f);
			c[ImGuiCol_TableRowBg] = Hex(0x000000, 0.0f);
			c[ImGuiCol_TableRowBgAlt] = Hex(kOnSurface, 0.03f);

			// --- グラフ（Frame パネルなど）---
			c[ImGuiCol_PlotLines] = Hex(kPrimary);
			c[ImGuiCol_PlotLinesHovered] = Hex(kTertiary);
			c[ImGuiCol_PlotHistogram] = Hex(kPrimary);
			c[ImGuiCol_PlotHistogramHovered] = Hex(kTertiary);

			// --- キーで選ぶ・保存していない印 ---
			c[ImGuiCol_NavCursor] = Hex(kPrimary);
			c[ImGuiCol_NavWindowingHighlight] = Hex(kPrimary, 0.7f);
			c[ImGuiCol_UnsavedMarker] = Hex(kPrimary);
		}
	}
#endif

	//=============================================================================
	// 見た目の入れ替え
	//=============================================================================


	// ===== 見た目を入れ替える =====
	void EditorThemes::Apply(EditorTheme theme) {
#ifdef USE_IMGUI
		// 前の見た目の角丸や余白が残らないよう、既定のスタイル（ImGui の Dark）から作り直す。
		// 文字の大きさはエディタの設定、拡大はモニターの DPI が決めた物なので引き継ぐ
		ImGuiStyle& style = ImGui::GetStyle();
		ImGuiStyle fresh;
		fresh.FontSizeBase = style.FontSizeBase;
		fresh.FontScaleMain = style.FontScaleMain;
		fresh.FontScaleDpi = style.FontScaleDpi;
		if (theme == EditorTheme::Material) {
			ApplyMaterialSizes(fresh);
			ApplyMaterialColors(fresh);
		}
		style = fresh;
#else
		(void)theme;
#endif
	}

	//=============================================================================
	// 名前
	//=============================================================================


	// ===== 名前にする =====
	const char* EditorThemes::ToName(EditorTheme theme) {
		switch (theme) {
		case EditorTheme::Material: return "Material";
		case EditorTheme::Dark:
		default: return "Dark";
		}
	}

	// ===== 名前から引く =====
	bool EditorThemes::FromName(const char* name, EditorTheme& out) {
		for (EditorTheme theme : kAllEditorThemes) {
			if (std::strcmp(name, ToName(theme)) == 0) {
				out = theme;
				return true;
			}
		}
		return false;
	}
} // namespace EwanEngine
```

---

## 手順 2. `ImGuiManager` に「今の見た目」を持たせる

### 2-a. `project/EwanEngine/Debug/ImGuiManager.h`
include。置き換え前:
```cpp
#pragma once
#include "Base/GraphicsDevice.h"
```
置き換え後:
```cpp
#pragma once
#include "Base/GraphicsDevice.h"
#include "Debug/EditorTheme.h"
```

文字の大きさの宣言（`static constexpr float kMaxFontSize = 28.0f;`）の**次の行**に足す:
```cpp

		// --- 見た目 ---
		/// <summary>エディタの見た目（Dark / Material）。imgui.ini に覚える。既定 Material</summary>
		static EditorTheme GetTheme();
		/// <summary>見た目を選ぶ。入れ替えるのは次の Begin()（フレームの途中で入れ替えると Push / Pop が崩れるため）</summary>
		static void SetTheme(EditorTheme theme);
```

### 2-b. `project/EwanEngine/Debug/ImGuiManager.cpp` — 覚えておく値
`float g_fontSize = 16.0f;` の**次の行**に足す:
```cpp
		/// <summary>エディタの見た目。文字の大きさと同じく imgui.ini の [EwanEditor][Settings] に書く</summary>
		EditorTheme g_theme = EditorTheme::Material;
		/// <summary>選び直したが、まだスタイルに入れていない（次の Begin で入れる）</summary>
		bool g_themeDirty = false;
```

### 2-c. 同じファイル — `imgui.ini` の読み書き
`SettingsReadLine` を置き換える。置き換え前:
```cpp
		// ===== 1行（FontSize=）を読む =====
		void SettingsReadLine(ImGuiContext*, ImGuiSettingsHandler*, void*, const char* line) {
			float size = 0.0f;
			if (sscanf_s(line, "FontSize=%f", &size) == 1) { ImGuiManager::SetFontSize(size); }
		}
```
置き換え後:
```cpp
		// ===== 1行（FontSize= / Theme=）を読む =====
		void SettingsReadLine(ImGuiContext*, ImGuiSettingsHandler*, void*, const char* line) {
			float size = 0.0f;
			if (sscanf_s(line, "FontSize=%f", &size) == 1) { ImGuiManager::SetFontSize(size); }

			// 見た目は名前で書く（知らない名前なら今のまま）
			char name[32] = {};
			if (sscanf_s(line, "Theme=%31s", name, static_cast<unsigned>(sizeof(name))) == 1) {
				EditorTheme theme = EditorTheme::Material;
				if (EditorThemes::FromName(name, theme)) { ImGuiManager::SetTheme(theme); }
			}
		}
```

`SettingsWriteAll` を置き換える。置き換え前:
```cpp
		// ===== 文字の大きさを書く =====
		void SettingsWriteAll(ImGuiContext*, ImGuiSettingsHandler* handler, ImGuiTextBuffer* out) {
			out->appendf("[%s][Settings]\nFontSize=%g\n\n", handler->TypeName, g_fontSize);
		}
```
置き換え後:
```cpp
		// ===== 文字の大きさと見た目を書く =====
		void SettingsWriteAll(ImGuiContext*, ImGuiSettingsHandler* handler, ImGuiTextBuffer* out) {
			out->appendf("[%s][Settings]\nFontSize=%g\nTheme=%s\n\n", handler->TypeName, g_fontSize, EditorThemes::ToName(g_theme));
		}
```

### 2-d. 同じファイル — `GetTheme` / `SetTheme`
`SetFontSize` の関数の**次**（`// 初期化` の大見出しの前）に足す:
```cpp
	//=============================================================================
	// 見た目
	//=============================================================================


	// ===== 見た目を返す =====
	EditorTheme ImGuiManager::GetTheme() {
#ifdef USE_IMGUI
		return g_theme;
#else
		return EditorTheme::Dark;
#endif
	}

	// ===== 見た目を選ぶ =====
	void ImGuiManager::SetTheme(EditorTheme theme) {
#ifdef USE_IMGUI
		if (theme == g_theme) { return; }
		g_theme = theme;
		// フレームの途中（Engine パネルのコンボ・ini の読み込み）から呼ばれるので、ここではスタイルを触らない
		g_themeDirty = true;
		if (ImGui::GetCurrentContext()) { ImGui::MarkIniSettingsDirty(); }
#else
		(void)theme;
#endif
	}
```

### 2-e. 同じファイル — 初期化で Material を入れる
`Initialize()` の中。置き換え前:
```cpp
		// 2. スタイルの設定（視認性の高いダークテーマを採用）
		ImGui::StyleColorsDark();
```
置き換え後:
```cpp
		// 2. スタイルの設定（既定は Material。imgui.ini に別の見た目が書いてあれば、最初の NewFrame で読んで次のフレームで入れ替わる）
		EditorThemes::Apply(g_theme);
```

### 2-f. 同じファイル — フレームの頭で入れ替える
`Begin()` を置き換える。置き換え前:
```cpp
		// 各種バックエンドへ新フレームの開始を通知し、内部タイマーやマウス座標を更新
		ImGui_ImplDX12_NewFrame();
		ImGui_ImplWin32_NewFrame();
		ImGui::NewFrame();
```
置き換え後:
```cpp
		// 見た目を選び直していれば、ここで入れ替える（まだ何も Push していないので Pop が崩れない）
		if (g_themeDirty) {
			EditorThemes::Apply(g_theme);
			g_themeDirty = false;
		}

		// 各種バックエンドへ新フレームの開始を通知し、内部タイマーやマウス座標を更新
		ImGui_ImplDX12_NewFrame();
		ImGui_ImplWin32_NewFrame();
		ImGui::NewFrame();
```

---

## 手順 3. Engine パネルに「見た目」を出す
**`project/EwanEngine/Framework/Application.cpp`** の `DrawEngineImGui()`。

置き換え前:
```cpp
			ImGui::SetItemTooltip("エディタの字の大きさ（画素）。imgui.ini に覚えます");
			ImGui::End();
```
置き換え後:
```cpp
			ImGui::SetItemTooltip("エディタの字の大きさ（画素）。imgui.ini に覚えます");

			const EditorTheme theme = ImGuiManager::GetTheme();
			ImGui::SetNextItemWidth(160.0f);
			if (ImGui::BeginCombo("見た目", EditorThemes::ToName(theme))) {
				for (EditorTheme candidate : kAllEditorThemes) {
					if (ImGui::Selectable(EditorThemes::ToName(candidate), candidate == theme)) { ImGuiManager::SetTheme(candidate); }
				}
				ImGui::EndCombo();
			}
			ImGui::SetItemTooltip("エディタの色と形。Material は Material Design 3 の暗い配色、Dark は ImGui の既定。imgui.ini に覚えます");
			ImGui::End();
```
（`Application.cpp` は `EwanEngine.h` 経由で `ImGuiManager.h` を読んでいるので、include は要らない。ビルドで `EditorTheme` が見つからないと言われたら `#include "Debug/EditorTheme.h"` を足す。）

---

## 手順 4. 文書を直す

### 4-a. `docs/design/editor.md`
「**文字の大きさ**は Engine パネルの…」の行の**次**に足す:
```markdown
- **見た目**は Engine パネルの「見た目」（`Material` / `Dark`。既定 `Material`）。文字の大きさと同じく `imgui.ini` の `[EwanEditor][Settings]` に `Theme=` で覚える。中身は `Debug/EditorTheme`。Material Design 3 の**色の役割**（`primary`・`surfaceContainerLow` など）を定数にし、ImGui の色はそこから割り当てる。乗せた・押した色は「下地に文字の色を 8% / 12% 重ねる」で計算する（状態の層）。色を変えるときは Material Theme Builder の Dark の値を定数へ写すだけ。`ButtonActive` はギズモなどのオンの印に使っているので、`Button` とはっきり違う色にしておく。入れ替えはフレームの途中だと Push / Pop が前の値を書き戻すので、次の `ImGuiManager::Begin()` で行う。
```

### 4-b. `docs/guide/02_editor.md`
頭の日付を `（2026-12-11 時点）` に。表の最後の行を置き換え。置き換え前:
```markdown
| Frame / Scenes / Scripts / Engine / PostEffect | 速さ・シーンの積み重ね・C# の入れ替え・エンジンの状態（文字の大きさもここ）・画面の仕上げ |
```
置き換え後:
```markdown
| Frame / Scenes / Scripts / Engine / PostEffect | 速さ・シーンの積み重ね・C# の入れ替え・エンジンの状態（文字の大きさ・見た目もここ）・画面の仕上げ |
```
表の下の「Game 以外のパネルは…」の行の**前**に足す:
```markdown
- **見た目**: Engine パネルの「見た目」で、`Material`（Material Design 3 の暗い配色。角が丸い）と `Dark`（ImGui の既定）を選べる。文字の大きさと一緒に覚えていて、次に起動しても同じ。
```
直したら手引きの HTML を作り直す:
```powershell
node project/tools/guide/build.mjs
```

### 4-c. `docs/history.md`
いちばん下に1行:
```markdown
- 2026-12-11: エディタの見た目を選べるように（`Material` / `Dark`。既定 `Material`。ユーザーの頼み「マテリアル UI をエディタの見た目で使いたい」）。MUI（React）はそのまま載らないので、元の Material Design 3 の暗い配色を ImGui のスタイルに写した（`Debug/EditorTheme`。色の役割を定数に・状態の層で乗せた色を計算・角丸と広めの余白）。Engine パネルで選び、`imgui.ini` に `Theme=` で覚える。
```

---

## 確かめ方
1. **ビルド**（3つの構成とも。Release / Development は `USE_IMGUI` なしで `EditorTheme.cpp` が通ることを見る）
   ```powershell
   & "C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe" project\DirectXGameCG.slnx /t:EwanEditor /p:Configuration=Debug /p:Platform=x64 /m /v:minimal
   ```
   （`/p:Configuration=Development`・`Release` でも）
2. **エディタを開いて見る**（Debug）。紫のアクセント・角の丸い入力欄・選んだタブの上の紫の線になっていること。
   - ギズモの切り替えボタン（移動・回転…）で、**今どれがオンかがひと目で分かる**こと（手順の「4.」の確認）。
   - Hierarchy で選んだ行・Inspector の部品の見出し・チェックボックス（入っている／いない）・Drag の欄・メニュー・ポップアップ・Effect Editor の時間軸・Game Flow Editor の箱が読めること（色を直に書いている所が、新しい地の上で沈んでいないか）。
   - 窓口で撮るなら: `node project/tools/ewan/ewanctl.mjs screenshot '{"editor":true,"path":"logs/theme.png"}'`（ImGui のパネルも写る）。
3. **切り替え**: Engine パネルの「見た目」で `Dark` にすると前の見た目に戻り、角丸・余白も元に戻ること。`Material` に戻せること。文字の大きさが変わらないこと。
4. **覚えているか**: `Dark` にして閉じ、ゲームのフォルダの `imgui.ini` の `[EwanEditor][Settings]` に `Theme=Dark` があること。起動し直して `Dark` で開くこと（最初の1フレームだけ Material が出るのは仕様）。
5. **自動テストと起動テスト**（ゲームの絵は変わらないので、通ればよい）
   ```powershell
   cd Games/Sandbox; (Start-Process ..\..\generated\outputs\EwanEditor\Debug\EwanEditor.exe -ArgumentList '-game Sandbox -test resources/tests' -PassThru).WaitForExit()
   ```
   ```powershell
   cd Games/Sandbox; $p = Start-Process ..\..\generated\outputs\EwanEditor\Debug\EwanEditor.exe -ArgumentList '-game Sandbox -smoke -frames 120 -screenshot logs/smoke.png' -PassThru; $p.WaitForExit(); $p.ExitCode
   ```

## 気をつけること
- 余白（`FramePadding` など）は画素で決めているので、文字の大きさを 28 まで上げても余白は増えない。窮屈なら余白も字の大きさに合わせて掛ける（今回はしない）。
- `ImGuizmo`（3D の矢印）は自分の色を持っているので変わらない。
- 色を直に書いている所（`IM_COL32`・`PushStyleColor` に数字。Game Flow Editor・UI エディタ・Effect Editor に多い）は今のまま。新しい地の上で見にくい物があれば、その色を役割の色に寄せるのは別の回で。
