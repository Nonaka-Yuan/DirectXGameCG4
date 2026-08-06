#pragma once
#include "Math/MyMath.h"
#include <map>
#include <string>
#include <vector>

namespace EwanEngine {

	/// <summary>
	/// アニメーションの特定の時間における状態を保持するキーフレーム構造体。
	/// </summary>
	/// <typeparam name="tValue">補間対象の型（Vector3やQuaternionなど）</typeparam>
	template <typename tValue>
	struct Keyframe {
		float time;   /// <summary>キーフレームの配置時間（秒）</summary>
		tValue value; /// <summary>その時間における設定値</summary>
	};

	/// <summary>Vector3型のキーフレームエイリアス（位置・スケール用）</summary>
	using KeyframeVector3 = Keyframe<MyMath::Vector3>;
	/// <summary>Quaternion型のキーフレームエイリアス（回転用）</summary>
	using KeyframeQuaternion = Keyframe<MyMath::Quaternion>;

	/// <summary>
	/// 1つの要素（位置、回転、またはスケール）に対する時系列のキーフレーム集合（アニメーションカーブ）。
	/// </summary>
	/// <typeparam name="tValue">補間対象の型</typeparam>
	template <typename tValue>
	struct AnimationCurve {
		std::vector<Keyframe<tValue>> keyframes; /// <summary>時間順にソートされたキーフレームのリスト</summary>
	};

	/// <summary>
	/// 3Dモデルを構成する特定のノード（ボーン）1本分のアニメーションデータ。
	/// 位置・回転・縮尺の3つのカーブを持ちます。
	/// </summary>
	struct NodeAnimation {
		AnimationCurve<MyMath::Vector3> translate; /// <summary>位置のアニメーションカーブ</summary>
		AnimationCurve<MyMath::Quaternion> rotate;  /// <summary>回転のアニメーションカーブ</summary>
		AnimationCurve<MyMath::Vector3> scale;     /// <summary>スケールのアニメーションカーブ</summary>
	};

	/// <summary>
	/// 1つのアニメーションファイルから読み込まれた、全体のデータを管理する構造体。
	/// </summary>
	struct Animation {
		float duration;	                                     /// <summary>アニメーション全体の総再生時間（秒）</summary>
		std::map<std::string, NodeAnimation> nodeAnimations; /// <summary>ノード名をキーとした、各ボーンのアニメーション連想配列</summary>
	};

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
		/// アニメーションを読み込み、キャッシュ済みの実体への参照を返します。
		/// </summary>
		/// <param name="directoryPath">アニメーションファイルが格納されているディレクトリへのパス</param>
		/// <param name="filename">拡張子を含むアニメーションファイル名</param>
		/// <returns>キャッシュ内のAnimationへの参照（アプリ終了まで生存します）</returns>
		/// <remarks>
		/// 同じファイルは一度しかパースしません。キーフレーム列は体数によらず同一なので、
		/// 複数の機体が同じモーションを再生する場合はこちらを使って参照だけ持ってください。
		/// 返り値の参照は Finalize を呼ぶまで無効化されません。
		/// </remarks>
		static const Animation& Acquire(const std::string& directoryPath, const std::string& filename);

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