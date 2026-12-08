#include "EditorLabels.h"

#include <array>
#include <cstdarg>

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

namespace EwanEngine::EditorLabels {

	//=============================================================================
	// 表
	//=============================================================================


	namespace {
		struct Entry {
			const char* component;
			const char* key;
			Text text;
		};

		// 部品ごとの「キー → 日本語の名前・説明」。部品にキーを足したらここにも足す（無ければキーのまま出るだけ）
		// std::to_array: 波かっこの並びから std::array を作る（数を数えて書かなくてよい）
		// 手引きの付録（project/tools/guide/build.mjs）は、この中の { "部品", "キー", { "名前", "説明" } } の形を読む
		const auto kEntries = std::to_array<Entry>({
			{ "Transform", "position", { "位置", "親から見た位置（m）" } },
			{ "Transform", "rotation", { "回転（度）", "X → Y → Z の順に回す角度" } },
			{ "Transform", "scale", { "大きさ", "各軸の倍率" } },
			{ "Transform", "parent", { "親", "親のエンティティの名前。空なら親なし。Hierarchy でドラッグしても変えられる" } },

			{ "MeshRenderer", "model", { "モデル", "engine:cube = エンジンの素材 / 名前 = resources/名前/名前.(glb|obj)\nEnter で読み直す。Assets からモデルを落とせる" } },
			{ "MeshRenderer", "color", { "色", "モデルの色に掛ける色（sRGB）。a が 1 未満なら半透明" } },
			{ "MeshRenderer", "blend", { "合成", "none / normal（半透明）/ add（足して光る）/ subtract / multiply / screen" } },
			{ "MeshRenderer", "shading", { "描き方", "pbr = 金属っぽさ・ざらつき（既定）/ toon = セル（段の陰影・影の色・縁の光）\nphong = Lambert ＋ ハイライト / unlit = 光を受けない（色そのまま）\nトゥーンと Phong の値は Material に書く" } },

			{ "Material", "metallic", { "金属っぽさ", "0 = 金属でない（プラスチック・木・石）、1 = 金属" } },
			{ "Material", "roughness", { "ざらつき", "0 = つるつる（くっきり映り込む）、1 = ざらざら" } },
			{ "Material", "emissive", { "発光の色", "自分で光る色（sRGB）" } },
			{ "Material", "emissiveIntensity", { "発光の強さ", "1 より大きいと、ブルームで光がにじむ" } },
			{ "Material", "toonSteps", { "段の数", "トゥーンの明るさの段（1 なら明・暗の2色）" } },
			{ "Material", "toonShadowColor", { "影の色", "トゥーンの影の側に掛ける色（sRGB）。白に近いほど影が薄い" } },
			{ "Material", "toonSmoothness", { "境目のぼかし", "段の境目をなめらかにする幅（0 でくっきり）" } },
			{ "Material", "rimColor", { "縁の光の色", "トゥーンの輪郭に出る光の色（sRGB）" } },
			{ "Material", "rimIntensity", { "縁の光の強さ", "0 で縁の光なし" } },
			{ "Material", "rimPower", { "縁の光の細さ", "大きいほど輪郭の近くだけが光る" } },
			{ "Material", "shininess", { "ハイライトの鋭さ", "Phong のハイライト。大きいほど小さく鋭い" } },
			{ "Material", "specularStrength", { "ハイライトの強さ", "Phong のハイライトの明るさ（0 で無し）" } },
			{ "Material", "toonBandFills", { "段ごとの塗り方", "トゥーンの段ごとに solid（塗りつぶし）/ halftone（網点）/ hatch（斜線）。暗い段から順に。模様の線は1つ暗い段の色" } },
			{ "Material", "toonInkColor", { "インクの色", "いちばん暗い段に模様を付けたときの線の色（sRGB）" } },
			{ "Material", "halftoneSize", { "網点の間隔", "画面の高さ 1080 の画素。画面の大きさが変わっても見た目の大きさは同じ" } },
			{ "Material", "halftoneAngle", { "網点の向き", "度。印刷の網点はふつう 15〜45 度傾ける" } },
			{ "Material", "halftoneDot", { "点の大きさ", "間隔に対する点の直径（0〜1）" } },
			{ "Material", "hatchSpacing", { "斜線の間隔", "画面の高さ 1080 の画素" } },
			{ "Material", "hatchWidth", { "斜線の太さ", "間隔に対する線の太さ（0〜1）" } },
			{ "Material", "hatchAngle", { "斜線の向き", "度" } },
			{ "Material", "outlineWidth", { "輪郭線の太さ", "メートル（外へ押し出す量）。0 で輪郭線なし。どの描き方でも付く" } },
			{ "Material", "outlineColor", { "輪郭線の色", "sRGB" } },
			{ "Material", "outlineFromCenter", { "中心から押し出す", "角の尖った形（engine:cube など）は入れる。法線で押すと角で輪郭線が切れるため。凸な形向け" } },

			{ "Animation", "clip", { "クリップ", "モデルの中のアニメーションの名前。空なら最初の1つ" } },
			{ "Animation", "speed", { "速さ", "再生の速さの倍率" } },
			{ "Animation", "fadeSeconds", { "混ぜる秒", "クリップを替えたときに、前の姿勢から混ぜる時間" } },
			{ "Animation", "upperClip", { "上半身のクリップ", "上半身だけ別に流すクリップ（走りながら撃つ）" } },
			{ "Animation", "upperRoot", { "上半身の起点", "この骨から先を上半身のクリップで動かす（chest など）" } },
			{ "Animation", "upperLoop", { "上半身を繰り返す", "上半身のクリップを繰り返す" } },
			{ "Animation", "upperFadeSeconds", { "上半身を混ぜる秒", "上半身のクリップを始める・やめるときに混ぜる時間" } },
			{ "BoneAttachment", "joint", { "骨", "親のモデルの骨の名前。Transform の値はこの骨からのずれ（見た目だけ）" } },
			{ "Animation", "loop", { "繰り返す", "終わったら頭から" } },

			{ "Camera", "fov", { "視野角（度）", "縦の見える角度" } },
			{ "Camera", "near", { "近い面", "これより近い物は描かない（m）" } },
			{ "Camera", "far", { "遠い面", "これより遠い物は描かない（m）" } },
			{ "Camera", "active", { "使う", "使うカメラのうち、優先度のいちばん大きい物で描く" } },
			{ "Camera", "priority", { "優先度", "使うカメラのうち、いちばん大きい物で描く（同じなら先に並んでいる物）。CameraZone で上書きされる" } },
			{ "Camera", "blendSeconds", { "切り替えの秒", "このカメラに切り替わるとき、前の見え方からなめらかに移る秒（0 ですぐ）" } },
			{ "Camera", "blendEase", { "切り替えの緩急", "linear / in / out / inOut など（UI の動きと同じ名前）" } },
			{ "Camera", "shakeMaxOffset", { "揺れの幅（m）", "揺れの強さ 1 のときに、場所がずれる大きさ" } },
			{ "Camera", "shakeMaxDegrees", { "揺れの角度（度）", "揺れの強さ 1 のときに、向きがずれる大きさ" } },
			{ "CameraFollow", "target", { "追う相手", "エンティティの名前（プレハブの Player#2 も Player で）" } },
			{ "CameraFollow", "pivot", { "見る点", "相手の中の見る点（相手の向きで。頭のあたり）" } },
			{ "CameraFollow", "distance", { "距離", "見る点からカメラまで（m）" } },
			{ "CameraFollow", "minDistance", { "いちばん近い距離", "壁で寄っても、これより近くならない（m）" } },
			{ "CameraFollow", "yawDegrees", { "水平の角度", "回り込みの角度（度）。startBehind なら相手の真後ろからのずれ" } },
			{ "CameraFollow", "pitchDegrees", { "上下の角度", "正で見下ろす（度）" } },
			{ "CameraFollow", "pitchMinDegrees", { "上下の下限", "見上げられる限り（度）" } },
			{ "CameraFollow", "pitchMaxDegrees", { "上下の上限", "見下ろせる限り（度）" } },
			{ "CameraFollow", "look", { "回す操作", "相手の InputCommand の操作の名前（2軸）。空なら回さない" } },
			{ "CameraFollow", "yawSpeedDegrees", { "水平に回る速さ", "倒し切ったときの 1 秒の角度" } },
			{ "CameraFollow", "pitchSpeedDegrees", { "上下に回る速さ", "倒し切ったときの 1 秒の角度" } },
			{ "CameraFollow", "invertY", { "上下を逆に", "上へ倒すと見下ろす" } },
			{ "CameraFollow", "followSeconds", { "付いてくる遅れ（秒）", "見る点が遅れて付いてくる時定数（ゲームの時間）。0 でぴったり" } },
			{ "CameraFollow", "avoidWalls", { "壁で寄る", "見る点からカメラへ光線を飛ばし、当たったら手前へ" } },
			{ "CameraFollow", "wallLayers", { "壁のレイヤー", "光線が当たる Collider のレイヤー（空なら全部。相手自身は除く）" } },
			{ "CameraFollow", "wallMargin", { "壁との隙間", "当たった所からこれだけ手前に（m）" } },
			{ "CameraFollow", "wallReturnSeconds", { "壁から戻る秒", "壁が無くなったとき、元の距離へ戻る時定数（寄るのはすぐ）" } },
			{ "CameraFollow", "startBehind", { "真後ろから始める", "再生を始めたとき・止めている間、相手の向きの真後ろに置く" } },
			{ "CameraZone", "target", { "見張る相手", "この物の位置が箱に入ったら切り替える" } },
			{ "CameraZone", "camera", { "切り替えるカメラ", "入っている間、このカメラの優先度を下の値にする" } },
			{ "CameraZone", "priority", { "優先度", "入っている間のカメラの優先度" } },
			{ "CameraZone", "exitMargin", { "出る余白（m）", "出たと判定するのは、箱からこれだけ離れてから（境目で行ったり来たりしない）" } },

			{ "DirectionalLight", "color", { "色", "光の色（sRGB）" } },
			{ "DirectionalLight", "direction", { "向き", "光が進む向き（空の太陽はこの逆にある）" } },
			{ "DirectionalLight", "intensity", { "強さ", "光の強さ" } },
			{ "DirectionalLight", "shadows", { "影（レイトレ）", "DXR 1.1 の使える GPU だけ。使えなければ影なし" } },
			{ "DirectionalLight", "shadowSoftness", { "影のぼけ（度）", "太陽の見かけの半径。0 = くっきり、大きいほど縁がぼける（光線を4本に）" } },

			{ "PointLight", "color", { "色", "光の色（sRGB）" } },
			{ "PointLight", "intensity", { "強さ", "光の強さ" } },
			{ "PointLight", "range", { "届く距離", "ここで明るさが 0 になる（m）" } },
			{ "PointLight", "shadows", { "影（レイトレ）", "光の所まで光線を飛ばす影。DXR 1.1 が要る" } },

			{ "SpotLight", "color", { "色", "光の色（sRGB）" } },
			{ "SpotLight", "intensity", { "強さ", "光の強さ" } },
			{ "SpotLight", "range", { "届く距離", "ここで明るさが 0 になる（m）" } },
			{ "SpotLight", "angle", { "開き（度）", "円すいの半分の開き" } },
			{ "SpotLight", "innerAngle", { "内側の開き（度）", "ここまでは同じ明るさ。外へなめらかに暗くなる" } },
			{ "SpotLight", "shadows", { "影（レイトレ）", "光の所まで光線を飛ばす影。DXR 1.1 が要る" } },

			{ "AmbientOcclusion", "radius", { "光線の長さ", "物の影で暗くなる所を探す距離（m）" } },
			{ "AmbientOcclusion", "samples", { "本数", "画素ごとの光線の数。少ないと粒が見える" } },
			{ "AmbientOcclusion", "strength", { "強さ", "0〜1" } },

			{ "Fog", "density", { "濃さ", "基準の高さでの濃さ（1 m あたり）。0 で霧なし。0.01 で薄く、0.1 で濃い" } },
			{ "Fog", "heightFalloff", { "高さで薄くなる速さ", "上へ行くほど薄くなる。0 = 高さに関係なく、距離だけで濃くなる" } },
			{ "Fog", "baseHeight", { "基準の高さ（m）", "濃さが「濃さ」の値になる高さ。これより低いと濃く、高いと薄い" } },
			{ "Fog", "startDistance", { "始まる距離（m）", "カメラからこの距離までは霧が無い" } },
			{ "Fog", "maxOpacity", { "いちばん濃いとき", "遠くても、この割合までしか霧の色にしない（0〜1）" } },
			{ "Fog", "color", { "色", "霧の色（sRGB）。空の色を使うときは使わない" } },
			{ "Fog", "intensity", { "明るさ", "霧の色に掛ける（HDR。空の色にも掛かる）" } },
			{ "Fog", "fromSky", { "空の色を使う", "その向きの空の色を霧の色にする。遠くの物が空に溶ける" } },

			{ "PostProcess", "exposure", { "露出", "丸める前に掛ける明るさ" } },
			{ "PostProcess", "tonemap", { "トーンマップ", "aces / reinhard / none" } },
			{ "PostProcess", "bloom", { "ブルーム", "明るい所をにじませる。intensity 0 で切れる" } },
			{ "PostProcess", "colorGrading", { "色の調整", "彩度・コントラスト・色温度・色味・フィルタ。トーンマップの前に掛ける" } },
			{ "PostProcess", "vignette", { "ビネット", "画面の端を暗く（color の色に）する。intensity 0 で切れる" } },
			{ "PostProcess", "chromaticAberration", { "色収差", "画面の端ほど赤と青がずれる。intensity 0 で切れる" } },
			{ "PostProcess", "radialBlur", { "ラジアルブラー", "中心へ流れるぼかし（必殺技・加速）。intensity 0 で切れる" } },
			{ "PostProcess", "grain", { "フィルムの粒", "ざらつき。intensity 0 で切れる" } },
			{ "PostProcess", "flash", { "フラッシュ", "画面を color で覆う（白い閃光・赤い被弾・暗転）。intensity 0 で切れる" } },
			{ "PostProcess", "intensity", { "強さ", "0 で切れる。ビネット・フラッシュは 1 で全部その色、ラジアルブラーは中心までの距離に対する割合" } },
			{ "PostProcess", "threshold", { "にじむ明るさ", "これより明るい所がにじむ" } },
			{ "PostProcess", "radius", { "にじみの広がり", "" } },
			{ "PostProcess", "saturation", { "彩度", "0 = 白黒、1 = そのまま、2 = 倍の鮮やかさ" } },
			{ "PostProcess", "contrast", { "コントラスト", "中間の灰を中心に明暗の差を広げる。1 = そのまま" } },
			{ "PostProcess", "temperature", { "色温度", "−1 = 青く（寒色）、+1 = 黄色く（暖色）" } },
			{ "PostProcess", "tint", { "色味", "−1 = 緑、+1 = 赤紫" } },
			{ "PostProcess", "filterColor", { "フィルタの色", "全体に掛ける色（sRGB）" } },
			{ "PostProcess", "smoothness", { "なめらかさ", "大きいほど中心から広く、なめらかに暗くなる（0〜1）" } },
			{ "PostProcess", "color", { "色", "sRGB" } },
			{ "PostProcess", "center", { "中心", "流れの中心（画面の割合。左上が 0,0）" } },
			{ "PostProcess", "size", { "粒の大きさ", "画素" } },

			{ "Sky", "mode", { "方式", "atmosphere（大気の散乱）/ gradient（上・地平・下の3色）" } },
			{ "Sky", "exposure", { "明るさ", "空の明るさの倍率" } },
			{ "Sky", "sunIntensity", { "太陽の強さ", "" } },
			{ "Sky", "sunSizeDegrees", { "太陽の大きさ（度）", "" } },
			{ "Sky", "sunColor", { "太陽の色", "" } },
			{ "Sky", "zenithColor", { "天頂の色", "真上の色（gradient のとき）" } },
			{ "Sky", "horizonColor", { "地平の色", "地平線の色（gradient のとき）" } },
			{ "Sky", "groundColor", { "地面の色", "地平線より下の色" } },
			{ "Sky", "ambientIntensity", { "環境光の強さ", "空から物に当たる光の強さ" } },
			{ "Sky", "tintSunLight", { "夕方の光の色", "太陽が低いと光を赤く・弱くする（atmosphere のとき）" } },
			{ "Sky", "clouds", { "雲", "流れる雲を出す" } },
			{ "Sky", "cloudCoverage", { "雲の量", "0〜1" } },
			{ "Sky", "cloudHeight", { "雲の高さ", "" } },
			{ "Sky", "cloudScale", { "雲の大きさ", "" } },
			{ "Sky", "cloudDensity", { "雲の濃さ", "0〜1" } },
			{ "Sky", "cloudWind", { "雲の流れ", "1秒に流れる量（XZ）" } },
			{ "Sky", "cloudColor", { "雲の色", "" } },

			{ "Collider", "shape", { "形", "sphere（球）/ capsule / aabb（回らない箱）/ obb（回る箱）" } },
			{ "Collider", "center", { "中心", "Transform から見た形の中心（m）" } },
			{ "Collider", "radius", { "半径", "球・カプセルの半径（m）" } },
			{ "Collider", "height", { "高さ", "カプセルの高さ（m）" } },
			{ "Collider", "size", { "大きさ", "箱の大きさ（m）" } },
			{ "Collider", "layer", { "レイヤー", "自分の種類の名前（Wall・Enemy など）。右の ▼ でシーンとプレハブにある名前から選べる" } },
			{ "Collider", "hits", { "当たる相手", "当たりを知りたい相手のレイヤー。一覧のチェックで選ぶ（* で全部）。当たりを知らされるのは、ここに相手を書いた側だけ" } },
			{ "Collider", "solid", { "押し離す", "めり込んだら押し戻す。CharacterBody の床・壁になるのも、これが入った物だけ" } },
			{ "Collider", "movable", { "動かされる", "押し離すときに自分も動く（壁は false）" } },
			{ "Collider", "sweep", { "すり抜け防止", "速い物が1回の更新で通り過ぎても当てる" } },
			{ "Collider", "enabled", { "有効", "" } },

			{ "CharacterBody", "gravity", { "重力", "落ちる加速（m/秒²）。0 なら落ちない" } },
			{ "CharacterBody", "maxFallSpeed", { "落ちる速さの上限", "（m/秒）" } },
			{ "CharacterBody", "drag", { "勢いの減り", "横の勢い（ノックバック）が1秒に失う割合" } },
			{ "CharacterBody", "maxSlopeDegrees", { "立てる坂（度）", "これより急なら壁として扱う" } },
			{ "CharacterBody", "stepHeight", { "越えられる段差", "歩いて越えられる高さ（m）" } },
			{ "CharacterBody", "snapDistance", { "床に付いていく距離", "下り坂・下り段差で、この距離（m）までなら離れない" } },

			{ "InputCommand", "map", { "割り当て", "操作の割り当ての JSON（resources/input/）" } },
			{ "PlayerInput", "pad", { "パッドの番号", "どのゲームパッドを読むか" } },
			{ "PlayerInput", "enabled", { "有効", "" } },
			{ "CommandMove", "action", { "操作の名前", "動かすのに読む操作（2軸）" } },
			{ "CommandMove", "speed", { "速さ（/秒）", "1秒に進む距離（m）" } },
			{ "CommandMove", "cameraRelative", { "カメラ基準", "カメラから見た前後左右で動く" } },
			{ "CommandMove", "faceMove", { "進む向きを向く", "" } },
			{ "CommandMove", "enabled", { "有効", "false の間は動かない（攻撃の間など）" } },

			{ "UIRect", "parent", { "親", "親の UI の名前。空なら画面が親。Hierarchy でドラッグしても変えられる（画面の上の四角はそのまま）" } },
			{ "UIRect", "anchorMin", { "アンカーの左上", "親の四角の中の割合（(0,0) 左上〜(1,1) 右下）。右下と同じなら点、違えばその間に伸びる" } },
			{ "UIRect", "anchorMax", { "アンカーの右下", "親の四角の中の割合。左上と違う向きは、親に合わせて伸びる" } },
			{ "UIRect", "position", { "位置", "基準点の、アンカーの点からのずれ（1920x1080 基準の画素。右・下が正）" } },
			{ "UIRect", "size", { "大きさ", "伸びない向きは大きさ、伸びる向きはアンカーの幅からの差（-48 なら左右 24 ずつ内側）。1920x1080 基準の画素" } },
			{ "UIRect", "pivot", { "基準点", "自分のどこを位置に合わせるか（0〜1）" } },
			{ "UIRect", "order", { "描く順", "兄弟の中で、大きいほど手前。子は親の上に描く" } },
			{ "UIRect", "visible", { "表示", "消すと子も消える" } },
			{ "Image", "fill", { "塗り", "ゲージ。amount（0〜1）だけ、method（horizontal / vertical）の向きに origin（left / right / top / bottom）から塗る。絵は潰さずに切る" } },
			{ "Image", "slice", { "9スライス", "絵の端からの画素（left / right / top / bottom）。伸ばしても角が崩れない。全部 0 なら切らない" } },
			{ "Button", "action", { "押したときの名前", "押すと、押した物と親・祖先の C# の OnUIAction(action, source) が呼ばれる" } },
			{ "Button", "interactable", { "押せる", "外すと押せない（disabled の色）" } },
			{ "Button", "normalColor", { "ふだんの色", "Image の色に掛ける" } },
			{ "Button", "hoverColor", { "乗った色", "マウスが乗っている間" } },
			{ "Button", "pressedColor", { "押した色", "押している間" } },
			{ "Button", "disabledColor", { "押せない色", "押せないとき" } },
			{ "Button", "selectedColor", { "選んだ色", "パッド・キーで選んでいる間" } },
			{ "Button", "selectFirst", { "最初に選ぶ", "見えるようになったとき（シーンに入った・メニューを開いた）、何も選んでいなければこれを選ぶ。選ぶ操作（resources/input/ui.json の Navigate）を何も選んでいないときに入れても、これを選ぶ（メニューの最初のボタンに。遊んでいる最中に見えているボタンには付けない）" } },
			{ "UIRect", "scale", { "拡大", "基準点を中心に、子ごと拡大する（字も描き直すので、にじまない）。当たりも広がる" } },
			{ "UIRect", "opacity", { "不透明度", "0〜1。子にも掛かる（親を薄くすれば中身ごと薄くなる）" } },
			{ "UIRect", "worldAnchor", { "3D の点に置く", "画面の代わりに、3D の点をカメラで写した所を親にする（位置はそこからの画素のずれ）。親の UI がある物には効かない。カメラの後ろでは出ない" } },
			{ "UIRect", "worldPoint", { "3D の点", "置く 3D の点（m）。付いていく物があれば、その物の位置からのずれ（頭の上なら y を足す）" } },
			{ "UIRect", "worldFollow", { "付いていく物", "3D の物の名前。動くと一緒に動く。見つからなければ出さない。空なら 3D の点そのもの" } },
			{ "UIMotion", "show", { "出たとき", "出たとき（シーンの始めに見えている物も）に流す動き。流すのは再生中だけ" } },
			{ "UIMotion", "hide", { "消すとき", "C# の HideUI で消すときに流す動き。流し終えてから消える" } },
			{ "UIMotion", "states", { "状態に入ったとき", "状態の名前 → 動き（hover に入ったら揺れる、など）" } },
			{ "UIStates", "seconds", { "移る秒", "状態が変わったとき、新しい見た目へなめらかに移る秒（状態の中に seconds を書けば、その状態へ移るときだけ変えられる）" } },
			{ "UIStates", "ease", { "緩急", "linear / in / out / inOut / outBack（行き過ぎて戻る）/ outElastic / outBounce / step" } },
			{ "Label", "verticalAlign", { "縦の寄せ", "top / middle / bottom。UIRect が縦に伸びているときだけ（四角の中で上・真ん中・下）" } },
			{ "Image", "texture", { "絵", "engine:... か、ゲームのフォルダからのパス。Assets から落とせる" } },
			{ "Image", "color", { "色", "絵に掛ける色" } },
			{ "Label", "text", { "文字", "出す文字" } },
			{ "Label", "font", { "フォント", "engine:NotoSansJP か、ゲームのフォルダからのパス" } },
			{ "Label", "fontSize", { "字の大きさ", "1920x1080 基準の画素" } },
			{ "Label", "weight", { "太さ", "100〜900（400 が普通、700 が太字）" } },
			{ "Label", "color", { "色", "" } },
			{ "Label", "align", { "揃え", "left / center / right" } },
			{ "Label", "shadow", { "影", "文字の影を付ける" } },
			{ "Label", "shadowColor", { "影の色", "" } },

			{ "AudioSource", "sound", { "音", "resources/sounds/ の名前（拡張子を除いた名前）。Assets から落とせる" } },
			{ "AudioSource", "playOnStart", { "始めに鳴らす", "シーンが始まったら鳴らす" } },
			{ "AudioSource", "loop", { "繰り返す", "止まるまで繰り返す（音の設定の loop でもよい）。エンティティが消えると止まる" } },
			{ "AudioSource", "volume", { "音量", "音の設定の音量に掛ける" } },
			{ "AudioSource", "pitch", { "高さ", "音の設定の高さに掛ける（2 で 1 オクターブ上で倍速）" } },
			{ "AudioSource", "music", { "BGM として", "BGM として鳴らす（前の曲からつなぐ。シーンが替わっても、同じ曲なら鳴り続ける）" } },
			{ "AudioSource", "fadeSeconds", { "つなぐ秒", "BGM を前の曲からつなぐ時間（秒）" } },
			{ "AudioSource", "destroyWhenDone", { "終わったら消す", "鳴り終わったらエンティティごと消す" } },
			{ "EffectEmitter", "effect", { "エフェクト", "resources/effects/ の名前（.effect.json を除いた名前）。Assets から落とせる" } },
			{ "EffectEmitter", "playOnStart", { "始めに出す", "シーンが始まったら出す" } },
			{ "EffectEmitter", "loop", { "繰り返す", "終わったら頭から（種を変えて）" } },
			{ "EffectEmitter", "destroyWhenDone", { "終わったら消す", "終わったらエンティティごと消す（Effect.Play で出した物）" } },
			{ "EffectEmitter", "seed", { "乱数の種", "0 ならエンティティの番号と出した回数から決める" } },
		});

