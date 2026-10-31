#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

namespace EwanEngine {

	/// <summary>
	/// 描く物を集めて、ソートキーで並べ替えてから描くための列（参考記事 第5部の RenderQueue）。
	/// </summary>
	/// <remarks>
	/// ソートキー（64bit）の並び:
	/// <code>
	/// [63]     パス      0 = 不透明, 1 = 半透明（不透明を全部描いてから半透明）
	/// [62..54] パイプライン（PSO の種類 × ブレンド）。同じものが続くので、設定し直しが変わり目だけになる
	/// [53..30] 共有メッシュの番号（同じ形・同じテクスチャが続く）
	/// [29..0]  深度      不透明は手前から（奥が隠れて塗る量が減る）、半透明は奥から（重ねる順が正しくなる）
	/// </code>
	/// 中身（Payload）は呼ぶ側が決める。ふつうは描く物の番号やポインタ。
	/// </remarks>
	template <class Payload>
	class RenderQueue {
	public:
		struct Item {
			uint64_t key;
			Payload payload;
		};

		/// <param name="viewDepth">カメラからの距離（ビュー空間の Z）。farZ で割って 0〜1 に詰める</param>
		static uint64_t MakeKey(bool transparent, uint32_t pipeline, uint32_t mesh, float viewDepth, float farZ) {
			constexpr uint64_t kDepthMax = (1ull << 30) - 1;
			float d = farZ > 0.0f ? viewDepth / farZ : 0.0f;
			d = (std::clamp)(d, 0.0f, 1.0f);
			uint64_t depth = static_cast<uint64_t>(d * static_cast<float>(kDepthMax));
			if (transparent) { depth = kDepthMax - depth; } // 奥から
			return (static_cast<uint64_t>(transparent ? 1 : 0) << 63)
				| (static_cast<uint64_t>(pipeline & 0x1FF) << 54)
				| (static_cast<uint64_t>(mesh & 0xFFFFFF) << 30)
				| depth;
		}

		/// <summary>キーからパイプラインの部分だけを取り出す（変わり目の判定用）</summary>
		static uint32_t PipelineOf(uint64_t key) { return static_cast<uint32_t>((key >> 54) & 0x1FF) | static_cast<uint32_t>(key >> 63) << 9; }
		static bool IsTransparent(uint64_t key) { return (key >> 63) != 0; }

		void Clear() { items_.clear(); }
		void Push(uint64_t key, Payload payload) { items_.push_back({ key, std::move(payload) }); }

		/// <summary>キーの小さい順。同じキーは入れた順のまま（stable）</summary>
		void Sort() {
			std::stable_sort(items_.begin(), items_.end(), [](const Item& a, const Item& b) { return a.key < b.key; });
		}

		const std::vector<Item>& Items() const { return items_; }

	private:
		std::vector<Item> items_;
	};
}
