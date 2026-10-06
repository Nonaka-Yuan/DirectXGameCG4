#pragma once
#include "EwanEngine.h"
#include "HudLayout.h"
#include "LockOnSystem.h"
#include <array>
#include <memory>

class Character;

/// <summary>
/// バトル中の画面表示をまとめて持つクラス。
/// </summary>
/// <remarks>
/// ロックオン枠・ミニマップに加えて、自機のHP／ブースト／ダウン値／弾数と
/// 相手のHPまでここで面倒を見ます。**UIは全部このクラスに置いてください。**
/// レイアウトを詰めるときに複数のファイルを行き来しないで済むようにするためです。
///
/// 1v多数では画面外からの攻撃が理不尽になりやすいため、
/// **画面左上のミニマップは装飾ではなく必須の情報表示です**（EXVSのレーダー）。
/// 以前は画面端に矢印を出していましたが、囲まれている状況が読み取れないので
/// レーダーに置き換えました。**範囲外の相手を消さないでください**
/// （`HudLayout::minimapClampOutside`）。どちらから来ているか分からなくなります。
///
/// **絵は `resources/BattleHud/` に置いてあります。**（ロックオン3種・HP枠・ブースト枠・
/// 武装枠・数字シート）。置き場所と大きさは `HudLayout` に集めてあり、
/// `Battle Debug → HUD Layout` から実行中に動かして、そのままJSONへ保存できます。
///
/// 描画は2系統に分かれます。**絵は `Sprite`、ゲージの中身は `ShapeDrawer`**。
/// `ShapeDrawer` は「Update で積んで Draw のパスで流す」即時モードなので、
/// **ゲージを積むコードは Update の中にあります**（Draw ではありません）。
/// 枠の絵はゲージの中身より下に来る必要があるので、描画は3段に分けてください。
///
///   battleHud_.DrawConsoles();                  枠の絵
///   ShapeDrawer::GetInstance()->ExecuteDraw();  ゲージの中身
///   battleHud_.Draw();                          ロックオン枠・数字
/// </remarks>
class BattleHud {
public:
	void Initialize();

	/// <summary>
	/// マーカーの位置と色、ゲージ・数字の中身を1フレーム分決めます。
	/// </summary>
	/// <param name="player">自機。nullptr なら自機まわりの表示を省きます</param>
	void Update(const EwanEngine::Camera& camera, const LockOnSystem& lockOn, const Character* player);

	/// <summary>
	/// 操作説明をXboxの絵で出すか、キーボードの絵で出すか。
	/// </summary>
	/// <remarks>
	/// `PlayerController::GetLastDevice()` をそのまま流し込む想定です。
	/// **HUDは入力を読みません。** 読ませると、UIが機体の操作系に紐づいてしまいます。
	/// </remarks>
	void SetUsesGamepad(bool usesGamepad) { useGamepadGuide_ = usesGamepad; }

	/// <summary>
	/// HPの表示値をリセットします（やり直しのとき）。
	/// </summary>
	/// <remarks>
	/// HPの数字は目標値へ少しずつ寄せる補間を持っています。**戻さないと、
	/// やり直した直後に前回の残量から満タンへ回復していくアニメーションが出ます。**
	/// 次のフレームで実際のHPから起こし直させるため、ここでは「未設定」に戻すだけです。
	/// </remarks>
	void ResetCounters();

	/// <summary>ゲージの中身より下に敷く枠の絵。Sprite::PreDraw と PostDraw の間で呼びます。</summary>
	void DrawConsoles();

	/// <summary>ロックオン枠・ミニマップの自機・数字。ゲージの中身より後に呼びます。</summary>
	void Draw();

	void DrawImGui();

	/// <summary>ワールド座標をスクリーン座標へ変換した結果</summary>
	struct ScreenPoint {
		MyMath::Vector2 position;  ///< スクリーン座標（画面内のときだけ意味を持つ）
		bool isVisible;            ///< 画面内に映っているか
	};

