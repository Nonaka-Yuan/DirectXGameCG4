#pragma once
#include <map>
#include <string>
#include <vector>

#include "Math/MyMath.h"

namespace EwanEngine {

	//=============================================================================
	// キーフレーム
	//=============================================================================


	/// <summary>
	/// アニメーションの特定の時間における状態を保持するキーフレーム構造体。
	/// </summary>
	/// <typeparam name="tValue">補間対象の型（Vector3やQuaternionなど）</typeparam>
	template <typename tValue>
	struct Keyframe {
		float time;   // キーフレームの配置時間（秒）
		tValue value; // その時間における設定値
	};

	/// <summary>Vector3型のキーフレームエイリアス（位置・スケール用）</summary>
	using KeyframeVector3 = Keyframe<MyMath::Vector3>;
	/// <summary>Quaternion型のキーフレームエイリアス（回転用）</summary>
	using KeyframeQuaternion = Keyframe<MyMath::Quaternion>;

	//=============================================================================
	// アニメーションカーブ
	//=============================================================================


	/// <summary>
	/// 1つの要素（位置、回転、またはスケール）に対する時系列のキーフレーム集合（アニメーションカーブ）。
	/// </summary>
	/// <typeparam name="tValue">補間対象の型</typeparam>
	template <typename tValue>
	struct AnimationCurve {
		std::vector<Keyframe<tValue>> keyframes; // 時間順にソートされたキーフレームのリスト
	};

	//=============================================================================
	// ノード1本分のアニメーション
	//=============================================================================


	/// <summary>
	/// 3Dモデルを構成する特定のノード（ボーン）1本分のアニメーションデータ。
	/// 位置・回転・縮尺の3つのカーブを持ちます。
	/// </summary>
	struct NodeAnimation {
		AnimationCurve<MyMath::Vector3> translate; // 位置のアニメーションカーブ
		AnimationCurve<MyMath::Quaternion> rotate;  // 回転のアニメーションカーブ
		AnimationCurve<MyMath::Vector3> scale;     // スケールのアニメーションカーブ
	};

	//=============================================================================
	// クリップ
	//=============================================================================


	/// <summary>
	/// 1つのアニメーションファイルから読み込まれた、全体のデータを管理する構造体。
	/// </summary>
	struct Animation {
		float duration;	                                     // アニメーション全体の総再生時間（秒）
		std::map<std::string, NodeAnimation> nodeAnimations; // ノード名をキーとした、各ボーンのアニメーション連想配列
	};

	/// <summary>
	/// 1ファイルに含まれる全クリップ。キーはDCC側でつけたクリップ名。
	/// </summary>
	/// <remarks>
	/// Blenderなどは複数のアクションを1つの.glbにまとめて書き出すのが普通なので、
	/// ファイル単位ではなくクリップ単位で扱えるようにしています。
	/// 1ファイル1クリップの運用でもそのまま動きます（名前を省略すれば先頭が選ばれます）。
	/// </remarks>
	using AnimationSet = std::map<std::string, Animation>;

	//=============================================================================
	// 読み込みと補間
	//=============================================================================


	/// <summary>
	/// 外部のアニメーションファイルをロードし、指定時間に対応するキーフレーム間の補間値を算出するアニメーション管理クラス。
	/// </summary>
	class Animatior {
	public:
		/// <summary>
		/// Assimpを使用して3Dモデルのアニメーションファイルを読み込み、エンジン用のアニメーション構造体に変換します。
		/// 内部で右手座標系から左手座標系への変換や、空のキーフレームに対する安全対策を自動で行います。
		/// </summary>
		/// <param name="directoryPath">アニメーションファイルが格納されているディレクトリへのパス</param>
		/// <param name="filename">拡張子を含むアニメーションファイル名</param>
		/// <returns>構築されたAnimationデータ</returns>
		Animation LoadAnimationFile(const std::string& directoryPath, const std::string& filename);

		/// <summary>
		/// ファイルに含まれる全クリップを読み込みます。
		/// </summary>
		/// <param name="directoryPath">アニメーションファイルが格納されているディレクトリへのパス</param>
		/// <param name="filename">拡張子を含むアニメーションファイル名</param>
		AnimationSet LoadAnimationSet(const std::string& directoryPath, const std::string& filename);

		/// <summary>
		/// ファイル内の全クリップを読み込み、キャッシュ済みの実体への参照を返します。
		/// </summary>
		/// <remarks>
		/// 同じファイルは一度しかパースしません。キーフレーム列は体数によらず同一なので、
		/// 複数の機体が同じモーションを再生する場合はこれを使って参照だけ持ってください。
		/// 返り値の参照は Finalize を呼ぶまで無効化されません。
		/// </remarks>
		static const AnimationSet& AcquireSet(const std::string& directoryPath, const std::string& filename);

		/// <summary>
		/// クリップを1つ取得します。
		/// </summary>
		/// <param name="directoryPath">アニメーションファイルが格納されているディレクトリへのパス</param>
		/// <param name="filename">拡張子を含むアニメーションファイル名</param>
		/// <param name="clipName">クリップ名。空文字ならファイル内の最初のクリップ</param>
		/// <returns>見つからなければ nullptr</returns>
		static const Animation* Acquire(const std::string& directoryPath, const std::string& filename,
			const std::string& clipName = "");

		/// <summary>アニメーションキャッシュを破棄します（アプリ終了時に1度だけ）。</summary>
		static void Finalize();

		/// <summary>
		/// 指定された時間に基づき、Vector3型のキーフレームリストから線形補間（Lerp）した値を算出します。
		/// </summary>
		/// <param name="keyframes">対象となるキーフレームのリスト</param>
		/// <param name="time">取得したいアニメーションの経過時間（秒）</param>
		/// <returns>補間されたVector3（位置またはスケール）</returns>
		static MyMath::Vector3 CalculateValue(const std::vector<KeyframeVector3>& keyframes, float time);

		/// <summary>
		/// 指定された時間に基づき、Quaternion型のキーフレームリストから球面線形補間（Slerp）した値を算出します。
		/// </summary>
		/// <param name="keyframes">対象となるキーフレームのリスト</param>
		/// <param name="time">取得したいアニメーションの経過時間（秒）</param>
		/// <returns>補間されたQuaternion（回転）</returns>
		static MyMath::Quaternion CalculateValue(const std::vector<KeyframeQuaternion>& keyframes, float time);
	};
}