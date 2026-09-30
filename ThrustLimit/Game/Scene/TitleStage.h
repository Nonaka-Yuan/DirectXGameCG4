#pragma once
#include "EwanEngine.h"
#include "SceneUi.h"
#include "Game/Effect/ThrusterEffect.h"
#include <memory>
#include <string>
#include <vector>

/// <summary>
/// タイトルの絵に焚くバーニア1組ぶん。
/// </summary>
/// <remarks>
/// **絵は骨を持たない静止メッシュなので、ノズルを吊るすボーンがありません。**
/// 代わりに置き場所をここで持ちます。
///
/// 噴き方（粒の数・色・寿命・ノズルの並び）は**戦闘とまったく同じもの**を使います
/// （`resources/effects/&lt;machine&gt;.json`）。**タイトルだけ別の噴き方にしたいなら、
/// そのJSONをコピーして別名にし、`machine` にその名前を入れてください。**
/// 同じ名前を指したまま調整すると、戦闘中の同じ機体まで一緒に変わります。
/// </remarks>
struct TitleThruster {
	/// <summary>噴き方を引く機体名（`resources/effects/&lt;名前&gt;.json`）</summary>
	std::string machine = "Glaze";

	/// <summary>
	/// ノズルの根元。**絵（`.glb`）の座標系**で置きます。
	/// </summary>
	/// <remarks>
	/// モデルの位置・回転・スケールを通した後の場所に出るので、
	/// **絵を回しても噴射は付いてきます。**
	/// なお読み込みでXが反転するので、Blenderで見た左右とは逆です
	/// （画面を見ながらImGuiで詰めるのが早いです）。
	/// </remarks>
	MyMath::Vector3 position{ 0.0f, 0.0f, 0.0f };

	/// <summary>噴く向き（ラジアン）。モデルの向きに足されます</summary>
	float yaw = 0.0f;

	/// <summary>
	/// 強さ。**0で消えます。**
	/// </summary>
	/// <remarks>
	/// 戦闘では移動状態から引く値です（上昇1.0 / BD1.6 / ステップ1.0）。
	/// 置物には状態が無いので、ここで直接指定します。
	/// </remarks>
	float intensity = 1.0f;
};

/// <summary>
/// タイトルに映す `.glb` の置き方と、それを撮るカメラ。
/// </summary>
/// <remarks>
/// **Blenderで組んだ絵をそのまま出すためのものです。** 機体1体ぶんではなく、
/// ポーズを付けて並べた「1枚の絵」を1ファイルとして読みます。
///
/// 位置と画角をここに持つのは、**書き出し直さずに構図を詰められるようにする**ためです。
/// Blenderのカメラは読みません（`Model` がカメラを読まないので、glbに入れても無視されます）。
/// `Scene Layout → Title Stage` で動かして `Save Layout` してください。
/// </remarks>
struct TitleStageParams {
	/// <summary>
	/// 読むモデルの名前。`resources/&lt;名前&gt;/&lt;名前&gt;.glb` を探します。
	/// </summary>
	/// <remarks>
	/// **空にするか、ファイルが無ければ何も映しません**（起動はできます）。
	/// 機体と同じ約束なので、置き場所も `resources/` の下で揃います。
	/// </remarks>
	std::string model = "TitleScene";

	// --- 置き方 ---
	MyMath::Vector3 position{ 0.0f, 0.0f, 0.0f };
	MyMath::Vector3 rotation{ 0.0f, 0.0f, 0.0f };
	float scale = 1.0f;

	// --- カメラ ---
	MyMath::Vector3 cameraPosition{ 0.0f, 8.0f, -18.0f };
	MyMath::Vector3 cameraRotation{ 0.15f, 0.0f, 0.0f };

	/// <summary>縦方向の画角（度）。小さくすると望遠になり、パースが弱くなります</summary>
	float fovDegrees = 35.0f;

	/// <summary>
	/// 空を沈める幕。**空の直後・機体より前**に敷きます。
	/// </summary>
	/// <remarks>
	/// **ロゴを読ませるためのものです。** 空が明るいと、上に載る水色の `THRUST` が沈みます。
	///
	/// 機体より先に描くので、**暗くなるのは空だけで、機体は明るいまま残ります**
	/// （スプライトは深度テストOFFなので、後から描く3Dが必ず上に来ます）。
	/// 画面全体を沈めたいなら、`SceneManager` 側のスプライトとして描いてください。
	///
	/// - `color` の**アルファが濃さ**です。**0にすると描きません**（オフ）
	/// - `texture` が空なら一様な幕。**グラデーションやビネットのPNGを指定すれば
	///   そのまま使えます**（上だけ暗く落とす、など）
	/// </remarks>
	SceneRect veil{ { 0.0f, 0.0f }, { 1920.0f, 1080.0f }, "", { 0.0f, 0.0f, 0.05f, 0.35f } };

