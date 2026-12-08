# 付録 部品の一覧

<!-- このファイルは project/tools/guide/build.mjs が ECS/EditorLabels.cpp から作る。直接書き換えない（表を直してから作り直す） -->

エンジンが持っている部品と、JSON のキー・エディタに出る名前・説明。C# の部品（Sandbox の `scripts/`）は、public なフィールドの名前がそのままキーになる。
エディタでは、欄の名前にマウスを乗せると同じ説明と JSON のキーが出る。

## Transform

| キー | 名前 | 説明 |
|---|---|---|
| `position` | 位置 | 親から見た位置（m） |
| `rotation` | 回転（度） | X → Y → Z の順に回す角度 |
| `scale` | 大きさ | 各軸の倍率 |
| `parent` | 親 | 親のエンティティの名前。空なら親なし。Hierarchy でドラッグしても変えられる |

## MeshRenderer

| キー | 名前 | 説明 |
|---|---|---|
| `model` | モデル | engine:cube = エンジンの素材 / 名前 = resources/名前/名前.(glb\|obj) Enter で読み直す。Assets からモデルを落とせる |
| `color` | 色 | モデルの色に掛ける色（sRGB）。a が 1 未満なら半透明 |
| `blend` | 合成 | none / normal（半透明）/ add（足して光る）/ subtract / multiply / screen |
| `shading` | 描き方 | pbr = 金属っぽさ・ざらつき（既定）/ toon = セル（段の陰影・影の色・縁の光） phong = Lambert ＋ ハイライト / unlit = 光を受けない（色そのまま） トゥーンと Phong の値は Material に書く |

## Material

| キー | 名前 | 説明 |
|---|---|---|
| `metallic` | 金属っぽさ | 0 = 金属でない（プラスチック・木・石）、1 = 金属 |
| `roughness` | ざらつき | 0 = つるつる（くっきり映り込む）、1 = ざらざら |
| `emissive` | 発光の色 | 自分で光る色（sRGB） |
| `emissiveIntensity` | 発光の強さ | 1 より大きいと、ブルームで光がにじむ |
| `toonSteps` | 段の数 | トゥーンの明るさの段（1 なら明・暗の2色） |
| `toonShadowColor` | 影の色 | トゥーンの影の側に掛ける色（sRGB）。白に近いほど影が薄い |
| `toonSmoothness` | 境目のぼかし | 段の境目をなめらかにする幅（0 でくっきり） |
| `rimColor` | 縁の光の色 | トゥーンの輪郭に出る光の色（sRGB） |
| `rimIntensity` | 縁の光の強さ | 0 で縁の光なし |
| `rimPower` | 縁の光の細さ | 大きいほど輪郭の近くだけが光る |
| `shininess` | ハイライトの鋭さ | Phong のハイライト。大きいほど小さく鋭い |
| `specularStrength` | ハイライトの強さ | Phong のハイライトの明るさ（0 で無し） |
| `toonBandFills` | 段ごとの塗り方 | トゥーンの段ごとに solid（塗りつぶし）/ halftone（網点）/ hatch（斜線）。暗い段から順に。模様の線は1つ暗い段の色 |
| `toonInkColor` | インクの色 | いちばん暗い段に模様を付けたときの線の色（sRGB） |
| `halftoneSize` | 網点の間隔 | 画面の高さ 1080 の画素。画面の大きさが変わっても見た目の大きさは同じ |
| `halftoneAngle` | 網点の向き | 度。印刷の網点はふつう 15〜45 度傾ける |
| `halftoneDot` | 点の大きさ | 間隔に対する点の直径（0〜1） |
| `hatchSpacing` | 斜線の間隔 | 画面の高さ 1080 の画素 |
| `hatchWidth` | 斜線の太さ | 間隔に対する線の太さ（0〜1） |
| `hatchAngle` | 斜線の向き | 度 |
| `outlineWidth` | 輪郭線の太さ | メートル（外へ押し出す量）。0 で輪郭線なし。どの描き方でも付く |
| `outlineColor` | 輪郭線の色 | sRGB |
| `outlineFromCenter` | 中心から押し出す | 角の尖った形（engine:cube など）は入れる。法線で押すと角で輪郭線が切れるため。凸な形向け |

