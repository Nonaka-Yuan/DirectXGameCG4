#pragma once
#include <array>
#include <string>

#include "IComponent.h"
#include "Entity.h"
#include "Math/MyMath.h"

/// エンジンが最初から持っているコンポーネント。JSON での名前は `RegisterBuiltinEcs` を見てください。
///
/// **ここの部品は GPU の物を持ちません**（MVC の Model）。値と、CPU で計算した結果（runtime）だけです。
/// 描画に要るバッファやモデルの実体は、描画側（RenderSystem）が自分の持ち物として持ちます。
/// そのため、このヘッダは DX12 にも assimp にも依存しません。

namespace EwanEngine {

	//=============================================================================
	// Transform 部品
	//=============================================================================


	/// <summary>位置・回転・大きさと親子関係（参考記事の Transform＋シーングラフ）</summary>
	/// <remarks>
	/// **回転はクォータニオンで持ちます**（ジンバルロックを避けるため）。JSON とインスペクタは度のオイラー角で見せます。
	/// オイラー角は X → Y → Z の順に回す決まりです（`MyMath::MakeQuaternionFromEuler`）。
	/// </remarks>
	class TransformComponent : public IComponent {
	public:
		MyMath::Vector3 position = { 0.0f, 0.0f, 0.0f };
		/// <summary>回転の正。直接書き換えてかまいません</summary>
		MyMath::Quaternion rotation = { 0.0f, 0.0f, 0.0f, 1.0f };
		MyMath::Vector3 scale = { 1.0f, 1.0f, 1.0f };
		/// <summary>親のエンティティの名前。空なら親なし。番号ではなく名前なのは、JSON を手で書けるように</summary>
		std::string parent;

		struct Runtime {
			/// <summary>ワールド行列（TransformSystem が計算する。親が先）</summary>
			MyMath::Matrix4x4 world = MyMath::MakeIdentity4x4();
			bool computed = false;
			EntityId parentId = kInvalidEntity;
		} runtime;

		/// <summary>
		/// 度のオイラー角。最後に度で設定した値が今の回転と同じなら、その値をそのまま返します
		/// （Unity と同じく、インスペクタで 180 と打ったら 180 のまま見えるように）
		/// </summary>
		MyMath::Vector3 GetEulerDegrees() const;
		void SetEulerDegrees(const MyMath::Vector3& degrees);

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
		void Inspect() override;

		/// <summary>ワールド座標での位置（`TransformSystem` が回った後の値）</summary>
		MyMath::Vector3 GetWorldPosition() const;

	private:
		MyMath::Vector3 eulerHintDegrees_ = { 0.0f, 0.0f, 0.0f };
	};

	//=============================================================================
	// 描き方と塗り方の名前
	//=============================================================================


	/// <summary>MeshRendererの"shading"に書ける名前。並びはRenderSystemのパイプラインの表とおなじ</summary>
	inline constexpr std::array<const char*, 4> kShadingNames = {
		"pbr",
		"toon",
		"phong",
		"unlit",
	};

	/// <summary>Material の "toonBandFills" に書ける名前。並びが GPU へ送る番号（0 = solid, 1 = halftone, 2 = hatch。Toon.PS.hlsl の kFill*）</summary>
	inline constexpr std::array<const char*, 3> kBandFillNames = {
		"solid",
		"halftone",
		"hatch"
	};

	//=============================================================================
	// MeshRenderer 部品
	//=============================================================================


	/// <summary>
	/// モデルを描く。`model` は "engine:cube" でエンジンの素材、"Glaze" でゲームの resources/Glaze/
	/// </summary>
	/// <remarks>
	/// `shading` は描き方。"pbr"（既定。金属っぽさ・ざらつき）/ "toon"（セル。段の陰影・影の色・縁の光）/
	/// "phong"（Lambert ＋ Blinn-Phong のハイライト）/ "unlit"（光を受けない。色そのまま）。トゥーンと Phong の値は Material に書く。
	/// `blend` は "none" / "normal" / "add" / "subtract" / "multiply" / "screen"。
	/// 色の a が 1 未満か、blend が none / normal 以外なら半透明として奥から描かれます。
	/// </remarks>
	class MeshRendererComponent : public IComponent {
	public:
		std::string model = "engine:cube";
		MyMath::Vector4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
		std::string blend = "normal";
		std::string shading = "pbr";

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
		void Inspect() override;
	};

