# 描画の約束（`project/EwanEngine/Graphics/` と `Base/GraphicsDevice`）

全体の決まりはリポジトリ直下の CLAUDE.md、なぜこの形かは `docs/design/graphics.md`。

## パイプライン・バリア・失敗
- パイプラインは `EwanEngine/shaders/pipelines.json` の表から作る。**シェーダを足すときは C++ ではなく表に1つ足す。** PSO は「名前 × ブレンド × 描画先の形式」で初めて要るときに作る。
- バリアは `GpuResource`（リソースと今の状態のひと組）と `BarrierBatch` で出す。直接 `ResourceBarrier` を書かない。
- **D3D12 の検査で止めるのは、デバッガが付いているときだけ**（`IsDebuggerPresent`。配った先で止めると落ちる）。GPU 側の検査は `-gpuvalidation` のときだけ（とても重い）。
- GPU の失敗は `EW_CHECK_HR`（Release でも止まる。デバイスが落ちたら DRED をログに出す）。
- 時間は秒。ECS は `world.Clock().DeltaTime()`（スロー・ヒットストップが効く）、旧 API は `kFixedDeltaTime`。`1/60` を直書きしない（`docs/design/time.md`）。
- 回転はクォータニオン（JSON とインスペクタは度のオイラー角、X → Y → Z の順）。
- ゲームの絵は HDR（`kSceneColorFormat`）、画面の絵は `kDisplayFormat`。PSO は今の描画先の形式で選ぶので、`pipelines.json` に形式は書かない。自分で描画先を設定したら `SetRenderTargetFormat`（`docs/design/rendering.md`）。
- レイトレ（DXR 1.1 のインライン RayQuery）の木は `RaytracingScene`。DXR が無い GPU でも動くよう、使う版のパイプラインは `"requires": "raytracing"` にして、無ければ普通の版で描く（`docs/design/sky_and_shadows.md`）。

## 2フレーム同時に積む（`GraphicsDevice::kFramesInFlight` = 2）
GPU は最大2フレーム遅れて描いている。「更新の頭なら GPU は止まっている」は**成り立たない**。
- **捨てる**: GPU の物を持つ物は `DeferDelete` / `ReleaseAfterGpu`、SRV の番号は `FreeSrvIndex` に渡す（その枠のフレームを GPU が終えたら返る）。
- **CPU が毎フレーム書くバッファ**は同じ場所に書かない（GPU がまだ読んでいる）。3通り:
  - 1つの定数 → `FrameConstant`（フレームごとのリングに写す）
  - 毎フレーム全部書き直す配列（インスタンス・線・四角形） → `PerFrameBuffer`（フレームごとの複製）
  - 書くのが毎フレームとは限らない頂点（Sprite・布） → CPU 側に持ち、描く直前に `AllocateUpload` でリングへ写す
- リングは `PostDraw` の最後で空になる。使用量を外から見るときは `GetUploadBytesLastFrame()`（空にする直前の値）。
- Sandbox で実際に通っているのは Model の経路だけ。Sprite・パーティクル・布・Skybox は**ビルドが通るところまでしか確かめていない**。

## デバッグの線（`3D/PrimitiveDrawer`）
- システムは `Draw` の中で `DrawLine3d` などで線を積むだけ。**描くのはエンジン**（`Application.cpp` でゲームの `Draw` のすぐあとに `ExecuteDraw` → `Reset`）。システムの並び順に左右されない。
- カメラは ECS では `RenderSystem` が `SetViewProjection` で渡す（古い `Camera` の物は要らない）。渡されなかったフレームは描かない（行列は描くたびに忘れる）。
- 頂点は `PerFrameBuffer`。線を積むのはそのフレームの描画の間だけにする。

## 自分の描画先を ImGui に出す
- 描画先は `RenderTexture`（と深度の `DepthTexture`）で作る。自分で `CreateCommittedResource` から書かない。`BeginDraw` で描く形にして消し、`EndDraw` で読める形に戻す。描画先が変わるので、ゲームの絵の途中で使ったら `SceneRenderTargets::BindScene` で戻す。
- パイプラインは a（不透明度）を書かない（書き込みマスクが RGB）。描く前に不透明の色で消しておく（`RenderTexture::Create` に不透明の色を渡せば、`BeginDraw` がその色で消す）。
- Sprite（と Text）を画面以外の描き先へ描くときは、`Sprite::SetTargetSize(幅, 高さ)` で描き先の大きさを渡し、終わったら `(0, 0)` に戻す（射影が画面の大きさのままになる）。見本は `ECS/UI/UIPreview`。

## 絵の取り込み
`SaveTextureToPng`（`Graphics/TextureCapture`）は描き終えた絵（`kDisplayFormat`）を PNG に書く。最終の絵は `SceneRenderTargets::GetFinalImage()`、ImGui も入った画面は `GetBackBuffer()`（`PreDraw` と `PostDraw` の間）。GPU の完了を待ってコマンドリストを開き直すので、そのフレームは少し止まり、続けて描くなら描画先を設定し直す。使い方は `docs/design/remote_console.md`。