## Animation

| キー | 名前 | 説明 |
|---|---|---|
| `clip` | クリップ | モデルの中のアニメーションの名前。空なら最初の1つ |
| `speed` | 速さ | 再生の速さの倍率 |
| `fadeSeconds` | 混ぜる秒 | クリップを替えたときに、前の姿勢から混ぜる時間 |
| `upperClip` | 上半身のクリップ | 上半身だけ別に流すクリップ（走りながら撃つ） |
| `upperRoot` | 上半身の起点 | この骨から先を上半身のクリップで動かす（chest など） |
| `upperLoop` | 上半身を繰り返す | 上半身のクリップを繰り返す |
| `upperFadeSeconds` | 上半身を混ぜる秒 | 上半身のクリップを始める・やめるときに混ぜる時間 |
| `loop` | 繰り返す | 終わったら頭から |

## BoneAttachment

| キー | 名前 | 説明 |
|---|---|---|
| `joint` | 骨 | 親のモデルの骨の名前。Transform の値はこの骨からのずれ（見た目だけ） |

## Camera

| キー | 名前 | 説明 |
|---|---|---|
| `fov` | 視野角（度） | 縦の見える角度 |
| `near` | 近い面 | これより近い物は描かない（m） |
| `far` | 遠い面 | これより遠い物は描かない（m） |
| `active` | 使う | 使うカメラのうち、優先度のいちばん大きい物で描く |
| `priority` | 優先度 | 使うカメラのうち、いちばん大きい物で描く（同じなら先に並んでいる物）。CameraZone で上書きされる |
| `blendSeconds` | 切り替えの秒 | このカメラに切り替わるとき、前の見え方からなめらかに移る秒（0 ですぐ） |
| `blendEase` | 切り替えの緩急 | linear / in / out / inOut など（UI の動きと同じ名前） |
| `shakeMaxOffset` | 揺れの幅（m） | 揺れの強さ 1 のときに、場所がずれる大きさ |
| `shakeMaxDegrees` | 揺れの角度（度） | 揺れの強さ 1 のときに、向きがずれる大きさ |

## CameraFollow

| キー | 名前 | 説明 |
|---|---|---|
| `target` | 追う相手 | エンティティの名前（プレハブの Player#2 も Player で） |
| `pivot` | 見る点 | 相手の中の見る点（相手の向きで。頭のあたり） |
| `distance` | 距離 | 見る点からカメラまで（m） |
| `minDistance` | いちばん近い距離 | 壁で寄っても、これより近くならない（m） |
| `yawDegrees` | 水平の角度 | 回り込みの角度（度）。startBehind なら相手の真後ろからのずれ |
| `pitchDegrees` | 上下の角度 | 正で見下ろす（度） |
| `pitchMinDegrees` | 上下の下限 | 見上げられる限り（度） |
| `pitchMaxDegrees` | 上下の上限 | 見下ろせる限り（度） |
| `look` | 回す操作 | 相手の InputCommand の操作の名前（2軸）。空なら回さない |
| `yawSpeedDegrees` | 水平に回る速さ | 倒し切ったときの 1 秒の角度 |
| `pitchSpeedDegrees` | 上下に回る速さ | 倒し切ったときの 1 秒の角度 |
| `invertY` | 上下を逆に | 上へ倒すと見下ろす |
| `followSeconds` | 付いてくる遅れ（秒） | 見る点が遅れて付いてくる時定数（ゲームの時間）。0 でぴったり |
| `avoidWalls` | 壁で寄る | 見る点からカメラへ光線を飛ばし、当たったら手前へ |
| `wallLayers` | 壁のレイヤー | 光線が当たる Collider のレイヤー（空なら全部。相手自身は除く） |
| `wallMargin` | 壁との隙間 | 当たった所からこれだけ手前に（m） |
| `wallReturnSeconds` | 壁から戻る秒 | 壁が無くなったとき、元の距離へ戻る時定数（寄るのはすぐ） |
| `startBehind` | 真後ろから始める | 再生を始めたとき・止めている間、相手の向きの真後ろに置く |

