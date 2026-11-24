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
#include "Framework/Application.h"
#include "Framework/LaunchOptions.h"
#include "Input/Input.h"

using MyMath::Vector2;
using MyMath::Vector3;

namespace EwanEngine {

	//=============================================================================
	// 内部の道具（判定）
	//=============================================================================


	namespace {
		/// <summary>秒を引き算で数えるときの端数の許し</summary>
		constexpr float kTimeEpsilon = 1e-5f;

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

		// ===== マウスの狙いを2軸にする =====
		/// <summary>
		/// プレイヤーの位置 `from` から、カーソルの下の地面（`from` の高さの水平な面）への向きを、
		/// スティックと同じ「カメラから見た2軸」（x が右・y が奥、長さ1）にします。
		/// カーソルが絵の上に無い・光線が面に当たらない・ちょうど足元を指しているときは false
		/// </summary>
		/// <remarks>
		/// 光線は最後に描いたカメラ（人が見ている絵。Debug ビューなら自由なカメラ）から出す。
		/// 2軸に直すのはゲームのカメラ（GetCameraBasis）で、C# も同じカメラで地面の向きへ戻すので、
		/// どちらのカメラで見ていても地面の上の向きは合う
		/// </remarks>
		bool ReadMouseAim(World& world, const Vector3& from, Vector2& axis) {
			// --- カーソルから地面への光線 ---
			float u = 0.0f;
			float v = 0.0f;
			if (!GetGameViewCursor(u, v)) { return false; }
			Vector3 origin{};
			Vector3 direction{};
			if (!EditorView::ScreenRay(u, v, origin, direction)) { return false; }
			// 水平に近い光線は面に当たらない（当たっても遠すぎる）
			if (std::abs(direction.y) < 1e-4f) { return false; }
			const float t = (from.y - origin.y) / direction.y;
			if (t <= 0.0f) { return false; }

			// --- プレイヤーから当たった点への向き（地面の上） ---
			const float dx = origin.x + direction.x * t - from.x;
			const float dz = origin.z + direction.z * t - from.z;
			const float length = std::sqrt(dx * dx + dz * dz);
			if (length < 1e-3f) { return false; }

			// --- カメラから見た2軸に直す（CommandMove の逆） ---
			Vector2 right;
			Vector2 forward;
			GetCameraBasis(world, right, forward);
			axis = {
				(dx * right.x + dz * right.y) / length,
				(dx * forward.x + dz * forward.y) / length,
			};
			return true;
		}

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


	// ===== マウスのボタンを、絵の上で押し始めた物だけにする =====
	void PlayerInputSystem::UpdateMouseButtons() {
		// Debug ビューの左クリックは物を選ぶ・右ボタンは飛ぶ。押して決めるのを待つ間もエディタの物
		const bool forGame = !EditorView::IsDebug() && !EditorView::IsCapturingInput();
		float u = 0.0f;
		float v = 0.0f;
		const bool onGame = forGame && GetGameViewCursor(u, v);
		for (size_t i = 0; i < mouseWasDown_.size(); ++i) {
			const bool down = Input::GetInstance()->PushMouseButton(static_cast<int>(i));
			if (!down || !forGame) {
				mouseHeld_.down[i] = false;
			} else if (!mouseWasDown_[i]) {
				// 見るのは押し始めだけ。絵の上で押し始めたら、外へ出ても離すまで続ける
				mouseHeld_.down[i] = onGame;
			}
			mouseWasDown_[i] = down;
		}
	}

	// ===== キーとパッドとマウスを読んで source に書く =====
	void PlayerInputSystem::Update(World& world) {
		// 台本（-test）の間は OS の入力を読まない（窓の上にあるユーザーのマウスやキーで、結果が変わらないように。入力は input.press）
		if (!GetLaunchOptions().test.empty()) { return; }
		// 下で戻るときも、押している間の記憶は進めておく（戻ってきたときに「押し始めた」と間違えない）
		UpdateMouseButtons();
		// エディタが割り当てを「押して決める」のを待っている間（決めた物を離すまでも）は、キーもパッドもゲームに渡さない
		// （Space を決めた瞬間に跳ぶ、にならないように。入力元に書かなければ「押していない」になる）
		if (EditorView::IsCapturingInput()) { return; }
		// Debug ビューでも、ゲームはキーとパッドを読む（自由なカメラで見ながら遊べる）。
		// ただし右ボタンを押して WASDQE で飛んでいる間は、キーはカメラの物。ゲームには何も押していないことにする
		// （入力元に書かなければ、その操作は「押していない」になる。窓口の input.press は別の道なので効く）
		if (EditorView::IsDebug() && EditorView::IsEditorUsingKeys()) { return; }

		// マウスを動かしたか（狙いを「最後に触った方」にするため。全員で同じ値）
		const DIMOUSESTATE mouse = Input::GetInstance()->GetMouseMove();
		const bool mouseMoved = mouse.lX != 0 || mouse.lY != 0;

		world.ForEach<PlayerInputComponent, InputCommandComponent>(
			[&](Entity& entity, PlayerInputComponent& player, InputCommandComponent& command) {
				EnsureMap(command);
				if (!player.enabled || !command.runtime.map) { return; }
				if (mouseMoved) { player.runtime.usingMouse = true; }

				const auto& defs = command.runtime.map->GetActions();
				for (size_t i = 0; i < defs.size(); ++i) {
					InputActionState::Source& source = command.runtime.actions[i].source;
					bool hasMouseAim = false;
					for (const InputBinding& binding : defs[i].bindings) {
						// マウスの狙いは、ほかの割り当てを読み終えてから埋める（どちらを使うかを決めるため）
						if (!binding.isComposite && binding.control.kind == InputControl::Kind::MouseAim) {
							hasMouseAim = true;
							continue;
						}
						if (defs[i].type == InputActionType::Axis2) {
							// キーボードとパッドを同時に触ったら足す（長さは最後に1へ丸める）
							const Vector2 v = ReadAxis2(binding, player.pad, &mouseHeld_);
							source.axis.x += v.x;
							source.axis.y += v.y;
						} else {
							source.down = source.down || ReadButton(binding, player.pad, &mouseHeld_);
						}
					}

					// --- マウスの狙い（最後に触った方を使う） ---
					if (hasMouseAim && defs[i].type == InputActionType::Axis2) {
						if (source.axis.x != 0.0f || source.axis.y != 0.0f) {
							// スティックやキーに値がある（同じ更新でマウスも動かしていたら、スティックが勝つ）
							player.runtime.usingMouse = false;
						} else if (player.runtime.usingMouse) {
							const TransformComponent* transform = entity.Get<TransformComponent>();
							Vector2 aim{};
							if (transform) {
								// ワールドの位置（行ベクトルの流儀なので、ワールド行列の4行目）
								const auto& m = transform->runtime.world.m;
								if (ReadMouseAim(world, { m[3][0], m[3][1], m[3][2] }, aim)) { source.axis = aim; }
							}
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
