#include "InputSystems.h"

#include <cmath>
#include <numbers>

#include "InputComponents.h"
#include "InputMapLibrary.h"
#include "ECS/Collision/CharacterBody.h"
#include "ECS/Components.h"
#include "ECS/CameraRig.h"
#include "ECS/EditorView.h"
#include "ECS/World.h"

using MyMath::Vector2;
using MyMath::Vector3;

namespace EwanEngine {

	//=============================================================================
	// 内部の道具（判定）
	//=============================================================================


	namespace {
		/// <summary>秒を引き算で数えるときの端数の許し</summary>
		constexpr float kTimeEpsilon = 1e-5f;

		// ===== 表が替わったときに状態を作り直す =====
		/// <summary>
		/// 同じファイルの表が差し替わったとき（`carry`）は、名前と種類が同じ操作の状態（押している・ダブルタップの待ち）を引き継ぐ。
		/// 並びが変わっても名前で合わせるので、エディタで操作を足しても、押しっぱなしが「押した瞬間」にならない。
		/// 別のファイルに替えたときは、全部まっさらから
		/// </summary>
		void RebuildStates(InputCommandComponent::Runtime& rt, const std::shared_ptr<InputMap>& next, bool carry) {
			std::vector<InputActionState> states(next ? next->GetActions().size() : 0);
			if (carry && rt.map && next) {
				// --- 状態を名前で引き継ぐ ---
				const auto& oldDefs = rt.map->GetActions();
				const auto& newDefs = next->GetActions();
				for (size_t i = 0; i < newDefs.size(); ++i) {
					const int old = rt.map->FindIndex(newDefs[i].name);
					if (old >= 0 && old < static_cast<int>(rt.actions.size()) && oldDefs[old].type == newDefs[i].type) {
						states[i] = rt.actions[old];
					}
				}
				// --- 外から入れている入力（input.press）の番号も名前で付け替える ---
				for (auto& injection : rt.injections) {
					const bool valid = injection.action >= 0 && injection.action < static_cast<int>(oldDefs.size());
					injection.action = valid ? next->FindIndex(oldDefs[injection.action].name) : -1;
				}
				// 無くなった操作の分は捨てる（std::erase_if は条件に合う要素を全部取り除く）
				std::erase_if(rt.injections, [](const auto& injection) { return injection.action < 0; });
			} else {
				// 別のファイル: 番号の意味が変わるので、外から入れている入力も捨てる
				rt.injections.clear();
			}
			rt.actions = std::move(states);
		}

		// ===== 割り当ての表を受け取る（替わったときだけ作り直す） =====
		/// <summary>
		/// 表は InputMapLibrary から毎回受け取る（同じファイルを使う物は同じ表。保存・書き換えで差し替わる）。
		/// map の名前が変わったら状態はまっさら、同じファイルの表が差し替わったら名前で引き継ぐ
		/// </summary>
		void EnsureMap(InputCommandComponent& command) {
			auto& rt = command.runtime;
			// Inspector の「読み直す」: 同じファイルを使う物みんなの表を読み直す
			if (rt.reloadRequested) {
				rt.reloadRequested = false;
				InputMapLibrary::Reload(command.map);
			}
			std::shared_ptr<InputMap> map = InputMapLibrary::Get(command.map);
			const bool samePath = rt.loadedPath == command.map;
			if (samePath && map == rt.map) { return; }
			RebuildStates(rt, map, samePath);
			rt.loadedPath = command.map;
			rt.map = std::move(map);
		}

		// ===== 2軸を8方向の番号に丸める =====
		/// <summary>8方向に丸めた番号（右が0、反時計回り）。倒していなければ -1</summary>
		int QuantizeDirection(const Vector2& v) {
			if (v.x * v.x + v.y * v.y < 0.25f) { return -1; }
			const float step = std::numbers::pi_v<float> / 4.0f;
			const int index = static_cast<int>(std::lround(std::atan2(v.y, v.x) / step));
			return (index % 8 + 8) % 8;
		}

		// ===== 方向の番号を単位ベクトルに戻す =====
		Vector2 DirectionVector(int index) {
			if (index < 0) { return { 0.0f, 0.0f }; }
			const float angle = static_cast<float>(index) * std::numbers::pi_v<float> / 4.0f;
			return { std::cos(angle), std::sin(angle) };
		}

