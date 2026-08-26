#include "ExplosionEffect.h"

#include <algorithm>
#include <cmath>

#ifdef _DEBUG
#include "Debug/ImGuiManager.h"
#endif

using namespace EwanEngine;
using namespace MyMath;

namespace {
	/// 追い爆発を散らすための、種を持たない安い乱数（見た目だけなので再現性は要らない）
	float RandomSigned(uint32_t& state) {
		state = state * 1664525u + 1013904223u;
		return (static_cast<float>(state >> 8) * (1.0f / 8388608.0f)) - 1.0f;
	}
}

float ExplosionEffect::ToSeconds(int frames) {
	// 60fps基準。0フレームを渡されても Play が止まらないよう下限を持たせる
	return (std::max)(1, frames) / 60.0f;
}

void ExplosionEffect::Initialize() {
	// 火球・閃光・衝撃波はすべて同じリングメッシュ。絵と大きさだけが違う。
	// 内径0にすると V=1 が中心の一点に集まるので、帯が放射方向のプロファイルになる
	Primitive::RingDesc desc;
	desc.innerRadius = 0.0f;
	desc.outerRadius = 1.0f;
	desc.segments = 32;
	// 常にカメラを向く。爆発は「どの角度から見ても同じ大きさ」でないと、
	// 真上から見たときだけ潰れて手応えが変わってしまう
	desc.mode = Primitive::RingMode::kBillboard2D;

	uint32_t fireball = TextureManager::GetInstance()->Load(kFireballTexture);
	uint32_t shock = TextureManager::GetInstance()->Load(kShockTexture);

	for (size_t i = 0; i < rings_.size(); ++i) {
		// 手前の何枚かを衝撃波用にするのではなく、全部を火球の絵で作って
		// 必要なときだけ差し替える……ということはできない（テクスチャは生成時に決まる）ので、
		// 後ろ1/4を衝撃波用として確保する
		bool isShock = (i >= rings_.size() * 3 / 4);
		rings_[i] = Primitive::CreateRing(desc, isShock ? shock : fireball);
		rings_[i]->SetBlendMode(BlendMode::kAdd);
	}

	// 膨張する球。板のリングと違って本物の立体なので、真上から見ても潰れない
	Primitive::SphereDesc sphereDesc;
	sphereDesc.radius = 1.0f;   // 半径1で作って、Play のスケールでそのままワールド半径にする
	sphereDesc.segments = 24;
	sphereDesc.rings = 12;

	uint32_t blastTexture = TextureManager::GetInstance()->Load(kBlastTexture);
	for (auto& blast : blasts_) {
		blast = Primitive::CreateSphere(sphereDesc, blastTexture);
		blast->SetBlendMode(BlendMode::kAdd);
	}

	uint32_t debrisTexture = TextureManager::GetInstance()->Load(kDebrisTexture);
	for (auto& burst : debris_) {
		burst = GPUParticle::Create(debrisTexture, kMaxParticlesPerBurst);
		burst->SetBlendMode(BlendMode::kAdd);
		// 一瞬だけ出すものなので連続発生はさせない。Spawn のバーストだけで出す
		burst->SetActive(false);
		burst->SetScalePerFrame(0.94f);
	}

	pending_.reserve(8);
}

void ExplosionEffect::PlayRing(const Vector3& position, float radius, int frames,
	const Vector3& color, float startScaleRate) {

	if (radius <= 0.0f || rings_.empty()) {
		return;
	}

	Primitive& ring = *rings_[static_cast<size_t>(nextRing_)];
	nextRing_ = (nextRing_ + 1) % static_cast<int>(rings_.size());

	ring.SetPosition(position);
	ring.SetColor({ color.x, color.y, color.z, 1.0f });
	ring.Play(ToSeconds(frames), radius * startScaleRate, radius, 1.0f, 0.0f);
}

