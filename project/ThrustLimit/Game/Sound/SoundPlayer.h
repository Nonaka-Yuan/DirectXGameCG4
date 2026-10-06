#pragma once
#include "EwanEngine.h"
#include "SoundTable.h"
#include <string>
#include <unordered_map>
#include <vector>

/// <summary>
/// 音を id で鳴らす役。
/// </summary>
/// <remarks>
/// **ゲーム側で音を鳴らす窓口はここだけ**にしてください。
/// `Audio`（エンジン）を直接叩くと、音量もパスもコードに散ります。
///
/// **⚠ ロジック層から呼ばないでください。**
/// `Locomotion` / `Status` / `ActionSystem` / `AIController` は描画にも音にも
/// 依存しない層です。**そこが崩れるとゲーム抜きの検証が回らなくなります。**
/// 状態は外から見えるので、`Character` や `BattleWorld` の側で
/// 「変わったフレーム」を見て鳴らしてください。
///
/// シングルトンにしてあるのは、鳴らしたい場所（`Character` / `BulletManager` /
/// `SceneManager`）が散らばっていて、そこまでポインタを配ると配線だけが増えるためです。
/// **持ち回るのは値ではなく id だけ**なので、依存としては軽いままです。
/// </remarks>
class SoundPlayer {
public:
	static SoundPlayer* GetInstance();

	/// <summary>
	/// 表を読んで、全部の音を先に読み込みます。
	/// </summary>
	/// <remarks>
	/// **起動時に1回だけ。** 鳴らす瞬間に読み込むと、その場で数十msの引っかかりが出ます。
	/// 読めなかった音はその id だけ無効になります（落ちません）。
	/// </remarks>
	void Initialize(const std::string& tablePath = kDefaultTablePath);

	/// <summary>読み込んだ音を全部解放します。アプリの終了時に呼びます。</summary>
	void Finalize();

	/// <summary>
	/// まだ読んでいなければ、今このタイミングで読みます。
	/// </summary>
	/// <remarks>
	/// **BGMを鳴らす少し前に呼んでおくためのものです。** 曲は起動時に読まないので、
	/// `PlayBgm` の中で初めて展開されます（4分の曲で1秒ほど）。
	/// 鳴らす瞬間にそれをやると、**いちばん見せたい場面で固まります。**
	/// 読み込み済みの id を渡しても何もしません。
	/// </remarks>
	void Preload(const std::string& id);

	/// <summary>
	/// 1フレーム進めます。**毎フレーム呼んでください。**
	/// </summary>
	/// <remarks>
	/// 1フレームあたりの発音数の集計をここで戻し、間隔（`cooldownFrames`）を進めます。
	/// BGMのフェードもここで動きます。
	/// </remarks>
	void Update();

	/// <summary>
	/// SEを鳴らします。**距離を考えない音（UI・自機の操作音）向け。**
	/// </summary>
	/// <param name="id">`sounds.json` のキー。**無い id は黙って無視します**</param>
	/// <param name="volumeScale">この1回だけの音量倍率</param>
	void Play(const std::string& id, float volumeScale = 1.0f);

	/// <summary>
	/// 位置のあるSEを鳴らします。**遠いほど小さくなります。**
	/// </summary>
	/// <param name="position">鳴った場所（ワールド）</param>
	/// <remarks>
	/// `maxDistance` を越えていたら鳴らしません。**画面外の敵の射撃で音が埋まるのを防ぐため**です。
	/// 左右の定位は付きません（エンジンにパンがありません）。
	/// </remarks>
	void PlayAt(const std::string& id, const MyMath::Vector3& position, float volumeScale = 1.0f);

	/// <summary>
	/// 止めるまで鳴り続けるSEを始めます（バーニアのような**続いている音**）。
	/// </summary>
	/// <returns>止めるための番号。鳴らせなければ0</returns>
	/// <remarks>
	/// **単発として鳴らすと、音源が状態より長いときに重なって鳴りっぱなしになります**
	/// （実際、7秒のBD音を単発で鳴らして戦闘中ずっと鳴っていました）。
	/// 始めた側が**必ず `StopLoop` で止めてください。** 誰も止めないと永久に鳴ります。
	/// </remarks>
	EwanEngine::Audio::VoiceHandle PlayLoop(const std::string& id, const MyMath::Vector3& position);

	/// <summary>続いている音を止めます。番号は0になります。</summary>
	void StopLoop(EwanEngine::Audio::VoiceHandle& handle);

	/// <summary>続いている音の音量を、今の距離で更新します（毎フレーム）。</summary>
	void UpdateLoop(EwanEngine::Audio::VoiceHandle handle, const std::string& id,
		const MyMath::Vector3& position);