	/// <summary>
	/// 焚くバーニア。**空でも構いません**（何も出ないだけです）。
	/// </summary>
	/// <remarks>
	/// 1つにつき `ThrusterEffect` が1つ、つまり**ノズルの数だけGPUParticleが増えます。**
	/// 機体1体につき1つ置く想定です。
	/// </remarks>
	std::vector<TitleThruster> thrusters;

	/// <summary>
	/// 1フレームあたり何ラジアン回すか（Y軸）。0で止まります。
	/// </summary>
	/// <remarks>
	/// **既定は0です。** ポーズを決めて作った絵は、回すと決めた角度から外れます。
	/// 回したいときだけ入れてください（0.001 でおよそ100秒で1周）。
	/// </remarks>
	float spinPerFrame = 0.0f;
};

/// <summary>
/// タイトルの背景（戦闘と同じ空 ＋ `.glb` を1つ読んで映す絵）。
/// </summary>
/// <remarks>
/// **戦場（`BattleWorld`）とは無関係です。** 機体もAIも動かしません。
/// ライトは `BattleWorld::Initialize` が設定した既定のものをそのまま使います
/// （`Model::SetDefaultDirectionalLight`。全モデル共通の静的な設定です）。
///
/// 空は `Skybox` を自前で1つ持ちます。`BattleWorld` のものを借りないのは、
/// タイトルが戦場の中身に触らずに済むようにするためです。**テクスチャは
/// `DefaultEnvironmentMapPath()` で戦闘と同じものを指しているので、空は一致します**
/// （`TextureManager` がパスでキャッシュするので、読み込みも2回になりません）。
/// </remarks>
class TitleStage {
public:
	/// <summary>
	/// 空を用意して、モデルを読みます。**`.glb` が無ければ空だけになります**（落ちません）。
	/// </summary>
	/// <remarks>
	/// `Model::CreateFromGLTF` は読めないと assert で止まるので、先に存在を確かめます。
	/// 素材より先にパスだけ書いておけるようにするためです。
	/// </remarks>
	void Initialize(const TitleStageParams& params);

	/// <summary>`.glb` が読めているか。false でも空は出ます。</summary>
	bool IsReady() const { return model_ != nullptr; }

	/// <summary>読み込みをやり直します（絵を差し替えた後に使います）。</summary>
	void Reload(const TitleStageParams& params);

	void Update(const TitleStageParams& params);

	/// <summary>スプライトより先に呼びます（UIはこの上に載ります）。</summary>
	/// <remarks>空 → 絵 の順です。空は深度を書かないので、絵は必ず手前に出ます。</remarks>
	void Draw();

	/// <summary>今読んでいるファイル。読めていなければ空</summary>
	const std::string& GetLoadedPath() const { return loadedPath_; }

private:
	/// <summary>`resources/&lt;名前&gt;/&lt;名前&gt;.glb`（無ければ `.gltf`）。どちらも無ければ空</summary>
	static std::string FindModelFile(const std::string& modelName);

	/// <summary>
	/// 噴射の数と機体名を設定に合わせ直します。
	/// </summary>
	/// <remarks>
	/// ImGuiで増減・名前の変更ができるので、毎フレーム見比べて追従します。
	/// 変化が無いフレームは何もしません（`ThrusterEffect::SyncEmitters` と同じ考え方）。
	/// </remarks>
	void SyncThrusters(const TitleStageParams& params);

	/// <summary>置き場所を組み立てて、1フレームぶん焚きます。</summary>
	void UpdateThrusters(const TitleStageParams& params);

	/// <summary>戦闘と同じ空。**絵が無くてもこれだけは出ます**</summary>
	std::unique_ptr<EwanEngine::Skybox> skybox_;

	/// <summary>空を沈める幕。空と機体のあいだに敷きます</summary>
	SceneSprite veil_;

	/// <summary>焚いているバーニア。`params.thrusters` と1対1で並びます</summary>
	std::vector<std::unique_ptr<ThrusterEffect>> thrusters_;
	/// <summary>今読んでいる機体名。変わったら作り直すための控え</summary>
	std::vector<std::string> thrusterMachines_;

	std::unique_ptr<EwanEngine::Model> model_;
	EwanEngine::WorldTransform transform_;
	EwanEngine::Camera camera_;

	std::string loadedPath_;

	/// <summary>回転させる場合の累積角。`spinPerFrame` が0なら動きません</summary>
	float spinAngle_ = 0.0f;

	/// <summary>幕の濃さ。0なら描画そのものを飛ばします</summary>
	float veilAlpha_ = 0.0f;
};