void ExplosionEffect::Spawn(const Vector3& position, float scale) {
	++spawnCount_;

	const float s = (std::max)(0.01f, scale);

	// --- 0F: 閃光 ---
	// ほぼ一瞬。ここが無いと「膨らむ火の玉」にしか見えず、衝撃が出ない
	PlayRing(position, spec_.flashRadius * s, spec_.flashFrames, spec_.flashColor, 0.35f);

	// --- 0F: 火球（本体・カメラを向く板）---
	PlayRing(position, spec_.fireballRadius * s, spec_.fireballFrames, spec_.fireballColor, 0.15f);

	// --- 0F: 膨張する球 ---
	// 板と重ねるのが肝です。板だけだと真上から見たときに奥行きが消え、
	// 球だけだと（加算で明るさが均一なので）中心の白熱が出ません
	if (spec_.blastRadius > 0.0f && !blasts_.empty()) {
		Primitive& blast = *blasts_[static_cast<size_t>(nextBlast_)];
		nextBlast_ = (nextBlast_ + 1) % static_cast<int>(blasts_.size());

		blast.SetPosition(position);
		// 使い回すので、向きは毎回変える。同じ模様が同じ向きで出ると作り物に見える
		blast.SetRotation({
			RandomSigned(random_) * 3.14159265f,
			RandomSigned(random_) * 3.14159265f,
			RandomSigned(random_) * 3.14159265f });
		blast.SetUVScrollSpeed(spec_.blastScroll);
		blast.SetColor({ spec_.blastColor.x, spec_.blastColor.y, spec_.blastColor.z, 1.0f });

		float radius = spec_.blastRadius * s;
		blast.Play(ToSeconds(spec_.blastFrames),
			radius * spec_.blastStartRate, radius, 1.0f, 0.0f);
	}

	// --- 0F: 破片 ---
	if (spec_.debrisCount > 0 && !debris_.empty()) {
		GPUParticle& burst = *debris_[static_cast<size_t>(nextDebris_)];
		nextDebris_ = (nextDebris_ + 1) % static_cast<int>(debris_.size());

		burst.SetEmitPosition(position);
		burst.SetEmitRadius(0.6f * s);

		// 全方位へ散らす。被弾の火花と違って「当たった向き」が無いので、
		// 偏らせる理由がない
		float speed = spec_.debrisSpeed * s;
		burst.SetVelocityRange({ -speed, -speed * 0.4f, -speed }, { speed, speed, speed });

		burst.SetLifeTimeRange(spec_.debrisLife * 0.45f, spec_.debrisLife);
		// x が太さ、y が飛ぶ向きの長さ。長さだけ幅を持たせて、揃った棒が並ばないようにする
		burst.SetScaleRange(
			{ spec_.debrisWidth * s, spec_.debrisLength * s * 0.4f, spec_.debrisWidth * s },
			{ spec_.debrisWidth * s, spec_.debrisLength * s, spec_.debrisWidth * s });
		burst.SetColorRange(spec_.debrisColor, { 1.0f, 1.0f, 1.0f });
		burst.SetEndColor(spec_.debrisColor, 0.12f);

		burst.Emit(static_cast<uint32_t>(spec_.debrisCount));
	}

	// --- 遅れて出るもの ---
	// ここで即座に出さずに予約へ積むのが、火花との唯一の構造上の違い
	if (spec_.shockRadius > 0.0f) {
		Pending shock;
		shock.remainingFrames = (std::max)(0, spec_.shockDelay);
		shock.position = position;
		shock.radius = spec_.shockRadius * s;
		shock.frames = spec_.shockFrames;
		shock.color = spec_.shockColor;
		pending_.push_back(shock);
	}

	// 追い爆発を散らす。球の向きと同じ乱数の続きを使う
	for (int i = 0; i < spec_.secondaryCount; ++i) {
		Pending secondary;
		secondary.remainingFrames = spec_.secondaryDelay + spec_.secondaryInterval * i;
		secondary.position = position;
		secondary.position.x += RandomSigned(random_) * spec_.secondarySpread * s;
		secondary.position.y += RandomSigned(random_) * spec_.secondarySpread * s * 0.6f;
		secondary.position.z += RandomSigned(random_) * spec_.secondarySpread * s;
		secondary.radius = spec_.fireballRadius * spec_.secondaryScale * s;
		secondary.frames = spec_.fireballFrames;
		secondary.color = spec_.fireballColor;
		pending_.push_back(secondary);
	}
}

void ExplosionEffect::Update() {
	// 予約を1フレーム進める。0になったものを出して取り除く
	for (size_t i = 0; i < pending_.size();) {
		if (--pending_[i].remainingFrames > 0) {
			++i;
			continue;
		}

		const Pending& ready = pending_[i];
		PlayRing(ready.position, ready.radius, ready.frames, ready.color, 0.20f);

		// 順番は見た目に関係ないので、末尾と入れ替えて詰める
		pending_[i] = pending_.back();
		pending_.pop_back();
	}

	for (auto& burst : debris_) {
		burst->Update();
	}
	for (auto& blast : blasts_) {
		blast->Update();
	}
	for (auto& ring : rings_) {
		ring->Update();
	}
}

