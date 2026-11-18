#pragma once
#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

#include "externals/nlohmann/json.hpp"

#include "Math/MyMath.h"

/// エフェクトのファイル（`resources/effects/**/名前.effect.json`）の中身。**読むだけで GPU を知らない**（MVC の Model）。
///
/// 形は Effekseer と同じ「ノードの木」。1つのノード＝1つの出口で、子は親の粒1つごとに出る。
/// 時間はフレーム（1/60 秒）が基本で、キーに単位を書く（`lifeFrames` / `lifeSeconds`）。中ではフレームで持つ。
/// 詳しくは `docs/design/effects.md`。

namespace EwanEngine {

	//=============================================================================
	// 緩急と乱数
	//=============================================================================


	/// <summary>寿命の中での緩急（始め→終わりの形で使う）</summary>
	enum class EffectEase { kLinear, kIn, kOut, kInOut };

	/// <summary>粒ごとに決まる乱数。種（粒の種 × 値の番号）から作るので、同じ種なら何度でも同じ値になる</summary>
	float EffectRandom01(uint32_t seed, uint32_t salt);

	//=============================================================================
	// EffectValue（値の4つの形）
	//=============================================================================


	/// <summary>
	/// 値の4つの形。大きさ・色・速さなど、ノードの値は全部これで書く。
	/// </summary>
	/// <remarks>
	/// | JSON | 形 |
	/// |---|---|
	/// | `1.5` / `[1, 0, 0]` | 固定 |
	/// | `{"random": [a, b]}` | 範囲（粒が出るときに a〜b から1つ） |
	/// | `{"from": a, "to": b, "ease": "out"}` | 寿命の始め → 終わり（a・b も `{"random": ...}` にできる） |
	/// | `{"curve": [[0, a], [0.3, b], [1, c]]}` | 寿命（0〜1）の点を直線でつなぐ |
	///
	/// T は float・Vector3・Vector4（色。範囲は2色の間を1つの割合で混ぜる）。
	/// </remarks>
	template <class T>
	struct EffectValue {
		enum class Kind { kFixed, kRandom, kFromTo, kCurve };
		Kind kind = Kind::kFixed;
		/// <summary>固定・範囲・始め（から）。範囲でなければ a だけ使う</summary>
		T a{};
		T b{};
		bool fromRandom = false;
		/// <summary>終わり（まで）。toRandom なら c〜d</summary>
		T c{};
		T d{};
		bool toRandom = false;
		EffectEase ease = EffectEase::kLinear;
		/// <summary>曲線の点（寿命の割合・値）。割合の小さい順</summary>
		std::vector<std::pair<float, T>> keys;
		/// <summary>乱数を値ごとに変える番号（読むときに振る）</summary>
		uint32_t salt = 0;

		EffectValue() = default;
		explicit EffectValue(const T& fixed) : a(fixed) {}

		/// <summary>寿命の割合 t（0〜1）での値。seed は粒の種</summary>
		T Evaluate(float t, uint32_t seed) const;
		/// <summary>寿命で変わらない形か（固定・範囲）</summary>
		bool IsConstant() const { return kind == Kind::kFixed || kind == Kind::kRandom; }
		/// <summary>固定か範囲のときの、いちばん大きい値（寿命の見積もり）</summary>
		float MaxConstant() const requires std::is_same_v<T, float> { return kind == Kind::kRandom ? (std::max)(a, b) : a; }
	};

	//=============================================================================
	// EffectSpawn（出方）
	//=============================================================================


	/// <summary>出方（いつから・何個・どの間隔で）。時間はフレーム</summary>
	struct EffectSpawn {
		float delayFrames = 0.0f;
		/// <summary>出す数の合計。-1 で終わり無く出し続ける</summary>
		int count = 1;
		/// <summary>出す間隔。0 なら delay の時に count 個まとめて</summary>
		float intervalFrames = 0.0f;
		/// <summary>1回の間隔に出す数</summary>
		int perSpawn = 1;
	};

