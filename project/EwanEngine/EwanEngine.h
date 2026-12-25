#pragma once
#include <string>
#include <cstdint>
#include <cassert>  

#include <objbase.h>

#include "EwanEngine\Base\AssetPath.h"
#include "EwanEngine\Base\WinApp.h"
#include "EwanEngine\Base\GraphicsDevice.h"
#include "EwanEngine\Base\FrameTimer.h"
#include "EwanEngine\3D\Model.h"
#include "EwanEngine\3D\Camera.h"
#include "EwanEngine\3D\WorldTransform.h"
#include "EwanEngine\3D\ObjectColor.h"
#include "EwanEngine\3D\PrimitiveDrawer.h"
#include "EwanEngine\3D\Primitive.h"
#include "EwanEngine\2D\Sprite.h"
#include "EwanEngine\2D\Font.h"
#include "EwanEngine\2D\Text.h"
#include "EwanEngine\2D\ShapeDrawer.h"
#include "EwanEngine\2D\Particle2D.h"
#include "EwanEngine\2D\GPUParticle.h"
#include "EwanEngine\Graphics\TextureManager.h"
#include "EwanEngine\Graphics\Skybox.h"
#include "EwanEngine\Debug\ImGuiManager.h"
#include "EwanEngine\Animation\KeyframeAnimator.h"
#include "EwanEngine\Animation\BodyPartsManager.h"
#include "EwanEngine\Input\Input.h"
#include "EwanEngine\Audio\Audio.h"
#include "EwanEngine\3D\DirectionalLight.h"
#include "EwanEngine\3D\PointLight.h"
#include "EwanEngine\3D\SpotLight.h"
#include "EwanEngine\3D\AxisIndicator.h"
#include "EwanEngine\Math\MyMath.h"
#include "EwanEngine\Debug\Debugcamera.h"
#include "EwanEngine\base\Logger.h"
#include "EwanEngine\Physics\ClothUtility.h"
#include "EwanEngine\Physics\CollisionFunction.h"
#include "EwanEngine\Graphics\ShaderCompiler.h"
#include "EwanEngine\Graphics\GraphicsPipeline.h"
#include "EwanEngine\Graphics\PostEffect.h"
#include "EwanEngine\Graphics\HdrPostProcess.h"
#include "EwanEngine\Graphics\ComputePipeline.h"
#include "EwanEngine\Scene\SceneManager.h"
#include "EwanEngine\Framework\IGame.h"
#include "EwanEngine\Framework\Application.h"

namespace EwanEngine {
	const int32_t kClientWidth = 1920;
	const int32_t kClientHeight = 1080;

	void Initialize(const wchar_t* title = L"LE2A_20_ノナカ_ユアン", int32_t width = kClientWidth, int32_t height = kClientHeight);

	void Finalize();

	bool Update();
} // namespace EwanEngine