	//=============================================================================
	// Material 部品
	//=============================================================================


	/// <summary>
	/// 物の材質（PBR）。同じエンティティの MeshRenderer のモデルを、この値で描く。
	/// </summary>
	/// <remarks>
	/// 付けなければ、モデルのファイル（glTF）に書いてある値で描く（OBJ など値の無い物は metallic 0・roughness 0.5）。
	/// 付けると、ファイルの値の代わりにこの値を使う（全部のサブメッシュに）。色は MeshRenderer の `color`（ファイルの色に掛ける）。
	/// - `metallic`: 0 = 金属でない（プラスチック・木・石）、1 = 金属。間の値はふつう使わない
	/// - `roughness`: 0 = つるつる（くっきり映り込む）、1 = ざらざら（映り込みがぼやける）
	/// - `emissive`: 自分で光る色（sRGB）。`emissiveIntensity` を 1 より大きくすると、ブルームでにじむ
	/// - トゥーン（MeshRenderer の shading が "toon"）: `toonSteps` 段・影の側の色 `toonShadowColor`・境目のぼかし `toonSmoothness`・
	///   縁の光 `rimColor` / `rimIntensity` / `rimPower`（大きいほど細い）
	/// - Phong（"phong"）: ハイライトの鋭さ `shininess`・強さ `specularStrength`
	/// - 付けていない物も、トゥーンと Phong はここの既定値で描く
	/// - トゥーンの段ごとの塗り方 `toonBandFills`（暗い段から順に "solid" / "halftone"（網点）/ "hatch"（斜線）。足りない段は solid）。
	///   模様の線の色は1つ暗い段の色、いちばん暗い段は `toonInkColor`。網点 `halftone*`・斜線 `hatch*` の大きさは画面の高さ 1080 の画素で
	/// - 輪郭線（どの shading でも）: `outlineWidth`（メートル。0 で無し）・`outlineColor`・`outlineFromCenter`（角の尖った形は true）
	/// </remarks>
	class MaterialComponent : public IComponent {
	public:
		// --- PBR ---
		float metallic = 0.0f;
		float roughness = 0.5f;
		MyMath::Vector3 emissive = { 0.0f, 0.0f, 0.0f };
		float emissiveIntensity = 1.0f;

		// --- トゥーン ---
		int toonSteps = 2;
		MyMath::Vector3 toonShadowColor = { 0.55f,0.55f,0.7f };
		float toonSmoothness = 0.05f;
		MyMath::Vector3 rimColor = { 1.0f,1.0f,1.0f };
		float rimIntensity = 0.3f;
		float rimPower = 3.0f;

		// --- Phong ---
		float shininess = 32.0f;
		float specularStrength = 0.5f;

		// --- 網点・ハッチング（shading が "toon" のときだけ使う） ---
		std::vector<std::string> toonBandFills;
		MyMath::Vector3 toonInkColor = { 0.17f, 0.1f, 0.22f };
		float halftoneSize = 8.0f;
		float halftoneAngle = 30.0f;
		float halftoneDot = 0.6f;
		float hatchSpacing = 8.0f;
		float hatchWidth = 0.35f;
		float hatchAngle = -35.0f;

		// --- 輪郭線（どの shading でも。outlineWidth が 0 なら無し） ---
		float outlineWidth = 0.0f;
		MyMath::Vector3 outlineColor = { 0.06f, 0.05f, 0.08f };
		bool outlineFromCenter = false;

		// --- 読み書き・Inspector ---
		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
		void Inspect() override;
	};

	//=============================================================================
	// Animation 部品
	//=============================================================================


	/// <summary>
	/// 同じエンティティの MeshRenderer のモデルに入っているアニメーションを流す。
	/// </summary>
	/// <remarks>
	/// アニメーションは**見た目だけ**の担当です（ゲームの挙動はアニメーションの長さを根拠にしない決まり）。
	/// なので再生は描画側（RenderSystem）がやります。ここに置くのは「どれを・どの速さで・繰り返すか」だけ。
	/// `clip` が空ならモデルの最初のクリップ。時間はゲームの時間（`World::Clock().DeltaTime()`）で進みます（スロー・ヒットストップが効く）。
	/// </remarks>
	class AnimationComponent : public IComponent {
	public:
		std::string clip;
		float speed = 1.0f;
		bool loop = true;
		/// <summary>clip を替えたときに、前の姿勢から混ぜる秒</summary>
		float fadeSeconds = 0.2f;
		/// <summary>上半身だけ別に流すクリップ。空なら流さない（upperFadeSeconds で戻る）</summary>
		std::string upperClip;
		/// <summary>別に流す部分木の起点の骨（"chest" など）</summary>
		std::string upperRoot;
		bool upperLoop = false;
		float upperFadeSeconds = 0.1f;

