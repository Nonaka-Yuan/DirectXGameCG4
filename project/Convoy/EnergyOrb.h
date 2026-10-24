#pragma once
#include "EwanEngine.h"
#include <array>
#include <memory>

/// <summary>
/// エネルギー弾の見た目の設定（同じ種類の弾で共有する）。持ち主が作り、Update・Draw のたびに渡す。
/// </summary>
/// <remarks>
/// 重ね方: 芯（ライティング無しの明るい球）→ 内側の光 → 外側のにじみ（どちらも加算合成）、後ろに残像（加算合成）。
/// 加算合成の球は内側から外側の順に描く（外側ほど手前に面があるので、先に描くと内側が隠れる）。
/// </remarks>
struct EnergyOrbLook {
	/// <summary>芯（ライティング無し）と、光（加算合成・ライティング無し）の球</summary>
	EwanEngine::Model* coreModel = nullptr;
	EwanEngine::Model* glowModel = nullptr;
	EwanEngine::ObjectColor* coreColor = nullptr;
	EwanEngine::ObjectColor* glowColor = nullptr;
	EwanEngine::ObjectColor* haloColor = nullptr;
	/// <summary>残像の色。EnergyOrb::kTrailCount 個並んでいる（後ろほど薄い）</summary>
	EwanEngine::ObjectColor* trailColors = nullptr;

	/// <summary>弾の半径に対する、芯・内側の光・外側のにじみの大きさ</summary>
	float coreScale = 0.5f;
	float glowScale = 0.85f;
	float haloScale = 1.4f;
	/// <summary>光の脈打ち（大きさの揺れの割合と、速さ（ラジアン/フレーム））</summary>
	float pulseAmount = 0.1f;
	float pulseSpeed = 0.5f;
	/// <summary>残像の大きさ（先頭の残像が弾の半径に対していくつか。後ろほど小さくなる）</summary>
	float trailScale = 0.7f;
	/// <summary>出た瞬間にふくらむ長さ（フレーム）</summary>
	int popFrames = 4;
};

/// <summary>エネルギー弾の色（芯・内側の光・外側のにじみ・残像）。光はアルファで濃さが決まる</summary>
struct EnergyOrbPalette {
	MyMath::Vector4 core;
	MyMath::Vector4 glow;
	MyMath::Vector4 halo;
	/// <summary>残像の先頭の色。後ろほどアルファが下がる</summary>
	MyMath::Vector4 trail;
};

/// <summary>
/// エネルギー弾1発分の見た目（芯・光・残像の置き場所）。弾の動きは持ち主が決め、位置を Update に渡す。
/// </summary>
class EnergyOrb {
public:
	/// <summary>残像の数と、残像どうしの間隔（何フレーム前の位置か）</summary>
	static constexpr int kTrailCount = 4;
	static constexpr int kTrailSpacing = 1;

	void Initialize();

	/// <summary>弾が出たときに呼ぶ。残像を出た位置に重ねておく（後ろへ伸びていくように見える）</summary>
	void Reset(const MyMath::Vector3& position);

	/// <summary>今の位置で見た目を置く。1フレームに1回（残像は呼ばれた回数で数える）</summary>
	void Update(const MyMath::Vector3& position, float radius, const EnergyOrbLook& look);

	void Draw(const EnergyOrbLook& look, const EwanEngine::Camera& camera);

	/// <summary>共有の設定（モデル2つと色）を作る。models と colors は持ち主が持っておく</summary>
	struct Shared {
		std::unique_ptr<EwanEngine::Model> coreModel;
		std::unique_ptr<EwanEngine::Model> glowModel;
		EwanEngine::ObjectColor coreColor;
		EwanEngine::ObjectColor glowColor;
		EwanEngine::ObjectColor haloColor;
		std::array<EwanEngine::ObjectColor, kTrailCount> trailColors;
		EnergyOrbLook look;
		EnergyOrbPalette palette;

		void Initialize(const EnergyOrbPalette& initialPalette);
		/// <summary>palette の色を ObjectColor に送る（ImGui で変えたときも）</summary>
		void ApplyColors();
		/// <summary>色と大きさの調整（ImGui）。label は見出し</summary>
		void DrawImGui(const char* label);
	};

private:
	/// <summary>何フレーム前までの位置を覚えておくか（残像に使う）</summary>
	static constexpr int kHistory = kTrailCount * kTrailSpacing + 1;

	static void Place(EwanEngine::WorldTransform& transform, const MyMath::Vector3& position, float radius);

	/// <summary>出てからのフレーム数（脈打ち・ふくらみに使う）</summary>
	int age_ = 0;
	/// <summary>これまでの位置。history_[0] が1フレーム前</summary>
	std::array<MyMath::Vector3, kHistory> history_{};
	MyMath::Vector3 lastPosition_ = { 0.0f, 0.0f, 0.0f };

	EwanEngine::WorldTransform coreTransform_;
	EwanEngine::WorldTransform glowTransform_;
	EwanEngine::WorldTransform haloTransform_;
	std::array<EwanEngine::WorldTransform, kTrailCount> trailTransforms_;
};
