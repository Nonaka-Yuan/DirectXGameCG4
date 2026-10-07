#pragma once

namespace EwanEngine {

	/// <summary>
	/// Live++（実行中のコードの差し替え）との橋渡し。
	/// </summary>
	/// <remarks>
	/// **使えなくなったときは Common.props の UseLivePP を false にしてください。**
	/// ENGINE_USE_LIVEPP が定義されなくなり、下の関数は何もしない空の関数になります（呼び出し側は変えなくて構いません）。
	/// SDK の API に依存する行は LivePP.cpp の中だけに閉じ込めてあります。
	/// </remarks>
	namespace LivePP {
		/// <summary>externals/LivePP を探して接続します。見つからない・失敗したときは黙って無効のままにします</summary>
		void Start();
		/// <summary>毎フレームの頭で呼びます。Ctrl+Alt+F11 で差し替えが要求されていたら、ここで反映します</summary>
		void Update();
		/// <summary>終了時に切断します</summary>
		void Stop();
		/// <summary>接続できているか（ImGui の表示用）</summary>
		bool IsActive();
	}
}