		/// <summary>描画の側（RenderSystem）が書く・エディタが読む。保存しない</summary>
		struct Runtime {
			/// <summary>一度でも再生したか（false の間は、エディタで止めたまま previewSeconds の姿勢を見せる）</summary>
			bool played = false;
			float previewSeconds = 0.0f;
			float durationSeconds = 0.0f;
			/// <summary>読んだモデルの名前（変わったら clips と joints を取り直す）</summary>
			std::string listedModel;
			std::vector<std::string> clips;
			std::vector<std::string> joints;
			/// <summary>C# の "restart": true（同じクリップを頭からやり直す）</summary>
			bool requestRestart = false;
			bool requestUpperRestart = false;
		} runtime;

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
		void Inspect() override;
	};

	//=============================================================================
	// BoneAttachment 部品
	//=============================================================================


	/// <summary>
	/// 親の骨に付いて動く（武器・銃口）。親（Transform の parent）は骨を持つモデルのエンティティ。Transform の値は骨からのずれ。
	/// </summary>
	/// <remarks>
	/// **見た目だけ。** 行列を骨に合わせるのは Render の Update（アニメーションを進めた後）なので、
	/// Collision や Behaviours からは前の更新の場所が見える。当たり判定の根拠にしない。
	/// </remarks>
	class BoneAttachmentComponent : public IComponent {
	public:
		std::string joint;

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
	};

	//=============================================================================
	// Camera 部品
	//=============================================================================


	/// <summary>
	/// カメラ。同じエンティティの Transform の位置と向き（CameraFollow があれば、追った姿勢）から見ます。
	/// `active` のうち `priority` がいちばん大きい物が使われます（同じなら先に並んでいる物）。docs/design/camera.md
	/// </summary>
	/// <remarks>
	/// - 使うカメラが替わると、新しいカメラの `blendSeconds` / `blendEase` で、前の見せる姿勢からなめらかに移る（0 ならすぐ）。
	/// - 揺れ（C# の Camera.Shake）は使っているカメラに乗る。大きさは強さ 1 で `shakeMaxOffset`（m）・`shakeMaxDegrees`（度）。
	/// - **保存してある Transform は書き換えない。** 見せる姿勢は runtime（CameraSystem）。描画・カメラ基準の移動・C# の読み取りは runtime を使う。
	/// </remarks>
	class CameraComponent : public IComponent {
	public:
		float fovDegrees = 45.0f;
		float nearZ = 0.1f;
		float farZ = 1000.0f;
		bool active = true;
		int priority = 0;
		float blendSeconds = 0.0f;
		std::string blendEase = "inOut";
		float shakeMaxOffset = 0.25f;
		float shakeMaxDegrees = 2.5f;

		struct Runtime {
			/// <summary>ビュー行列とカメラの位置（CameraSystem が計算する）。使っているカメラなら、ブレンドと揺れを重ねた見せる姿勢。射影は画面の縦横比を知る描画側が作る</summary>
			MyMath::Matrix4x4 view = MyMath::MakeIdentity4x4();
			MyMath::Vector3 position = { 0.0f, 0.0f, 0.0f };
			/// <summary>見せる視野角（ブレンドの途中は混ぜた値）</summary>
			float fovDegrees = 45.0f;
			bool valid = false;
			/// <summary>このカメラで描いている（CameraSystem が1つだけ立てる）</summary>
			bool used = false;
			/// <summary>ゾーンで上書きした後の優先度</summary>
			int effectivePriority = 0;
		} runtime;

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
		void Inspect() override;
	};

	//=============================================================================
	// DirectionalLight 部品
	//=============================================================================


