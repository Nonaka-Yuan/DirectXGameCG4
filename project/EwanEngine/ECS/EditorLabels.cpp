#include "EditorLabels.h"
#include <array>
#include <cstdarg>

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

namespace EwanEngine::EditorLabels {

	namespace {
		struct Entry {
			const char* component;
			const char* key;
			Text text;
		};

		// 部品ごとの「キー → 日本語の名前・説明」。部品にキーを足したらここにも足す（無ければキーのまま出るだけ）
		const Entry kEntries[] = {
			{ "Transform", "position", { "位置", "親から見た位置（m）" } },
			{ "Transform", "rotation", { "回転（度）", "X → Y → Z の順に回す角度" } },
			{ "Transform", "scale", { "大きさ", "各軸の倍率" } },
			{ "Transform", "parent", { "親", "親のエンティティの名前。空なら親なし。Hierarchy でドラッグしても変えられる" } },

			{ "MeshRenderer", "model", { "モデル", "engine:cube = エンジンの素材 / 名前 = resources/名前/名前.(glb|obj)\nEnter で読み直す。Assets からモデルを落とせる" } },
			{ "MeshRenderer", "color", { "色", "モデルの色に掛ける色（sRGB）。a が 1 未満なら半透明" } },
			{ "MeshRenderer", "blend", { "合成", "none / normal（半透明）/ add（足して光る）/ subtract / multiply / screen" } },

			{ "Material", "metallic", { "金属っぽさ", "0 = 金属でない（プラスチック・木・石）、1 = 金属" } },
			{ "Material", "roughness", { "ざらつき", "0 = つるつる（くっきり映り込む）、1 = ざらざら" } },
			{ "Material", "emissive", { "発光の色", "自分で光る色（sRGB）" } },
			{ "Material", "emissiveIntensity", { "発光の強さ", "1 より大きいと、ブルームで光がにじむ" } },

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
			{ "Camera", "active", { "使う", "使うカメラの最初の1つで描く" } },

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

			{ "PostProcess", "exposure", { "露出", "丸める前に掛ける明るさ" } },
			{ "PostProcess", "tonemap", { "トーンマップ", "aces / reinhard / none" } },
			{ "PostProcess", "bloom", { "ブルーム", "明るい所をにじませる" } },
			{ "PostProcess", "bloomThreshold", { "にじむ明るさ", "これより明るい所がにじむ" } },
			{ "PostProcess", "bloomIntensity", { "にじみの強さ", "" } },
			{ "PostProcess", "bloomRadius", { "にじみの広がり", "" } },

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

			{ "UIRect", "anchor", { "寄せる所", "画面のどこを起点にするか（(0,0) 左上・(1,0) 右上・(0.5,0.5) 真ん中・(0.5,1) 下の真ん中）" } },
			{ "UIRect", "position", { "位置", "寄せた所からのずれ（1920x1080 基準の画素）" } },
			{ "UIRect", "size", { "大きさ", "1920x1080 基準の画素" } },
			{ "UIRect", "pivot", { "基準点", "自分のどこを位置に合わせるか（0〜1）" } },
			{ "UIRect", "order", { "描く順", "大きいほど手前" } },
			{ "UIRect", "visible", { "表示", "" } },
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
		};

		std::string g_component;
		/// <summary>Label が返す文字の置き場（ImGui に渡す間だけ生きていればよいので、少数を回して使う）</summary>
		std::array<std::string, 16> g_labels;
		size_t g_next = 0;
	}

	const Text* Find(std::string_view component, std::string_view key) {
		for (const Entry& e : kEntries) {
			if (component == e.component && key == e.key) { return &e.text; }
		}
		return nullptr;
	}

	ComponentScope::ComponentScope(std::string_view component) : previous_(g_component) { g_component = component; }
	ComponentScope::~ComponentScope() { g_component = previous_; }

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
