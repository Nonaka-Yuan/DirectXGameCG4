# CG4 — EXVS風 対戦アクション

DirectX12 自作エンジン（`EwanEngine`）の上に、EXVS系の対戦アクションを載せているプロジェクトです。

## 最初に読むもの

**`docs/Roadmap.md`** に、決めた設計方針・どこまで進んだか・残っていることが全部まとまっています。
作業を始める前に必ず目を通してください。会話履歴が無い状態でも、これだけで現状を把握できます。

| ファイル | 内容 |
|---|---|
| `docs/Roadmap.md` | 設計方針、マイルストーンの進捗、残作業、既知の割り切り |
| `docs/BlenderExport.md` | モデル・アニメーションの書き出し条件 |
| `tests/README.md` | ロジック検証テストの回し方 |

## ビルド

Visual Studio 2022以降。ソリューションは無く、`DirectXGameCG.vcxproj` 単体です。

```
MSBuild DirectXGameCG.vcxproj /p:Configuration=Debug /p:Platform=x64
```

新しいソースを足したら `DirectXGameCG.vcxproj` と `.filters` の両方に登録してください。

## テスト

```powershell
powershell -ExecutionPolicy Bypass -File tests\run_tests.ps1
```

移動・技・被弾・AIのロジックはゲームを起動せずに検証できます。
**フレームデータや挙動パラメータを変えたら必ず回してください。**

## 崩してはいけない設計

`docs/Roadmap.md` に理由込みで書いてありますが、要点だけ:

1. **アニメーションを挙動の根拠にしない。** 真実はJSONのフレーム数
2. **時間は60fps基準の整数フレームで持つ。** 秒を使わない
3. **AIも人間も `InputCommand` だけを出す。** 座標を直接動かさない
4. **ロジック層（`Locomotion` / `ActionSystem` / `Status` / `AIController`）を描画に依存させない。**
   検証をゲーム抜きで回せる状態が保てなくなります

## この環境での注意

- ImGui のフォントが日本語を持っていません。**表示文字列はASCIIにしてください**（コメントは日本語で構いません）
- `.ps1` は BOM 無しだと PowerShell 5.1 が ANSI として読むので、**スクリプト内のコメントはASCII**にしてください
- `far` / `near` は `Windows.h` のマクロと衝突するので変数名に使えません