	/// <summary>
	/// ワールド座標をスクリーン座標へ変換します。
	/// </summary>
	/// <remarks>
	/// カメラの後ろにいる相手は透視除算が暴れるので、投影する前に弾いて
	/// isVisible=false を返します。敵の頭上に何かを出すときはここを使ってください。
	/// </remarks>
	static ScreenPoint WorldToScreen(const MyMath::Vector3& world, const EwanEngine::Camera& camera);

private:
	/// <summary>自機のHP・ブースト・ダウン値を積みます。</summary>
	void UpdatePlayerGauges(const Character& player);

	/// <summary>
	/// 弾数を持つ武装を並べて、残弾と「次の1発まで」を積みます。
	/// </summary>
	/// <remarks>
	/// 技表を回して弾数を持つものだけ拾うので、JSONに武装を足せば行が増えます。
	/// UI側に武装の一覧を持たせないでください（機体ごとに違うため）。
	/// </remarks>
	void UpdatePlayerAmmo(const Character& player);

	/// <summary>
	/// 武装の枠の絵を、持っている武装の数だけ敷きます。
	/// </summary>
	/// <remarks>
	/// **`UpdatePlayerAmmo` の後に呼んでください。** 何本並ぶかはあちらが数えます。
	/// ずれは弾数の行と同じ `ammoRowOffset` を使うので、数字と枠が離れません。
	/// </remarks>
	void UpdateWeaponConsoles();

	/// <summary>
	/// 操作説明の位置を決めます。
	/// </summary>
	/// <remarks>
	/// **`UpdatePlayerAmmo` の後に呼んでください。** 武装のボタンは弾数の行に添えるので、
	/// 何本並ぶかがあちらで決まります。
	/// </remarks>
	void UpdateControlGuide();

	/// <summary>ロックオン枠の右上に相手のHPを積みます。</summary>
	void UpdateEnemyHp(const Character& enemy, const MyMath::Vector2& markerCenter, float markerSize, bool isTarget);

	/// <summary>
	/// 表示中の数字を目標値へ1フレームぶん寄せます。
	/// </summary>
	/// <remarks>
	/// 割合で詰めつつ、最低速度も持たせています。割合だけだと残り数点で
	/// 止まって見え、最低速度だけだと大きな被弾がいつまでも減り続けます。
	/// </remarks>
	float AdvanceCount(float current, float target) const;

	/// <summary>
	/// 相手ごとの表示値を進めます。初めて見た相手はいきなり本当の値から始めます。
	/// </summary>
	/// <remarks>
	/// 画面に映っていない間に受けたダメージまで演出すると、視界に入った瞬間に
	/// 減り始めて「今その相手を殴った」ように見えてしまいます。
	/// </remarks>
	float AdvanceEnemyHpCount(const Character& enemy, float target);

	/// <summary>このフレームに出番が無かった相手の表示値を捨てます。</summary>
	void ReleaseUnusedHpCounts();

	/// <summary>
	/// 画面左上のミニマップを積みます。
	/// </summary>
	/// <remarks>
	/// 自機は中心・上向きで固定し、まわりの相手のほうを回します。
	/// **自機を動かさないのは、レーダーを見る目的が「相手がどっちにいるか」だからです。**
	/// </remarks>
	void UpdateMinimap(const EwanEngine::Camera& camera, const LockOnSystem& lockOn, const Character& player);

	/// <summary>
	/// レーダーの「上」をどの向きに合わせるかを返します（ラジアン）。
	/// </summary>
	float GetMinimapYaw(const EwanEngine::Camera& camera, const Character& player) const;

	/// <summary>
	/// ワールド座標をレーダー上のスクリーン座標へ落とします。
	/// </summary>
	/// <param name="outIsClamped">範囲外で縁に貼り付けたら true</param>
	/// <returns>置いてよければ true。範囲外かつ貼り付けない設定なら false</returns>
	bool WorldToMinimap(const MyMath::Vector3& world, const MyMath::Vector3& playerPosition,
		float yaw, MyMath::Vector2& out, bool& outIsClamped) const;

	/// <summary>枠の絵1枚の位置と大きさを反映します。</summary>
	static void ApplyRect(EwanEngine::Sprite* sprite, const HudRect& rect);

	// --- 数字 ---

