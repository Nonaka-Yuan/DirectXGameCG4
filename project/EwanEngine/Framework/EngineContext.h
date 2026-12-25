#pragma once
#include <cstdint>
#include <functional>
#include <vector>

namespace EwanEngine {

	class WinApp;
	class GraphicsDevice;
	class SceneRenderTargets;
	class FrameTimer;
	class ShaderCompiler;
	class GraphicsPipeline;
	class ComputePipeline;
	class TextureManager;
	class Input;
	class Audio;

	/// <summary>
	/// エンジンの機能への入口（参考記事の EngineContext）と、サブシステムを作る順・壊す順の表。
	/// </summary>
	/// <remarks>
	/// **作る順と壊す順は、EngineContext.cpp の表1つだけで決まります。** 1行に「作る」「壊す」を対で書き、
	/// 壊すときは作れた分だけを逆順に畳みます（前は2つのリストを別々に手で書いていて、
	/// 作らずに壊すもの・作って壊さないものが混ざっていた）。表の上の行ほど、下の行から頼られる側です。
	///
	/// 新しいコード（ECS のシステムや C# の窓口）は、個々の GetInstance() ではなくここから取ってください。
	/// 何に頼っているかが、この入口の呼び出しで見えるようにするためです。
	/// </remarks>
	class EngineContext {
	public:
		// --- 入口 ---
		static EngineContext& Get();

		// --- 初期化・終了 ---
		/// <summary>表の上から順に作ります。各サブシステムの名前はログに出ます</summary>
		void Initialize(const wchar_t* title, int32_t width, int32_t height);

		/// <summary>作れた分だけを逆順に壊します。何回呼んでも1回ぶん</summary>
		void Finalize();

		// --- サブシステムを取る ---
		WinApp& Window() const;
		GraphicsDevice& Gpu() const;
		SceneRenderTargets& SceneTargets() const;
		FrameTimer& Time() const;
		ShaderCompiler& Shaders() const;
		GraphicsPipeline& Pipelines() const;
		ComputePipeline& ComputePipelines() const;
		TextureManager& Textures() const;
		Input& InputDevices() const;
		Audio& Sound() const;

	private:
		// --- 表の1行 ---
		struct Subsystem {
			const char* name;
			std::function<void()> initialize;
			std::function<void()> finalize;
		};

		// --- 内部の道具 ---
		EngineContext() = default;
		std::vector<Subsystem> BuildTable(const wchar_t* title, int32_t width, int32_t height);

		// --- 持っている物 ---
		std::vector<Subsystem> subsystems_;
		/// <summary>作れた数（壊すときはこの数だけ逆順に）</summary>
		size_t initializedCount_ = 0;
	};
}