		/// <summary>今インスペクタに出している部品の名前（ComponentScope が入れ替える）</summary>
		std::string g_component;
		/// <summary>Label が返す文字の置き場（ImGui に渡す間だけ生きていればよいので、少数を回して使う）</summary>
		std::array<std::string, 16> g_labels;
		size_t g_next = 0;
	}

	//=============================================================================
	// 表を引く
	//=============================================================================


	// ===== 部品とキーで引く =====
	const Text* Find(std::string_view component, std::string_view key) {
		for (const Entry& e : kEntries) {
			if (component == e.component && key == e.key) { return &e.text; }
		}
		return nullptr;
	}

	// ===== 今の部品を入れる =====
	ComponentScope::ComponentScope(std::string_view component) : previous_(g_component) { g_component = component; }

	// ===== 前の部品に戻す =====
	ComponentScope::~ComponentScope() { g_component = previous_; }

	//=============================================================================
	// エディタ（ImGui）の欄
	//=============================================================================


	// ===== 欄の名前 =====
	const char* Label(std::string_view key) {
		std::string& out = g_labels[g_next++ % g_labels.size()];
		if (const Text* text = Find(g_component, key)) {
			out = std::string(text->label) + "###" + std::string(key);
		} else {
			out = key;
		}
		return out.c_str();
	}

#ifdef USE_IMGUI
	// ===== 欄の説明（マウスを乗せたとき） =====
	void Help(std::string_view key) {
		if (!ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled)) { return; }
		const Text* text = Find(g_component, key);
		const std::string k(key);
		if (text && text->help[0] != '\0') {
			ImGui::SetTooltip("%s\nJSON: %s", text->help, k.c_str());
		} else {
			ImGui::SetTooltip("JSON: %s", k.c_str());
		}
	}

	// ===== 作り方の間違いを知らせる文 =====
	void Warning(const char* format, ...) {
		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4{ 1.0f, 0.6f, 0.3f, 1.0f });
		va_list args;
		va_start(args, format);
		ImGui::TextWrappedV(format, args);
		va_end(args);
		ImGui::PopStyleColor();
	}
#endif
}