## CameraZone

| キー | 名前 | 説明 |
|---|---|---|
| `target` | 見張る相手 | この物の位置が箱に入ったら切り替える |
| `camera` | 切り替えるカメラ | 入っている間、このカメラの優先度を下の値にする |
| `priority` | 優先度 | 入っている間のカメラの優先度 |
| `exitMargin` | 出る余白（m） | 出たと判定するのは、箱からこれだけ離れてから（境目で行ったり来たりしない） |

## DirectionalLight

| キー | 名前 | 説明 |
|---|---|---|
| `color` | 色 | 光の色（sRGB） |
| `direction` | 向き | 光が進む向き（空の太陽はこの逆にある） |
| `intensity` | 強さ | 光の強さ |
| `shadows` | 影（レイトレ） | DXR 1.1 の使える GPU だけ。使えなければ影なし |
| `shadowSoftness` | 影のぼけ（度） | 太陽の見かけの半径。0 = くっきり、大きいほど縁がぼける（光線を4本に） |

## PointLight

| キー | 名前 | 説明 |
|---|---|---|
| `color` | 色 | 光の色（sRGB） |
| `intensity` | 強さ | 光の強さ |
| `range` | 届く距離 | ここで明るさが 0 になる（m） |
| `shadows` | 影（レイトレ） | 光の所まで光線を飛ばす影。DXR 1.1 が要る |

## SpotLight

| キー | 名前 | 説明 |
|---|---|---|
| `color` | 色 | 光の色（sRGB） |
| `intensity` | 強さ | 光の強さ |
| `range` | 届く距離 | ここで明るさが 0 になる（m） |
| `angle` | 開き（度） | 円すいの半分の開き |
| `innerAngle` | 内側の開き（度） | ここまでは同じ明るさ。外へなめらかに暗くなる |
| `shadows` | 影（レイトレ） | 光の所まで光線を飛ばす影。DXR 1.1 が要る |

## AmbientOcclusion

| キー | 名前 | 説明 |
|---|---|---|
| `radius` | 光線の長さ | 物の影で暗くなる所を探す距離（m） |
| `samples` | 本数 | 画素ごとの光線の数。少ないと粒が見える |
| `strength` | 強さ | 0〜1 |

## Fog

| キー | 名前 | 説明 |
|---|---|---|
| `density` | 濃さ | 基準の高さでの濃さ（1 m あたり）。0 で霧なし。0.01 で薄く、0.1 で濃い |
| `heightFalloff` | 高さで薄くなる速さ | 上へ行くほど薄くなる。0 = 高さに関係なく、距離だけで濃くなる |
| `baseHeight` | 基準の高さ（m） | 濃さが「濃さ」の値になる高さ。これより低いと濃く、高いと薄い |
| `startDistance` | 始まる距離（m） | カメラからこの距離までは霧が無い |
| `maxOpacity` | いちばん濃いとき | 遠くても、この割合までしか霧の色にしない（0〜1） |
| `color` | 色 | 霧の色（sRGB）。空の色を使うときは使わない |
| `intensity` | 明るさ | 霧の色に掛ける（HDR。空の色にも掛かる） |
| `fromSky` | 空の色を使う | その向きの空の色を霧の色にする。遠くの物が空に溶ける |

## PostProcess