	/// <summary>
	/// 数を1つ積みます。数字シートを使うか7セグメントで描くかは HudLayout が決めます。
	/// </summary>
	/// <param name="leftTop">左上。右揃えにしたい場合は PushNumberRight を使ってください</param>
	void PushNumber(int value, const MyMath::Vector2& leftTop, const HudText& style,
		const MyMath::Vector4& color, int minDigits = 1);

	/// <summary>右端を指定して数を積みます。桁が増えても右端が動きません。</summary>
	void PushNumberRight(int value, const MyMath::Vector2& rightTop, const HudText& style,
		const MyMath::Vector4& color, int minDigits = 1);

	/// <summary>数字シートから1文字ぶん切り出してスプライトを1枚積みます。</summary>
	void PushDigitSprite(int digit, const MyMath::Vector2& leftTop, const HudText& style,
		const MyMath::Vector4& color);

	/// <summary>
	/// 1文字ぶんの表示幅。
	/// </summary>
	/// <remarks>
	/// 1文字ずつ切り出す設定のときは、**シート上のコマの縦横比をそのまま使います**
	/// （`1` を `8` と同じ幅に引き伸ばすと字が太って見えるため）。
	/// 等分割のときは HudText::aspect の一定幅です。
	/// </remarks>
	float DigitWidth(int digit, const HudText& style) const;

	/// <summary>字数ぶんの横幅。右揃えの位置決めに使います。</summary>
	float NumberWidth(const int* digits, int count, const HudText& style) const;

	uint32_t whiteHandle_ = 0;

	// --- 絵 ---
	uint32_t lockRedHandle_ = 0;
	uint32_t lockGreenHandle_ = 0;
	uint32_t lockYellowHandle_ = 0;
	uint32_t hpConsoleHandle_ = 0;
	uint32_t boostConsoleHandle_ = 0;
	uint32_t weaponConsoleHandle_ = 0;
	uint32_t numbersHandle_ = 0;

	// --- 操作説明 ---
	/// <summary>
	/// 右上のまとまり。Xboxとキーボードで**絵だけ**差し替えます。
	/// </summary>
	/// <remarks>
	/// 位置も大きさも共通なので、スプライトは1枚で足ります（描くときに番号を選ぶだけ）。
	/// </remarks>
	uint32_t guideXboxHandle_ = 0;
	uint32_t guideKeyboardHandle_ = 0;

	/// <summary>
	/// 武装の行に添えるボタンの絵。**弾数の行の順に並べます。**
	/// </summary>
	/// <remarks>
	/// 1行目がメイン射撃、2行目がサブ射撃。`kAllActionInputs` の並び（Shot → Sub → …）に
	/// 対応しているので、武装を増やしたらここにも足してください。
	/// **足し忘れると、その行だけアイコンが出ません**（落ちはしません）。
	/// </remarks>
	std::array<uint32_t, 2> promptXboxHandles_{};
	std::array<uint32_t, 2> promptKeyboardHandles_{};

	/// <summary>今どちらの絵を出すか。`PlayerController` が最後に触ったデバイス</summary>
	bool useGamepadGuide_ = false;

	/// <summary>実行中に位置を詰めるためのレイアウト。JSONへ保存できます</summary>
	HudLayout layout_;

	/// <summary>枠の絵。1枚ずつしか出ないので使い回しません</summary>
	std::unique_ptr<EwanEngine::Sprite> hpConsole_;
	std::unique_ptr<EwanEngine::Sprite> boostConsole_;

	/// <summary>
	/// 武装の枠の絵。**武装1つにつき1枚**を、`ammoRowOffset` ぶんずらして敷きます。
	/// </summary>
	/// <remarks>
	/// **1枚を使い回して位置を変えながら何度も描くことはできません。**
	/// Sprite は位置を自分の定数バッファに持っているので、同じフレームに2回描くと
	/// 両方が最後に設定した位置へ出ます（ロックオン枠を配列で持っているのと同じ理由）。
	///
	/// 実際に描くのは `ammoRowCount_` 枚だけです。武装を持たないぶんは寝かせたままにします。
	///
	/// 枚数は `kMaxAmmoRows` と揃えてください（下で宣言しているので数値で書いています）。
	/// </remarks>
	std::array<std::unique_ptr<EwanEngine::Sprite>, 4> weaponConsoles_;