	//=============================================================================
	// EffectShape（出る場所と向き）
	//=============================================================================


	/// <summary>出る場所と向き。場所は親（エンティティか親の粒）のローカル</summary>
	struct EffectShape {
		enum class Type { kPoint, kSphere, kCircle, kBox, kModel };
		Type type = Type::kPoint;
		float radius = 0.0f;
		/// <summary>球・円の面の上だけに出す（中を埋めない）</summary>
		bool surface = false;
		/// <summary>箱の大きさ。model のときはモデルの倍率</summary>
		MyMath::Vector3 boxSize = { 1.0f, 1.0f, 1.0f };
		/// <summary>model の形の名前（表面から出す。GPU のノードだけ）。radial なら面の向きへ飛ぶ</summary>
		std::string model;
		MyMath::Vector3 offset = { 0.0f, 0.0f, 0.0f };
		/// <summary>速さの向き。spreadDegrees の円すいの中から選ぶ（180 で全方向）</summary>
		MyMath::Vector3 direction = { 0.0f, 1.0f, 0.0f };
		float spreadDegrees = 0.0f;
		/// <summary>true なら向きは「出た場所の中心から外へ」（円に広がる火花）</summary>
		bool radial = false;
	};

	//=============================================================================
	// EffectRenderer（描き方と見た目）
	//=============================================================================


	/// <summary>
	/// 描き方と見た目の項目。描き方は sprite（板の粒）・ring（広がる輪）・model（glb を粒として）・ribbon（粒をつないだ帯）・none（描かない）。
	/// </summary>
	struct EffectRenderer {
		enum class Type { kNone, kSprite, kRing, kModel, kRibbon };
		Type type = Type::kSprite;
		/// <summary>空なら形に合わせたやわらかい形（板は丸・輪と帯は幅の真ん中が濃い帯・モデルは白）。"engine:..." はエンジンの resources、それ以外はゲームのフォルダから</summary>
		std::string texture;
		/// <summary>"add"（加算・光）か "normal"（半透明・煙）</summary>
		std::string blend = "add";
		/// <summary>
		/// sprite: "camera"（カメラを向く）か "velocity"（動く向きに伸びる。線の火花）。
		/// ribbon: "camera"（幅がカメラを向く）か "local"（幅が粒の上（+Y）の向き。剣の軌跡）
		/// </summary>
		std::string align = "camera";
		/// <summary>sprite の velocity のとき、速さ × この秒だけ長く伸ばす</summary>
		float stretchSeconds = 0.05f;

		/// <summary>model の名前（MeshRenderer と同じ。"engine:sphere" か、ゲームの resources/名前/名前.glb）</summary>
		std::string model;

		/// <summary>ring の内と外の半径（m）と、開き（度。360 で丸ごと、小さくすると扇）。粒のローカルの XZ（寝た輪）</summary>
		EffectValue<float> innerRadius{ 0.4f };
		EffectValue<float> outerRadius{ 0.5f };
		EffectValue<float> arcDegrees{ 360.0f };

		// --- 見た目の項目（どの描き方にも効く） ---
		/// <summary>絵を流す速さ（1 秒に絵の何枚分）。帯の絵を流して炎や斬撃の勢いを出す</summary>
		MyMath::Vector2 uvScroll = { 0.0f, 0.0f };
		/// <summary>パラパラ漫画。絵を columns × rows に切り、count 枚（0 なら全部）を順に出す</summary>
		int flipbookColumns = 1;
		int flipbookRows = 1;
		int flipbookCount = 0;
		/// <summary>true なら寿命の間に1回通す。false なら flipbookFps で繰り返す</summary>
		bool flipbookOverLife = true;
		float flipbookFps = 30.0f;
		/// <summary>溶けて消える（ノードの dissolve が 0〜1）の縁の幅・色（sRGB）・明るさ</summary>
		float dissolveEdgeWidth = 0.05f;
		MyMath::Vector3 dissolveEdgeColor = { 1.0f, 0.6f, 0.2f };
		float dissolveEdgeIntensity = 4.0f;
		/// <summary>縁だけ光る（model と ring。面がカメラに対して横を向く所ほど明るい）。0 で無し。大きいほど縁が細い</summary>
		float rimPower = 0.0f;
		float rimIntensity = 2.0f;
		/// <summary>true なら縁ほど不透明（真ん中が透ける。バリア・霊体）</summary>
		bool rimAlpha = false;