		// ===== 操作1つの判定 =====
		/// <summary>
		/// 1つの操作の判定。ボタンは「方向が1つしかない2軸」として同じ道を通します。
		/// </summary>
		/// <param name="dt">スロー・ヒットストップに左右されない、この更新の秒（猶予は人の手の速さで数える）</param>
		void Evaluate(const InputActionDef& def, InputActionState& s, float dt) {
			// --- 今の値と方向 ---
			const bool isAxis = def.type == InputActionType::Axis2;
			s.axis = isAxis ? s.source.axis : (s.source.down ? Vector2{ 0.0f, 1.0f } : Vector2{ 0.0f, 0.0f });
			const int direction = isAxis ? QuantizeDirection(s.axis) : (s.source.down ? 0 : -1);
			s.down = direction != -1;

			// --- 押した瞬間・離した瞬間 ---
			// 2軸は「別の方向へ入れ直した」も押した瞬間に数える（ステップの方向入れ直し）
			s.pressed = direction != -1 && direction != s.memory.direction;
			s.released = !s.down && s.memory.down;
			s.doubleTap = false;
			s.singleTap = false;

			// --- ダブルタップと単押しの確定 ---
			if (def.doubleTapSeconds > 0.0f) {
				auto& m = s.memory;
				if (s.pressed) {
					if (m.secondsLeft > 0.0f && direction == m.tapDirection) {
						s.doubleTap = true;
						s.tapDirection = DirectionVector(direction);
						// 3回目がすぐ次のダブルタップにならないよう、数え直し
						m.secondsLeft = 0.0f;
						m.tapDirection = -1;
					} else {
						// 待っている間に別の方向を入れたら、前のは単押しで確定させてから数え直す
						if (m.secondsLeft > 0.0f) {
							s.singleTap = true;
							s.tapDirection = DirectionVector(m.tapDirection);
						}
						m.tapDirection = direction;
						m.secondsLeft = def.doubleTapSeconds;
					}
				} else if (m.secondsLeft > 0.0f && (m.secondsLeft -= dt) <= kTimeEpsilon) {
					// 小数の引き算の端数で1回遅れないよう、ほぼ 0 なら過ぎたことにする
					m.secondsLeft = 0.0f;
					s.singleTap = true;
					s.tapDirection = DirectionVector(m.tapDirection);
					m.tapDirection = -1;
				}
			}

			// ボタンに方向は無い（内部で使った番号0は外へ見せない）
			if (!isAxis) { s.tapDirection = { 0.0f, 0.0f }; }

			// --- 次の更新のための記憶 ---
			s.memory.down = s.down;
			s.memory.direction = direction;
			if (s.pressed) { ++s.counts.pressed; }
			if (s.doubleTap) { ++s.counts.doubleTap; }
			if (s.singleTap) { ++s.counts.singleTap; }

			// 書かなかった入力元のフレームは「何も押していない」にする
			s.source = {};
		}
	}

	//=============================================================================
	// PlayerInput システム
	//=============================================================================


	// ===== キーとパッドを読んで source に書く =====
	void PlayerInputSystem::Update(World& world) {
		// エディタが割り当てを「押して決める」のを待っている間（決めた物を離すまでも）は、キーもパッドもゲームに渡さない
		// （Space を決めた瞬間に跳ぶ、にならないように。入力元に書かなければ「押していない」になる）
		if (EditorView::IsCapturingInput()) { return; }
		// Debug ビューでも、ゲームはキーとパッドを読む（自由なカメラで見ながら遊べる）。
		// ただし右ボタンを押して WASDQE で飛んでいる間は、キーはカメラの物。ゲームには何も押していないことにする
		// （入力元に書かなければ、その操作は「押していない」になる。窓口の input.press は別の道なので効く）
		if (EditorView::IsDebug() && EditorView::IsEditorUsingKeys()) { return; }
		world.ForEach<PlayerInputComponent, InputCommandComponent>(
			[&](Entity&, PlayerInputComponent& player, InputCommandComponent& command) {
				EnsureMap(command);
				if (!player.enabled || !command.runtime.map) { return; }

				const auto& defs = command.runtime.map->GetActions();
				for (size_t i = 0; i < defs.size(); ++i) {
					InputActionState::Source& source = command.runtime.actions[i].source;
					for (const InputBinding& binding : defs[i].bindings) {
						if (defs[i].type == InputActionType::Axis2) {
							// キーボードとパッドを同時に触ったら足す（長さは最後に1へ丸める）
							const Vector2 v = ReadAxis2(binding, player.pad);
							source.axis.x += v.x;
							source.axis.y += v.y;
						} else {
							source.down = source.down || ReadButton(binding, player.pad);
						}
					}
					const float length = std::sqrt(source.axis.x * source.axis.x + source.axis.y * source.axis.y);
					if (length > 1.0f) { source.axis = { source.axis.x / length, source.axis.y / length }; }
				}
			});
	}