	/// <summary>右上の操作説明。絵を差し替えるだけなので1枚で足りる</summary>
	std::unique_ptr<EwanEngine::Sprite> controlGuide_;

	/// <summary>武装の行のボタン。**1行につき1枚**（枠と同じ理由で使い回せません）</summary>
	std::array<std::unique_ptr<EwanEngine::Sprite>, 4> weaponPrompts_;

	/// <summary>
	/// 武装のアイコン。**1行につき1枚**（枠と同じ理由で使い回せません）。
	/// </summary>
	/// <remarks>
	/// 絵は行ごとに違う（メイン射撃とサブ射撃）ので、ハンドルも行ぶん持ちます。
	/// **パスは技表が持っています**（`ActionSystem::GetIcon`）。
	/// 機体を増やしてもここは変わりません。
	/// </remarks>
	std::array<std::unique_ptr<EwanEngine::Sprite>, 4> weaponIcons_;

	/// <summary>行ごとのアイコンのテクスチャ。0なら**その行は描きません**</summary>
	std::array<uint32_t, 4> weaponIconHandles_{};
	/// <summary>今読んであるパス。同じものを毎フレーム読み直さないため</summary>
	std::array<std::string, 4> weaponIconPaths_;

	/// <summary>
	/// 画面内の相手に重ねるロックオン枠。赤／緑／黄で絵を差し替えます。
	/// </summary>
	/// <remarks>
	/// 差し替えるのはテクスチャだけなので、スプライトの実体は使い回します。
	/// どの絵で描くかは lockMarkerTextures_ に覚えておいて、Draw で渡します。
	/// </remarks>
	std::array<std::unique_ptr<EwanEngine::Sprite>, 8> lockMarkers_;
	std::array<uint32_t, 8> lockMarkerTextures_{};
	int lockMarkerCount_ = 0;

	/// <summary>
	/// ミニマップの自機マーカー。三角形スプライトで、常に中心・上向きに置きます。
	/// </summary>
	/// <remarks>
	/// 向きを固定しているので回しません。回すのはまわりの相手のほうです。
	/// </remarks>
	std::unique_ptr<EwanEngine::Sprite> minimapSelf_;

	/// <summary>このフレームにミニマップへ出した相手の数。デバッグ表示用</summary>
	int minimapMarkerCount_ = 0;

	/// <summary>
	/// 数字シートから切り出す1文字ぶんのスプライト。全表示ぶんを1つのプールで使い回します。
	/// </summary>
	std::array<std::unique_ptr<EwanEngine::Sprite>, 64> digitSprites_;
	int digitSpriteCount_ = 0;

	/// <summary>このフレームに並べた弾数表示の行数。デバッグ表示用</summary>
	int ammoRowCount_ = 0;

	// --- HPの数字を少しずつ減らすための持ち回り ---

	/// <summary>自機のHPの表示値。実際のHPに遅れて追いつきます</summary>
	float playerHpCount_ = 0.0f;
	/// <summary>初回は演出せずに本当の値から始めるための目印</summary>
	bool hasPlayerHpCount_ = false;

	/// <summary>相手1体ぶんの表示値</summary>
	struct EnemyHpCount {
		const Character* owner = nullptr;
		float value = 0.0f;
		/// <summary>このフレームに使われたか。使われなくなった枠は解放する</summary>
		bool isUsed = false;
	};
	std::array<EnemyHpCount, 8> enemyHpCounts_{};

	static constexpr int kMaxMarkers = 8;
	/// <summary>弾数表示の行数の上限。武装が増えても画面からはみ出させないための歯止め</summary>
	static constexpr int kMaxAmmoRows = 4;
	/// <summary>1フレームに出せる数字の文字数の上限</summary>
	static constexpr int kMaxDigitSprites = 64;

	static constexpr const char* kTextureDirectory = "resources/BattleHud/";
	/// <summary>調整した位置の保存先。無ければコードの既定値で動きます</summary>
	static constexpr const char* kLayoutPath = "resources/BattleHud/layout.json";
};
