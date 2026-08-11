# ロジック検証テスト

ゲームを起動せずに、移動・技・被弾・AIの挙動を検証するためのテスト群です。

```powershell
powershell -ExecutionPolicy Bypass -File tests\run_tests.ps1
```

リポジトリのルートから実行してください（JSONやモデルを相対パスで読むため）。

## なぜゲーム抜きで回せるのか

`Locomotion` / `ActionSystem` / `Status` / `AIController` が
**描画にもモデルにも入力デバイスにも依存していない**からです。
これは偶然ではなく、M0で決めた設計方針そのものです。

- 弾の発射先は `IBulletSpawner`、誘導先は `ITargetProvider` 越し
- AIが見る世界は `AISituation` 構造体だけ
- 技の進行は「1フレーム進める」呼び出しだけで完結する

新しい層を足すときも、この性質を壊さないでください。
壊すと、フレームデータの調整のたびにゲームを起動して手で確かめることになります。

## 各テストが見ているもの

| ファイル | 対象 |
|---|---|
| `locomotion_test.cpp` | 移動状態、ブースト、慣性ジャンプ、被弾のけぞり、撃破と復帰 |
| `status_test.cpp` | ダメージ補正、ダウン値、無敵、同フレーム多段ヒット制限 |
| `action_test.cpp` | 発生・持続・硬直フレーム、弾数とリロード、キャンセル受付 |
| `ai_test.cpp` | 攻撃トークンの配分、距離帯抽選、反応遅延、AI停止 |
| `sweep_test.cpp` | 弾のすり抜け対策（線分判定）の妥当性 |
| `anim_test.cpp` | クリップ読み込み、ループ／1回再生、壊れたファイルへの耐性 |

## 補助ツール

`mesh_dump.cpp` はテストではなく、`.glb` の中身を一覧するツールです。
エンジンと同じ読み込みフラグを使うので、ゲームから見た姿がそのまま出ます。

```powershell
# ビルドは run_tests.ps1 と同じ要領で個別に
tests\bin\mesh_dump.exe resources/OO_run/OO_run.glb
```

メッシュ名・マテリアル・ボーン名・クリップ名と尺、
**4本を超えるボーン影響を持つ頂点の数**を出します。
モデルを差し替えたときの確認に使ってください。

## 注意

- テストは**現在の JSON の値に依存する項目があります**
  （`resources/actions/OO_run.json` の `canMove` など）。
  データを変えて落ちた場合は、テスト側の期待値を直すのが正解のことがあります
- `anim_test` だけ assimp をリンクします
