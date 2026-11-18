#pragma once
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace EwanEngine {

	//=============================================================================
	// アニメーションのイベント 1 つ
	//=============================================================================


	/// <summary>クリップの途中で出す物（音かエフェクト）。**見た目と音だけで、C# へは知らせない**</summary>
	struct AnimationEvent {
		/// <summary>クリップの中の時刻（フレーム。60 で 1 秒）</summary>
		float frame = 0.0f;
		std::string sound;
		std::string effect;
		/// <summary>出す場所の骨。空ならエンティティの場所</summary>
		std::string joint;
		float volume = 1.0f;
	};

	//=============================================================================
	// イベントの表（.anim.json）
	//=============================================================================


	/// <summary>
	/// モデルの隣の `名前.anim.json` を読む表。ファイルが無ければイベントは無い。書き換えを見て読み直す。
	/// </summary>
	/// <remarks>
	/// <code>
	/// { "clips": { "Run": { "events": [ { "frame": 9, "sound": "land", "joint": "foot_l", "volume": 0.5 } ] } } }
	/// </code>
	/// </remarks>
	class AnimationEventTable {
	public:
		/// <summary>クリップのイベント。無ければ nullptr</summary>
		const std::vector<AnimationEvent>* Find(const std::string& directory, const std::string& file, const std::string& clip);
		/// <summary>読んだファイルの書き換えを見る（更新のたびに呼んでよい。0.5 秒に1回だけ見る）</summary>
		void Poll();

	private:
		struct Entry {
			std::filesystem::path path;
			std::filesystem::file_time_type time{};
			std::map<std::string, std::vector<AnimationEvent>> clips;
		};
		void Load(Entry& entry);

		std::map<std::string, Entry> entries_;
		int pollCounter_ = 0;
	};
}