		bool IsFlipbook() const { return flipbookColumns > 1 || flipbookRows > 1; }
	};

	//=============================================================================
	// EffectForces（粒に掛かる力）
	//=============================================================================


	/// <summary>粒に掛かる力（GPU のノードだけ。CPU には無い）。全部 0 なら何も起きない</summary>
	struct EffectForces {
		/// <summary>空気の抵抗（1 秒に力で付いた速度の何割を失うか）</summary>
		float drag = 0.0f;
		/// <summary>風の速度と、その速度へ寄る強さ（1 秒あたり）</summary>
		MyMath::Vector3 windVelocity = { 0.0f, 0.0f, 0.0f };
		float windStrength = 0.0f;
		/// <summary>渦。出た時の親の場所 + center のまわりを、軸に沿って回す力と、中心へ引く力（m/秒²）</summary>
		MyMath::Vector3 vortexAxis = { 0.0f, 1.0f, 0.0f };
		MyMath::Vector3 vortexCenter = { 0.0f, 0.0f, 0.0f };
		float vortexStrength = 0.0f;
		float vortexPull = 0.0f;
		/// <summary>カールノイズ（渦を巻く流れ）の強さ（m/秒²）・細かさ（1 m に何回うねるか）・場の流れる速さ</summary>
		float curlStrength = 0.0f;
		float curlScale = 1.0f;
		float curlSpeed = 0.5f;
		/// <summary>床（ワールドの高さ）。kBounce は跳ね返る・kKill は当たったら消える。ゲームの当たり判定とは関係ない</summary>
		enum class Floor { kNone, kBounce, kKill };
		Floor floor = Floor::kNone;
		float floorHeight = 0.0f;
		float floorBounce = 0.5f;
		float floorFriction = 0.2f;
	};

	//=============================================================================
	// EffectNode（ノード1つ）
	//=============================================================================


	/// <summary>ノード1つ（＝出口1つ）</summary>
	struct EffectNode {
		std::string name;
		EffectSpawn spawn;
		EffectShape shape;
		/// <summary>"spawn"（出た所から親と離れて動く。軌跡が残る）か "always"（親に付いて動く）</summary>
		bool followAlways = false;
		/// <summary>粒を GPU で動かす（"simulation": "gpu"。数万粒）。子を持たない sprite だけ、follow は spawn だけ。`docs/design/effects.md`</summary>
		bool gpu = false;
		EffectForces forces;