	/// <summary>平行光源（太陽）。最初の1つがモデルに当たります。無ければ描画側の既定の光</summary>
	/// <remarks>
	/// `shadows` でレイトレの影（DXR 1.1 が使える GPU だけ。使えなければ影なし）。
	/// `shadowSoftness` は太陽の見かけの半径（度）。0 でくっきり、大きいほど縁がぼける（光線を4本に増やす）。
	/// Sky があれば、太陽の向きはこの `direction`（空の太陽も同じ所に出る）。
	/// </remarks>
	class DirectionalLightComponent : public IComponent {
	public:
		MyMath::Vector4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
		MyMath::Vector3 direction = { 0.3f, -1.0f, 0.5f };
		float intensity = 1.0f;
		bool shadows = true;
		float shadowSoftness = 0.0f;

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
		void Inspect() override;
	};

	//=============================================================================
	// PointLight 部品
	//=============================================================================


	/// <summary>点光源（電球）。同じエンティティの Transform の位置から、まわり全部を照らす</summary>
	/// <remarks>
	/// 明るさは距離の2乗で弱まり、`range` で 0 になる（そこから先は計算しない）。
	/// `shadows` でレイトレの影（光の所まで光線を飛ばす。DXR 1.1 が使えなければ影なし）。
	/// </remarks>
	class PointLightComponent : public IComponent {
	public:
		/// <summary>色（sRGB）</summary>
		MyMath::Vector3 color = { 1.0f, 1.0f, 1.0f };
		float intensity = 5.0f;
		float range = 10.0f;
		bool shadows = true;

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
	};

	//=============================================================================
	// SpotLight 部品
	//=============================================================================


	/// <summary>スポットライト。同じエンティティの Transform の位置から、Transform の前（+Z）へ円すいの形に照らす</summary>
	/// <remarks>
	/// `angle` は円すいの半分の開き（度）。`innerAngle` より内側は同じ明るさで、そこから `angle` へ向けてなめらかに暗くなる。
	/// </remarks>
	class SpotLightComponent : public IComponent {
	public:
		MyMath::Vector3 color = { 1.0f, 1.0f, 1.0f };
		float intensity = 10.0f;
		float range = 15.0f;
		float angle = 30.0f;
		float innerAngle = 20.0f;
		bool shadows = true;

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
	};

	//=============================================================================
	// AmbientOcclusion 部品
	//=============================================================================


	/// <summary>物の影になって暗くなる所（AO）をレイトレで出す。最初の1つが使われます（DXR 1.1 が使えなければ何もしない）</summary>
	/// <remarks>
	/// 画面の点ごとに、法線のまわりへ `radius` の長さの光線を `samples` 本飛ばし、物に当たった割合だけ環境光（空の光と映り込み）を暗くする。
	/// 太陽や電球の光は暗くしない（そちらは影で決まる）。本数が少ないと粒が見える。
	/// </remarks>
	class AmbientOcclusionComponent : public IComponent {
	public:
		float radius = 1.0f;
		int samples = 8;
		float strength = 1.0f;

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
	};

	//=============================================================================
	// Fog 部品
	//=============================================================================


	/// <summary>霧。遠いほど・低い所ほど濃くなる。最初の1つが使われます</summary>
	/// <remarks>
	/// 濃さは高さ h で `density × exp(-heightFalloff × (h - baseHeight))`（baseHeight で density、上ほど薄い）。
	/// カメラから物までに通った霧の量だけ、物の色を霧の色へ寄せる（Pbr / Toon / Phong / Unlit のシェーダの最後）。
	/// `density` 0 で霧なし。`heightFalloff` 0 で高さに関係なく、距離だけで濃くなる。
	/// 色は `color`（sRGB）か、`fromSky` でその向きの空の色（Sky が無ければ太陽の部品の空・地面の2色）。
	/// 空そのもの・エフェクト・輪郭線・旧 API のモデルには掛からない。
	/// </remarks>
	class FogComponent : public IComponent {
	public:
		/// <summary>baseHeight の高さでの濃さ</summary>
		float density = 0.02f;
		/// <summary>上へいくほど薄くなる速さ</summary>
		float heightFalloff = 0.2f;
		/// <summary>濃さが density になる高さ</summary>
		float baseHeight = 0.0f;
		/// <summary>カメラからこの距離までは霧が無い</summary>
		float startDistance = 0.0f;
		/// <summary>いちばん濃くても、この割合までしか霧の色にしない</summary>
		float maxOpacity = 1.0f;
		/// <summary>霧の色（sRGB）</summary>
		MyMath::Vector3 color = { 0.72f, 0.78f, 0.85f };
		/// <summary>霧の色の明るさ</summary>
		float intensity = 1.0f;
		/// <summary>その向きの空の色を霧の色にする</summary>
		bool fromSky = false;

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
	};