| キー | 名前 | 説明 |
|---|---|---|
| `exposure` | 露出 | 丸める前に掛ける明るさ |
| `tonemap` | トーンマップ | aces / reinhard / none |
| `bloom` | ブルーム | 明るい所をにじませる。intensity 0 で切れる |
| `colorGrading` | 色の調整 | 彩度・コントラスト・色温度・色味・フィルタ。トーンマップの前に掛ける |
| `vignette` | ビネット | 画面の端を暗く（color の色に）する。intensity 0 で切れる |
| `chromaticAberration` | 色収差 | 画面の端ほど赤と青がずれる。intensity 0 で切れる |
| `radialBlur` | ラジアルブラー | 中心へ流れるぼかし（必殺技・加速）。intensity 0 で切れる |
| `grain` | フィルムの粒 | ざらつき。intensity 0 で切れる |
| `flash` | フラッシュ | 画面を color で覆う（白い閃光・赤い被弾・暗転）。intensity 0 で切れる |
| `intensity` | 強さ | 0 で切れる。ビネット・フラッシュは 1 で全部その色、ラジアルブラーは中心までの距離に対する割合 |
| `threshold` | にじむ明るさ | これより明るい所がにじむ |
| `radius` | にじみの広がり |  |
| `saturation` | 彩度 | 0 = 白黒、1 = そのまま、2 = 倍の鮮やかさ |
| `contrast` | コントラスト | 中間の灰を中心に明暗の差を広げる。1 = そのまま |
| `temperature` | 色温度 | −1 = 青く（寒色）、+1 = 黄色く（暖色） |
| `tint` | 色味 | −1 = 緑、+1 = 赤紫 |
| `filterColor` | フィルタの色 | 全体に掛ける色（sRGB） |
| `smoothness` | なめらかさ | 大きいほど中心から広く、なめらかに暗くなる（0〜1） |
| `color` | 色 | sRGB |
| `center` | 中心 | 流れの中心（画面の割合。左上が 0,0） |
| `size` | 粒の大きさ | 画素 |

## Sky

| キー | 名前 | 説明 |
|---|---|---|
| `mode` | 方式 | atmosphere（大気の散乱）/ gradient（上・地平・下の3色） |
| `exposure` | 明るさ | 空の明るさの倍率 |
| `sunIntensity` | 太陽の強さ |  |
| `sunSizeDegrees` | 太陽の大きさ（度） |  |
| `sunColor` | 太陽の色 |  |
| `zenithColor` | 天頂の色 | 真上の色（gradient のとき） |
| `horizonColor` | 地平の色 | 地平線の色（gradient のとき） |
| `groundColor` | 地面の色 | 地平線より下の色 |
| `ambientIntensity` | 環境光の強さ | 空から物に当たる光の強さ |
| `tintSunLight` | 夕方の光の色 | 太陽が低いと光を赤く・弱くする（atmosphere のとき） |
| `clouds` | 雲 | 流れる雲を出す |
| `cloudCoverage` | 雲の量 | 0〜1 |
| `cloudHeight` | 雲の高さ |  |
| `cloudScale` | 雲の大きさ |  |
| `cloudDensity` | 雲の濃さ | 0〜1 |
| `cloudWind` | 雲の流れ | 1秒に流れる量（XZ） |
| `cloudColor` | 雲の色 |  |

## Collider

| キー | 名前 | 説明 |
|---|---|---|
| `shape` | 形 | sphere（球）/ capsule / aabb（回らない箱）/ obb（回る箱） |
| `center` | 中心 | Transform から見た形の中心（m） |
| `radius` | 半径 | 球・カプセルの半径（m） |
| `height` | 高さ | カプセルの高さ（m） |
| `size` | 大きさ | 箱の大きさ（m） |
| `layer` | レイヤー | 自分の種類の名前（Wall・Enemy など）。右の ▼ でシーンとプレハブにある名前から選べる |
| `hits` | 当たる相手 | 当たりを知りたい相手のレイヤー。一覧のチェックで選ぶ（* で全部）。当たりを知らされるのは、ここに相手を書いた側だけ |
| `solid` | 押し離す | めり込んだら押し戻す。CharacterBody の床・壁になるのも、これが入った物だけ |
| `movable` | 動かされる | 押し離すときに自分も動く（壁は false） |
| `sweep` | すり抜け防止 | 速い物が1回の更新で通り過ぎても当てる |
| `enabled` | 有効 |  |