		/// <summary>寿命（フレーム）。固定か範囲</summary>
		EffectValue<float> lifeFrames{ 60.0f };
		/// <summary>向きに沿った速さ（m/秒）。寿命で変えると減速・加速</summary>
		EffectValue<float> speed{ 0.0f };
		/// <summary>足す速度（m/秒。親のローカル）</summary>
		EffectValue<MyMath::Vector3> velocity{ MyMath::Vector3{ 0.0f, 0.0f, 0.0f } };
		/// <summary>重力（m/秒²。ワールド）</summary>
		MyMath::Vector3 gravity = { 0.0f, 0.0f, 0.0f };
		/// <summary>大きさ（m。板の一辺）</summary>
		EffectValue<float> size{ 0.2f };
		/// <summary>sprite の画面の中での回転（度）</summary>
		EffectValue<float> rotation{ 0.0f };
		/// <summary>ring・model・ribbon（local）の向き（度のオイラー角、X → Y → Z。親の向きに重ねる）。寿命で変えると回る</summary>
		EffectValue<MyMath::Vector3> angles{ MyMath::Vector3{ 0.0f, 0.0f, 0.0f } };
		/// <summary>ring・model の伸び（size に掛ける。斬撃の形を平たくする）</summary>
		EffectValue<MyMath::Vector3> scale{ MyMath::Vector3{ 1.0f, 1.0f, 1.0f } };
		/// <summary>溶けて消える割合（0 = そのまま、1 = 全部消える）。寿命で 0 → 1 にすると端から崩れて消える</summary>
		EffectValue<float> dissolve{ 0.0f };
		/// <summary>色（sRGB と不透明度。0〜1）</summary>
		EffectValue<MyMath::Vector4> color{ MyMath::Vector4{ 1.0f, 1.0f, 1.0f, 1.0f } };
		/// <summary>明るさの倍率。1 を超えるとブルームでにじむ</summary>
		EffectValue<float> intensity{ 1.0f };

		EffectRenderer renderer;
		/// <summary>子のノードの番号（EffectAsset::nodes の中）</summary>
		std::vector<uint32_t> children;
		/// <summary>親のノードの番号。根（エンティティから出る）なら -1</summary>
		int parent = -1;
	};

	//=============================================================================
	// EffectAsset（エフェクトのファイル1つ）
	//=============================================================================


	/// <summary>エフェクトのファイル1つ</summary>
	struct EffectAsset {
		std::string name;
		std::string path;
		/// <summary>"game"（スロー・ヒットストップが効く）・"ignoreHitStop"（スローだけ効く）・"unscaled"（どちらも効かない）</summary>
		std::string time = "game";
		/// <summary>全部のノード。親が先（読んだ順）。根のノードは parent が -1</summary>
		std::vector<EffectNode> nodes;
		std::vector<uint32_t> roots;

		/// <summary>
		/// JSON から読む。知らないキー・形の違う値は problems に書く（読める所は読む）
		/// </summary>
		static std::shared_ptr<EffectAsset> Parse(const nlohmann::json& json, const std::string& name, const std::string& path,
			std::vector<std::string>& problems);
	};

	//=============================================================================
	// EffectLibrary（エフェクトを名前で引く表）
	//=============================================================================


	/// <summary>
	/// エフェクトを名前で引く表（`resources/effects/` の中の `名前.effect.json`。フォルダは名前に含めない）。
	/// </summary>
	/// <remarks>
	/// 読んだ物は覚えておき、**ファイルが書き換わったら読み直す**（`Poll`。手で JSON を直すと、動いているエフェクトがやり直しで変わる）。
	/// 見つからない・読めないときは1回だけ問題として報告する。
	/// </remarks>
	namespace EffectLibrary {
		inline constexpr const char* kFolder = "resources/effects";
		inline constexpr const char* kExtension = ".effect.json";

		struct Entry {
			std::string name;
			std::string path;
			/// <summary>同じ名前のファイルが2つ以上ある（名前では引けない）</summary>
			bool duplicate = false;
		};
		/// <summary>フォルダの中の全部（名前の順）</summary>
		std::vector<Entry> List();

		/// <summary>名前で引く。無い・読めなければ nullptr（理由は問題として1回だけ報告）</summary>
		std::shared_ptr<const EffectAsset> Get(const std::string& name);

		/// <summary>読んだファイルの書き換えを見る。読み直した物があれば true</summary>
		bool Poll();

		/// <summary>読み直しの回数（動いているエフェクトが、自分の持っている物が古いか比べる）</summary>
		uint32_t Version();

		/// <summary>覚えている物を全部忘れる（テスト・シーンの読み直し用）</summary>
		void Clear();
	}
}