	//=============================================================================
	// PostProcess 部品
	//=============================================================================


	/// <summary>
	/// 画面に出す前の仕上げ（露出・トーンマップ・ブルームと、画面の効果）。最初の1つが使われます。
	/// </summary>
	/// <remarks>
	/// ECS のゲームの絵は線形の HDR（1 を超える明るさを持てる）で描くので、部品が無くても既定の値で仕上げます。
	/// `tonemap` は "aces" / "reinhard" / "none"。効果は JSON で効果ごとのまとまり（`"vignette": { "intensity": 0.3 }`）で、
	/// **強さ（intensity）0 で切れる**。色のキーは sRGB で書く（シェーダへ送るときに線形に直す）。
	/// 演出で一瞬だけ足すのは C# の `PostEffects.Kick`（部品の値は書き換えない。`World::PostEffectKicks`）。
	/// 旧い平らなキー（`bloom: true` と `bloomThreshold` など）も読める。保存は新しい形。
	/// </remarks>
	class PostProcessComponent : public IComponent {
	public:
		float exposure = 1.0f;
		std::string tonemap = "aces";
		/// <summary>明るい所のにじみ</summary>
		struct Bloom {
			float intensity = 0.15f;
			/// <summary>これより明るい所がにじむ</summary>
			float threshold = 1.0f;
			/// <summary>にじみの広がり（拡大のときに見る範囲）</summary>
			float radius = 1.0f;
		} bloom;
		/// <summary>色の調整（トーンマップの前、線形の HDR で掛ける）</summary>
		struct ColorGrading {
			/// <summary>0 = 白黒、1 = そのまま、2 = 倍の鮮やかさ</summary>
			float saturation = 1.0f;
			/// <summary>中間の灰（0.18）を中心に明暗の差を広げる。1 = そのまま</summary>
			float contrast = 1.0f;
			/// <summary>色温度。−1 = 青く（寒色）、+1 = 黄色く（暖色）</summary>
			float temperature = 0.0f;
			/// <summary>色味。−1 = 緑、+1 = 赤紫</summary>
			float tint = 0.0f;
			/// <summary>全体に掛ける色（sRGB）</summary>
			MyMath::Vector3 filterColor = { 1.0f, 1.0f, 1.0f };
		} colorGrading;
		/// <summary>画面の端を暗く（color の色に）する</summary>
		struct Vignette {
			/// <summary>0 = なし、1 = 四隅が color になる</summary>
			float intensity = 0.0f;
			/// <summary>暗くなり始める所。大きいほど中心から広く、なめらかに暗くなる（0〜1）</summary>
			float smoothness = 0.5f;
			MyMath::Vector3 color = { 0.0f, 0.0f, 0.0f };
		} vignette;
		/// <summary>色のずれ（レンズの色収差）。画面の端ほど赤と青が外と内へずれる</summary>
		struct ChromaticAberration {
			/// <summary>0 = なし、1 = 四隅で画面の幅の約 2% ずれる</summary>
			float intensity = 0.0f;
		} chromaticAberration;
		/// <summary>中心へ流れるぼかし（必殺技・加速の演出）</summary>
		struct RadialBlur {
			/// <summary>ぼかす長さ。中心までの距離に対する割合（0.2 で 2 割）。0 = なし</summary>
			float intensity = 0.0f;
			/// <summary>流れの中心（画面の割合。左上が 0,0）</summary>
			MyMath::Vector2 center = { 0.5f, 0.5f };
		} radialBlur;
		/// <summary>フィルムの粒（ざらつき）</summary>
		struct Grain {
			/// <summary>0 = なし。0.2〜0.4 くらいがほどよい</summary>
			float intensity = 0.0f;
			/// <summary>粒の大きさ（画素）</summary>
			float size = 1.5f;
		} grain;
		/// <summary>画面を色で覆う（白いフラッシュ・赤い被弾・暗転）。トーンマップの後に重ねる</summary>
		struct Flash {
			/// <summary>0 = なし、1 = 全部 color</summary>
			float intensity = 0.0f;
			MyMath::Vector3 color = { 1.0f, 1.0f, 1.0f };
		} flash;

		struct Runtime {
			/// <summary>`tonemap` が知らない名前だったことを報告したか</summary>
			bool reported = false;
		} runtime;

		void Load(const nlohmann::json& json) override;
		nlohmann::json Save() const override;
	};
}
