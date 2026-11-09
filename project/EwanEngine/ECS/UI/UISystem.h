#pragma once
#include "ECS/ISystem.h"
#include "ECS/Entity.h"
#include "UILayout.h"
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace EwanEngine {

	class Font;

	/// <summary>
	/// 画面の 2D（UIRect ＋ Image / Label）を描きます（MVC の View）。シーンの `"systems"` に `"UI"` を、Render より後に並べます。
	/// </summary>
	/// <remarks>
	/// - 基準の 1920x1080 で書いた値を、**画面の高さに合わせて**伸縮します（倍率 = 画面の高さ / 1080）。
	///   横は `anchor` で寄せるので、横に広い画面では左右の端の物が端に付いたまま、真ん中が広がります。
	/// - **GPU の物（Sprite・Text・Font）はここが持つ**（部品は持たない）。作る・捨てるのは Update、置いて描くのは DrawUI（トーンマップの後の画面の絵に描く）。
	///   捨てるときは GPU が使い終わってから（DeferDelete）。
	/// - フォントは「ファイル × 太さ × 実際の字の大きさ」ごとに1つ作って覚える（画面の大きさに合わせて描き直すので、にじまない）。
	///   字の大きさを毎フレーム変えると、そのたびにフォントができるので、動かすなら UIRect で動かす。
	/// - 描く順は UIRect の `order`（同じなら作った順）。同じエンティティに Image と Label があれば、絵の上に文字。
	/// </remarks>
	class UISystem : public ISystem {
	public:
		static constexpr float kReferenceWidth = 1920.0f;
		static constexpr float kReferenceHeight = 1080.0f;

		UISystem();
		~UISystem() override;

		void Update(World& world) override;
		/// <summary>止めている間も絵と文字を作る（編集で変えた UI が見えるように）</summary>
		bool RunsWhileStopped() const override { return true; }
		void DrawUI(World& world) override;

	private:
		struct Proxy;

		/// <summary>"engine:NotoSansJP" → エンジンの fonts の中のファイル。それ以外はゲームのフォルダからのパス</summary>
		Font* GetFont(const std::string& name, int weight, float pixelSize);
		/// <summary>知らない物は1回だけ問題として報告する</summary>
		void ReportOnce(const std::string& key, const std::string& message);
		float CurrentScale() const;
		/// <summary>ボタン: カーソルの下の手前の物を探し、押して離したら OnUIAction の控えを入れる。状態（色）も決める</summary>
		void UpdateButtons(World& world, const std::vector<UILayout::Node>& nodes, float rootWidth);

		std::unordered_map<EntityId, std::unique_ptr<Proxy>> proxies_;
		std::map<std::string, std::unique_ptr<Font>> fonts_;
		std::unordered_set<std::string> reported_;
		/// <summary>最後に回した World（壊すときにボタンの控えを消す）</summary>
		World* world_ = nullptr;
	};
}
