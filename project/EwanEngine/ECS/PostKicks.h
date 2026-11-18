#pragma once
#include <string_view>
#include <vector>

#include "Math/MyMath.h"

namespace EwanEngine {

	/// <summary>
	/// ポストエフェクトの「一時的な上乗せ」（C# の `PostEffects.Kick` / `Flash`）。World ごとに1つ。
	/// </summary>
	/// <remarks>
	/// - `PostProcess` 部品の値は普段の見た目。ここは演出で一瞬だけ足す強さで、部品の値は書き換えない（止めればシーンは元のまま）。
	/// - 強さは **ゲームの時間** で消えていく（`Advance` に DeltaTime を渡す）。スローなら遅く消え、ヒットストップの間は止まったまま残る。
	/// - 消え方は「始めが強く、すぐ弱まる」: 残りの割合の2乗（strength × (1 − 経った / 秒)²）。
	/// - 同じ効果を重ねたときは、足さずに今いちばん強い物を使う（連打しても白く飛ばない）。
	/// - 見た目だけの値。ゲームの挙動の根拠にしない。World::Clear（シーンの読み直し・再生の停止）で消える。
	/// </remarks>
	class PostKicks {
	public:
		/// <summary>上乗せできる効果。部品のキーと同じ名前で呼ぶ</summary>
		enum class Target { kRadialBlur, kChromaticAberration, kVignette, kGrain, kFlash, kCount };

		// --- 効果の名前 ---
		/// <summary>名前（"radialBlur" など）から。知らない名前なら false</summary>
		static bool Parse(std::string_view name, Target& out);
		static const char* Name(Target target);
		/// <summary>上乗せできる名前を "," でつないだ物（問題の報告用）</summary>
		static const char* Names();

		// --- 上乗せする・時間を進める ---
		/// <summary>strength を足し、seconds 秒で 0 へ。color は flash だけが使う（sRGB）</summary>
		void Kick(Target target, float strength, float seconds, const MyMath::Vector3& color = { 1.0f, 1.0f, 1.0f });
		/// <summary>ゲームの時間を進める（RenderSystem の更新が、ゲームを進めている間だけ呼ぶ）</summary>
		void Advance(float seconds);

		// --- 今の強さを読む・全部消す ---
		/// <summary>今の上乗せの強さ（無ければ 0）</summary>
		float Value(Target target) const;
		/// <summary>今いちばん強い flash の色（sRGB。無ければ白）</summary>
		MyMath::Vector3 FlashColor() const;
		void Clear() { entries_.clear(); }
		bool Empty() const { return entries_.empty(); }

	private:
		struct Entry {
			Target target = Target::kFlash;
			float strength = 0.0f;
			float seconds = 0.0f;
			float elapsed = 0.0f;
			MyMath::Vector3 color = { 1.0f, 1.0f, 1.0f };
			float Current() const;
		};
		std::vector<Entry> entries_;
	};
}