## CharacterBody

| キー | 名前 | 説明 |
|---|---|---|
| `gravity` | 重力 | 落ちる加速（m/秒²）。0 なら落ちない |
| `maxFallSpeed` | 落ちる速さの上限 | （m/秒） |
| `drag` | 勢いの減り | 横の勢い（ノックバック）が1秒に失う割合 |
| `maxSlopeDegrees` | 立てる坂（度） | これより急なら壁として扱う |
| `stepHeight` | 越えられる段差 | 歩いて越えられる高さ（m） |
| `snapDistance` | 床に付いていく距離 | 下り坂・下り段差で、この距離（m）までなら離れない |

## InputCommand

| キー | 名前 | 説明 |
|---|---|---|
| `map` | 割り当て | 操作の割り当ての JSON（resources/input/） |

## PlayerInput

| キー | 名前 | 説明 |
|---|---|---|
| `pad` | パッドの番号 | どのゲームパッドを読むか |
| `enabled` | 有効 |  |

## CommandMove

| キー | 名前 | 説明 |
|---|---|---|
| `action` | 操作の名前 | 動かすのに読む操作（2軸） |
| `speed` | 速さ（/秒） | 1秒に進む距離（m） |
| `cameraRelative` | カメラ基準 | カメラから見た前後左右で動く |
| `faceMove` | 進む向きを向く |  |
| `enabled` | 有効 | false の間は動かない（攻撃の間など） |

## UIRect

| キー | 名前 | 説明 |
|---|---|---|
| `parent` | 親 | 親の UI の名前。空なら画面が親。Hierarchy でドラッグしても変えられる（画面の上の四角はそのまま） |
| `anchorMin` | アンカーの左上 | 親の四角の中の割合（(0,0) 左上〜(1,1) 右下）。右下と同じなら点、違えばその間に伸びる |
| `anchorMax` | アンカーの右下 | 親の四角の中の割合。左上と違う向きは、親に合わせて伸びる |
| `position` | 位置 | 基準点の、アンカーの点からのずれ（1920x1080 基準の画素。右・下が正） |
| `size` | 大きさ | 伸びない向きは大きさ、伸びる向きはアンカーの幅からの差（-48 なら左右 24 ずつ内側）。1920x1080 基準の画素 |
| `pivot` | 基準点 | 自分のどこを位置に合わせるか（0〜1） |
| `order` | 描く順 | 兄弟の中で、大きいほど手前。子は親の上に描く |
| `visible` | 表示 | 消すと子も消える |
| `scale` | 拡大 | 基準点を中心に、子ごと拡大する（字も描き直すので、にじまない）。当たりも広がる |
| `opacity` | 不透明度 | 0〜1。子にも掛かる（親を薄くすれば中身ごと薄くなる） |
| `worldAnchor` | 3D の点に置く | 画面の代わりに、3D の点をカメラで写した所を親にする（位置はそこからの画素のずれ）。親の UI がある物には効かない。カメラの後ろでは出ない |
| `worldPoint` | 3D の点 | 置く 3D の点（m）。付いていく物があれば、その物の位置からのずれ（頭の上なら y を足す） |
| `worldFollow` | 付いていく物 | 3D の物の名前。動くと一緒に動く。見つからなければ出さない。空なら 3D の点そのもの |

## Image

| キー | 名前 | 説明 |
|---|---|---|
| `fill` | 塗り | ゲージ。amount（0〜1）だけ、method（horizontal / vertical）の向きに origin（left / right / top / bottom）から塗る。絵は潰さずに切る |
| `slice` | 9スライス | 絵の端からの画素（left / right / top / bottom）。伸ばしても角が崩れない。全部 0 なら切らない |
| `texture` | 絵 | engine:... か、ゲームのフォルダからのパス。Assets から落とせる |
| `color` | 色 | 絵に掛ける色 |