	/// <summary>
	/// 距離の基準になる位置（＝カメラ）を教えます。**毎フレーム。**
	/// </summary>
	void SetListener(const MyMath::Vector3& position) { listener_ = position; }

	/// <summary>
	/// BGMを差し替えます。**同じ id なら何もしません**（画面が変わっても曲が途切れません）。
	/// </summary>
	/// <param name="id">`sounds.json` のキー。空文字で止めます</param>
	/// <param name="fadeFrames">今の曲を消すのにかける長さ。0で即切り替え</param>
	void PlayBgm(const std::string& id, int fadeFrames = 30);

	/// <summary>BGMを止めます。</summary>
	void StopBgm(int fadeFrames = 30);

	/// <summary>
	/// BGMの音量に掛ける倍率。**ポーズ中に下げるためのもの**です。
	/// </summary>
	/// <remarks>止めずに下げるので、ポーズを抜けたときに曲が頭から鳴り直しません。</remarks>
	void SetBgmDuck(float scale);

	/// <summary>今鳴っているBGMの id。鳴っていなければ空</summary>
	const std::string& GetBgmId() const { return bgmId_; }

	/// <summary>音量の調整と、id ごとの試し鳴らし。</summary>
	void DrawImGui();

	static constexpr const char* kDefaultTablePath = "resources/sound/sounds.json";

private:
	SoundPlayer() = default;
	~SoundPlayer() = default;
	SoundPlayer(const SoundPlayer&) = delete;
	SoundPlayer& operator=(const SoundPlayer&) = delete;

	/// <summary>読み込み済みの音1つぶん</summary>
	struct Loaded {
		EwanEngine::Audio::SoundData data{};
		/// <summary>読めたか。**読めなかった id は鳴らさずに飛ばします**</summary>
		bool ready = false;

		/// <summary>一度読もうとしたか。**無いパスを毎回試さない**ための印</summary>
		bool triedLoad = false;

		/// <summary>このフレームに何回鳴らしたか</summary>
		int playedThisFrame = 0;
		/// <summary>あと何フレーム鳴らせないか</summary>
		int cooldown = 0;

		/// <summary>
		/// 通算で何回鳴らしたか。
		/// </summary>
		/// <remarks>
		/// **「何かがずっと鳴っている」を追うためのものです。** 鳴り続けている音は
		/// ここが伸び続けるので、どの id かがすぐ分かります。
		/// </remarks>
		int playsTotal = 0;
	};

	/// <summary>id から定義と実体を引きます。無ければ nullptr</summary>
	const SoundEntry* FindEntry(const std::string& id) const;

	/// <summary>
	/// まだ読んでいなければ読みます。**BGMはここで初めて読まれます。**
	/// </summary>
	/// <remarks>
	/// SEは起動時に読み終わっているので、実際に効くのはBGMだけです。
	/// 曲は画面が変わる瞬間にしか要らないので、そこで1本読むほうが起動が軽くなります
	/// （全部読むと約5秒延びました）。
	/// </remarks>
	bool EnsureLoaded(const std::string& id, const SoundEntry& entry);

	/// <summary>間隔と1フレーム上限を見て、鳴らしてよいかを決めます。</summary>
	bool CanPlay(const std::string& id, const SoundEntry& entry);

	/// <summary>距離から音量の倍率を出します（1.0で減衰なし、0で聞こえない）。</summary>
	float DistanceScale(const SoundEntry& entry, const MyMath::Vector3& position) const;

	SoundTable table_;
	std::unordered_map<std::string, Loaded> loaded_;

	/// <summary>距離の基準。カメラの位置を毎フレーム入れます</summary>
	MyMath::Vector3 listener_{ 0.0f, 0.0f, 0.0f };

	// --- BGM ---
	std::string bgmId_;
	EwanEngine::Audio::VoiceHandle bgmVoice_ = 0;

	/// <summary>次に鳴らす曲。フェードが終わってから差し替えます</summary>
	std::string pendingBgmId_;
	int pendingFadeFrames_ = 0;

	/// <summary>フェードの残りと長さ。0で「フェードしていない」</summary>
	int fadeRemain_ = 0;
	int fadeLength_ = 0;

	/// <summary>ポーズ中に下げるための倍率</summary>
	float bgmDuck_ = 1.0f;

	/// <summary>今フレームに実際へ流し込んだBGMの音量。ImGui表示用</summary>
	float bgmAppliedVolume_ = 0.0f;

	bool initialized_ = false;

	/// <summary>デバッグ用。鳴らした回数と、id が無くて弾いた回数</summary>
	int playCount_ = 0;
	int missCount_ = 0;
	std::string lastMissId_;
};