void ExplosionEffect::Clear() {
	// これから出るはずだった追い爆発を捨てる。粒より先に消しておく
	pending_.clear();

	for (auto& burst : debris_) {
		burst->Clear();
	}
	for (auto& blast : blasts_) {
		blast->Stop();
	}
	for (auto& ring : rings_) {
		ring->Stop();
	}

	nextRing_ = 0;
	nextBlast_ = 0;
	nextDebris_ = 0;
	spawnCount_ = 0;
}

void ExplosionEffect::Draw(const Camera& camera) {
	for (auto& burst : debris_) {
		burst->Draw(camera);
	}
	// 球を板より先に描く。深度を書かないので順番は見た目に効かないが、
	// 「中心の白熱（板）が球の上に乗る」形を意図として固定しておく
	for (auto& blast : blasts_) {
		if (blast->IsPlaying()) {
			blast->Draw(camera);
		}
	}

	// 再生が終わったリングは描かない。アルファ0でも枚数ぶん描画命令が積まれるため
	for (auto& ring : rings_) {
		if (ring->IsPlaying()) {
			ring->Draw(camera);
		}
	}
}

void ExplosionEffect::DrawImGui() {
#ifdef _DEBUG
	ImGui::Text("Explosions: %d  (pending %d)", spawnCount_, static_cast<int>(pending_.size()));
	if (!ImGui::CollapsingHeader("Explosion")) {
		return;
	}

	ImGui::SeparatorText("Fireball");
	ImGui::DragFloat("Radius", &spec_.fireballRadius, 0.05f, 0.0f, 60.0f);
	ImGui::DragInt("Frames", &spec_.fireballFrames, 0.2f, 1, 120);
	ImGui::ColorEdit3("Color##fireball", &spec_.fireballColor.x);

	ImGui::SeparatorText("Flash");
	ImGui::DragFloat("Radius##flash", &spec_.flashRadius, 0.05f, 0.0f, 60.0f);
	ImGui::DragInt("Frames##flash", &spec_.flashFrames, 0.2f, 1, 60);
	ImGui::ColorEdit3("Color##flash", &spec_.flashColor.x);

	ImGui::SeparatorText("Blast (sphere)");
	ImGui::DragFloat("Radius##blast", &spec_.blastRadius, 0.05f, 0.0f, 60.0f);
	ImGui::DragInt("Frames##blast", &spec_.blastFrames, 0.2f, 1, 120);
	ImGui::DragFloat("Start Rate##blast", &spec_.blastStartRate, 0.005f, 0.0f, 1.0f);
	ImGui::DragFloat2("UV Scroll/sec##blast", &spec_.blastScroll.x, 0.01f, -4.0f, 4.0f);
	ImGui::ColorEdit3("Color##blast", &spec_.blastColor.x);

	ImGui::SeparatorText("Shockwave");
	ImGui::DragFloat("Radius##shock", &spec_.shockRadius, 0.1f, 0.0f, 120.0f);
	ImGui::DragInt("Frames##shock", &spec_.shockFrames, 0.2f, 1, 120);
	ImGui::DragInt("Delay##shock", &spec_.shockDelay, 0.2f, 0, 60);
	ImGui::ColorEdit3("Color##shock", &spec_.shockColor.x);

	ImGui::SeparatorText("Secondary");
	ImGui::DragInt("Count##second", &spec_.secondaryCount, 0.2f, 0, 8);
	ImGui::DragInt("Interval##second", &spec_.secondaryInterval, 0.2f, 1, 60);
	ImGui::DragInt("Delay##second", &spec_.secondaryDelay, 0.2f, 0, 60);
	ImGui::DragFloat("Scale##second", &spec_.secondaryScale, 0.01f, 0.05f, 2.0f);
	ImGui::DragFloat("Spread##second", &spec_.secondarySpread, 0.05f, 0.0f, 20.0f);

	ImGui::SeparatorText("Debris");
	ImGui::DragInt("Count##debris", &spec_.debrisCount, 0.5f, 0, 128);
	ImGui::DragFloat("Speed##debris", &spec_.debrisSpeed, 0.005f, 0.0f, 4.0f);
	ImGui::DragFloat("Width##debris", &spec_.debrisWidth, 0.005f, 0.005f, 3.0f);
	ImGui::DragFloat("Length##debris", &spec_.debrisLength, 0.01f, 0.01f, 12.0f);
	ImGui::DragFloat("Life##debris", &spec_.debrisLife, 0.005f, 0.01f, 3.0f);
	ImGui::ColorEdit3("Color##debris", &spec_.debrisColor.x);
#endif
}
