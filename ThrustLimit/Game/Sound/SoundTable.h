#pragma once
#include "Math/MyMath.h"
#include <string>
#include <unordered_map>

/// <summary>
/// 音1つぶんの定義。
/// </summary>
/// <remarks>
/// **コードに書くのは id だけ**にして、パスと音量はここ（JSON）に置きます。
/// 音源を差し替えるたびにビルドし直すことになるのを避けるためです。
/// </remarks>
struct SoundEntry {
	/// <summary>ファイルのパス。空なら鳴りません</summary>
	std::string path;

	/// <summary>この音の音量（1.0で原音のまま）。カテゴリの音量に掛かります</summary>
	float volume = 1.0f;

	/// <summary>止めるまで繰り返すか。**BGMだけ true**</summary>
	bool loop = false;

	/// <summary>BGMか（音量をBGM側の総量で調整します）</summary>
	bool isBgm = false;

	/// <summary>
	/// 同じフレームに何回まで鳴らすか。
	/// </summary>
	/// <remarks>
	/// **マシンガンは1トリガーで12発出ます。** 12回重ねると潰れて濁るので、
	/// 同じ音が同じフレームに何度も来たら、ここで打ち切ります。
	/// 0以下なら制限しません。
	/// </remarks>
	int maxPerFrame = 2;

	/// <summary>
	/// 前に鳴らしてから何フレーム空けるか。
	/// </summary>
	/// <remarks>
	/// フレームをまたいで連射される音（マシンガン・被弾）用です。
	/// `maxPerFrame` だけでは、毎フレーム1発ずつ来ると全部鳴ってしまいます。
	/// 0で制限しません。
	/// </remarks>
	int cooldownFrames = 0;

	/// <summary>
	/// この距離を越えると聞こえなくなる（0以下で距離を無視）。
	/// </summary>
	/// <remarks>
	/// **1対多数なので、画面外の敵の射撃まで等倍で鳴ります。**
	/// `SoundPlayer::PlayAt` に座標を渡したときだけ効きます。
	/// エンジンにパンが無いので、左右の定位は付きません（音量だけです）。
	/// </remarks>
	float maxDistance = 0.0f;
};

/// <summary>
/// id → 音の定義。`resources/sound/sounds.json` を読みます。
/// </summary>
/// <remarks>
/// 技表（`ActionTable`）やAI表と同じ形です。**無いファイルを書いても落ちません**。
/// その id が鳴らないだけなので、音源が揃う前に id だけ先に書いておけます。
/// </remarks>
struct SoundTable {
	/// <summary>SE全体の音量</summary>
	float seVolume = 0.9f;
	/// <summary>BGM全体の音量</summary>
	float bgmVolume = 0.7f;

	/// <summary>id → 定義</summary>
	std::unordered_map<std::string, SoundEntry> entries;

	/// <summary>読み込み。ファイルが無ければ false（音が1つも無い状態で動きます）</summary>
	static bool Load(SoundTable& out, const std::string& filePath);

	/// <summary>今の値をJSONへ書き出します（音量の調整結果を残すため）。</summary>
	static bool Save(const SoundTable& table, const std::string& filePath);
};