	//=============================================================================
	// InputCommand システム
	//=============================================================================


	// ===== source から判定を作る =====
	void InputCommandSystem::Update(World& world) {
		world.ForEach<InputCommandComponent>([&](Entity&, InputCommandComponent& command) {
			EnsureMap(command);
			if (!command.runtime.map) { return; }

			// --- 外から入れた入力を重ねる ---
			// 外から入れた入力を、入力元が書いた値に重ねる（判定は人の入力と同じ道を通る）
			auto& injections = command.runtime.injections;
			for (auto& injection : injections) {
				if (injection.action < 0 || injection.action >= static_cast<int>(command.runtime.actions.size())) { continue; }
				InputActionState::Source& source = command.runtime.actions[injection.action].source;
				source.down = source.down || injection.down;
				if (injection.axis.x != 0.0f || injection.axis.y != 0.0f) { source.axis = injection.axis; }
				--injection.updatesLeft;
			}
			// std::erase_if は条件に合う要素を vector から全部消す（押し終わった入力を捨てる）
			std::erase_if(injections, [](const auto& injection) { return injection.updatesLeft <= 0; });

			// --- 操作ごとに判定する ---
			const auto& defs = command.runtime.map->GetActions();
			for (size_t i = 0; i < defs.size(); ++i) {
				Evaluate(defs[i], command.runtime.actions[i], world.Clock().UnscaledDeltaTime());
			}
		});
	}

	//=============================================================================
	// CommandMove システム
	//=============================================================================


	namespace {
		// ===== カメラの右と前を地面に落とす =====
		/// <summary>使っているカメラ（見せる姿勢。CameraFollow で回した向きも）の右と前を地面（XZ）に落としたもの。カメラが無ければ世界の向き</summary>
		void GetCameraBasis(World& world, Vector2& right, Vector2& forward) {
			right = { 1.0f, 0.0f };
			forward = { 0.0f, 1.0f };
			if (const CameraComponent* camera = CameraRig::Used(world)) {
				{
					// 行ベクトルの流儀なので、ワールド行列（ビューの逆）の1行目が右、3行目が前。前の更新の見せる姿勢
					const MyMath::Matrix4x4 world = MyMath::Inverse(camera->runtime.view);
					const auto& m = world.m;
					Vector2 r = { m[0][0], m[0][2] };
					Vector2 f = { m[2][0], m[2][2] };
					const float rl = std::sqrt(r.x * r.x + r.y * r.y);
					const float fl = std::sqrt(f.x * f.x + f.y * f.y);
					// 真下を向いたカメラは前が地面に落ちないので、そのときは世界の向きのまま
					if (rl > 1e-4f && fl > 1e-4f) {
						right = { r.x / rl, r.y / rl };
						forward = { f.x / fl, f.y / fl };
					}
				}
			}
		}
	}

	// ===== 2軸の入力で地面の上を動かす =====
	void CommandMoveSystem::Update(World& world) {
		Vector2 camRight;
		Vector2 camForward;
		GetCameraBasis(world, camRight, camForward);

		world.ForEach<TransformComponent, InputCommandComponent, CommandMoveComponent>(
			[&](Entity& entity, TransformComponent& transform, InputCommandComponent& command, CommandMoveComponent& move) {
				if (!move.enabled) { return; }
				const Vector2 input = command.Axis(move.action);
				if (input.x == 0.0f && input.y == 0.0f) { return; }

				const Vector2 right = move.cameraRelative ? camRight : Vector2{ 1.0f, 0.0f };
				const Vector2 forward = move.cameraRelative ? camForward : Vector2{ 0.0f, 1.0f };
				const Vector3 dir = {
					right.x * input.x + forward.x * input.y,
					0.0f,
					right.y * input.x + forward.y * input.y,
				};
				if (CharacterBodyComponent* body = entity.Get<CharacterBodyComponent>()) {
					// 体がある物は、速さを頼むだけ（壁や坂は CharacterBody が解く）
					body->RequestMove(dir * move.speed);
				} else {
					// 速さは毎秒。スロー・ヒットストップが効く
					const float step = move.speed * world.Clock().DeltaTime();
					transform.position.x += dir.x * step;
					transform.position.z += dir.z * step;
				}
				if (move.faceMove) {
					// Y 軸回りに yaw だけ回すと、前（+Z）が (sin, cos) を向く
					transform.rotation = MyMath::MakeRotateAxisAngleQuaternion({ 0.0f, 1.0f, 0.0f }, std::atan2(dir.x, dir.z));
				}
			});
	}
}
