#include "TitleStage.h"

#include <filesystem>
#include <numbers>

using namespace EwanEngine;
using namespace MyMath;

std::string TitleStage::FindModelFile(const std::string& modelName) {
	if (modelName.empty()) {
		return {};
	}

	// Model::CreateFromGLTF と同じ探し方（先に .gltf、無ければ .glb）
	const std::string directory = "resources/" + modelName + "/";
	std::error_code error;
	for (const char* extension : { ".gltf", ".glb" }) {
		const std::string path = directory + modelName + extension;
		if (std::filesystem::exists(path, error)) {
			return path;
		}
	}
	return {};
}

void TitleStage::Initialize(const TitleStageParams& params) {
	transform_.Initialize();
	camera_.Initialize();

	// 戦闘と同じ空。パスを共有しているので、片方だけ別の空になることはありません
	// （機体への映り込みもこのテクスチャです）
	skybox_ = std::make_unique<Skybox>();
	skybox_->Initialize(DefaultEnvironmentMapPath());

	veil_.Initialize();

	Reload(params);
}

void TitleStage::Reload(const TitleStageParams& params) {
	model_.reset();
	loadedPath_.clear();
	spinAngle_ = 0.0f;

	// **無ければ読みません。** Model::CreateFromGLTF は読めないと assert で止まるので、
	// 絵を置く前でも起動できるようにここで弾きます
	const std::string path = FindModelFile(params.model);
	if (path.empty()) {
		return;
	}

	model_ = Model::CreateFromGLTF(params.model);
	loadedPath_ = path;
}

void TitleStage::SyncThrusters(const TitleStageParams& params) {
	const size_t required = params.thrusters.size();

	if (thrusters_.size() != required) {
		thrusters_.resize(required);
		thrusterMachines_.resize(required);
	}

	for (size_t i = 0; i < required; ++i) {
		// 名前が変わっていなければ触らない。作り直すとGPUParticleを確保し直すことになる
		if (thrusters_[i] && thrusterMachines_[i] == params.thrusters[i].machine) {
			continue;
		}
		thrusters_[i] = std::make_unique<ThrusterEffect>();
		thrusters_[i]->Initialize(params.thrusters[i].machine);
		thrusterMachines_[i] = params.thrusters[i].machine;
	}
}

void TitleStage::Update(const TitleStageParams& params) {
	// **カメラは絵が無くても進めます。** 空はカメラの向きだけで描かれるので、
	// ここを飛ばすと初期化直後の行列のまま固まります
	camera_.translation_ = params.cameraPosition;
	camera_.rotation_ = params.cameraRotation;
	camera_.fovAngleY = params.fovDegrees * std::numbers::pi_v<float> / 180.0f;
	camera_.UpdateMatrix();
	camera_.TransferMatrix();

	// 幕も絵の有無に関係なく。沈める相手は空なので、機体が無くても要ります
	veil_.Apply(params.veil);
	veilAlpha_ = params.veil.color.w;

	// 回さない設定（既定）なら角度は0のまま。ポーズを決めた絵を勝手に回さないため
	spinAngle_ += params.spinPerFrame;

	// **絵が無くても組み立てます。** 噴射の置き場所がこの行列を通るためです
	transform_.translation_ = params.position;
	transform_.rotation_ = params.rotation;
	transform_.rotation_.y += spinAngle_;
	transform_.scale_ = { params.scale, params.scale, params.scale };
	transform_.UpdateMatrix();
	transform_.TransferMatrix();

	if (model_) {
		// ノードのワールド行列を作り直す。**アニメーションは持たせません**
		// （ポーズはBlender側で焼いてある前提。骨のまま出すと素立ちに戻ります）
		model_->Update(transform_, camera_);
	}

	UpdateThrusters(params);
}

void TitleStage::UpdateThrusters(const TitleStageParams& params) {
	SyncThrusters(params);

	for (size_t i = 0; i < thrusters_.size(); ++i) {
		const TitleThruster& anchor = params.thrusters[i];

		ThrusterEffect::EmitContext context;

		// ノズルの根元。**絵の座標系で置いたものを、絵と同じ行列で運びます**
		// （ApplyNozzle が使うのはこの行列の平行移動成分だけです）
		context.jointWorldMatrix =
			MakeTranslateMatrix(TransformVectorByMatrix(anchor.position, transform_.matWorld_));
		context.hasJoint = true;

		// 絵ごと回したぶんを噴射の向きにも足す
		context.facingYaw = transform_.rotation_.y + anchor.yaw;

		// 置物には移動状態が無いので、強さは直接渡します。
		// state は見られませんが、ステップの吹き出しだけ避けるため0フレーム目にはしない
		context.state = Locomotion::State::Ground;
		context.stateFrame = 1;
		context.intensityOverride = anchor.intensity;

		thrusters_[i]->Emit(context);
		thrusters_[i]->Update();
	}
}

void TitleStage::Draw() {
	// 空が先。深度を書かない設定なので、この後に描くものは必ず手前に出ます
	// （戦場の描画順と同じです）
	if (skybox_) {
		skybox_->Draw(camera_);
	}

	// 空を沈める幕。**機体より前に描くので、暗くなるのは空だけです。**
	// スプライトは深度テストOFFなので、この後の3Dが必ず上に来ます
	if (veilAlpha_ > 0.0f) {
		Sprite::PreDraw();
		veil_.Draw();
	}

	if (model_) {
		Model::PreDraw();
		model_->Draw(transform_, camera_);
		Model::PostDraw();
	}

	// 噴射は機体を描き終えてから（戦場と同じ順番。加算合成なので最後に重ねます）
	for (auto& thruster : thrusters_) {
		thruster->Draw(camera_);
	}
}