## Button

| キー | 名前 | 説明 |
|---|---|---|
| `action` | 押したときの名前 | 押すと、押した物と親・祖先の C# の OnUIAction(action, source) が呼ばれる |
| `interactable` | 押せる | 外すと押せない（disabled の色） |
| `normalColor` | ふだんの色 | Image の色に掛ける |
| `hoverColor` | 乗った色 | マウスが乗っている間 |
| `pressedColor` | 押した色 | 押している間 |
| `disabledColor` | 押せない色 | 押せないとき |
| `selectedColor` | 選んだ色 | パッド・キーで選んでいる間 |
| `selectFirst` | 最初に選ぶ | 見えるようになったとき（シーンに入った・メニューを開いた）、何も選んでいなければこれを選ぶ。選ぶ操作（resources/input/ui.json の Navigate）を何も選んでいないときに入れても、これを選ぶ（メニューの最初のボタンに。遊んでいる最中に見えているボタンには付けない） |

## UIMotion

| キー | 名前 | 説明 |
|---|---|---|
| `show` | 出たとき | 出たとき（シーンの始めに見えている物も）に流す動き。流すのは再生中だけ |
| `hide` | 消すとき | C# の HideUI で消すときに流す動き。流し終えてから消える |
| `states` | 状態に入ったとき | 状態の名前 → 動き（hover に入ったら揺れる、など） |

## UIStates

| キー | 名前 | 説明 |
|---|---|---|
| `seconds` | 移る秒 | 状態が変わったとき、新しい見た目へなめらかに移る秒（状態の中に seconds を書けば、その状態へ移るときだけ変えられる） |
| `ease` | 緩急 | linear / in / out / inOut / outBack（行き過ぎて戻る）/ outElastic / outBounce / step |

## Label

| キー | 名前 | 説明 |
|---|---|---|
| `verticalAlign` | 縦の寄せ | top / middle / bottom。UIRect が縦に伸びているときだけ（四角の中で上・真ん中・下） |
| `text` | 文字 | 出す文字 |
| `font` | フォント | engine:NotoSansJP か、ゲームのフォルダからのパス |
| `fontSize` | 字の大きさ | 1920x1080 基準の画素 |
| `weight` | 太さ | 100〜900（400 が普通、700 が太字） |
| `color` | 色 |  |
| `align` | 揃え | left / center / right |
| `shadow` | 影 | 文字の影を付ける |
| `shadowColor` | 影の色 |  |

## AudioSource

| キー | 名前 | 説明 |
|---|---|---|
| `sound` | 音 | resources/sounds/ の名前（拡張子を除いた名前）。Assets から落とせる |
| `playOnStart` | 始めに鳴らす | シーンが始まったら鳴らす |
| `loop` | 繰り返す | 止まるまで繰り返す（音の設定の loop でもよい）。エンティティが消えると止まる |
| `volume` | 音量 | 音の設定の音量に掛ける |
| `pitch` | 高さ | 音の設定の高さに掛ける（2 で 1 オクターブ上で倍速） |
| `music` | BGM として | BGM として鳴らす（前の曲からつなぐ。シーンが替わっても、同じ曲なら鳴り続ける） |
| `fadeSeconds` | つなぐ秒 | BGM を前の曲からつなぐ時間（秒） |
| `destroyWhenDone` | 終わったら消す | 鳴り終わったらエンティティごと消す |

## EffectEmitter

| キー | 名前 | 説明 |
|---|---|---|
| `effect` | エフェクト | resources/effects/ の名前（.effect.json を除いた名前）。Assets から落とせる |
| `playOnStart` | 始めに出す | シーンが始まったら出す |
| `loop` | 繰り返す | 終わったら頭から（種を変えて） |
| `destroyWhenDone` | 終わったら消す | 終わったらエンティティごと消す（Effect.Play で出した物） |
| `seed` | 乱数の種 | 0 ならエンティティの番号と出した回数から決める |
