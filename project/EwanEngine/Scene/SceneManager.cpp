#include "SceneManager.h"
#include "Base/DirectXCommon.h"
#include "Base/FrameTimer.h"
#include "Debug/EditorPanels.h"
#include <Windows.h>
#include <algorithm>

#ifdef USE_IMGUI
#include "externals/imgui/imgui.h"
#endif

namespace EwanEngine {

	SceneManager::~SceneManager() {
		Clear();
	}

	void SceneManager::Register(const std::string& name, SceneFactory factory, TransitionFactory defaultTransition) {
		for (auto& [registeredName, entry] : registry_) {
			if (registeredName == name) {
				entry = Entry{ std::move(factory), std::move(defaultTransition) };
				return;
			}
		}
		registry_.emplace_back(name, Entry{ std::move(factory), std::move(defaultTransition) });
	}

	void SceneManager::Start(const std::string& name) {
		Change(name);
		// 最初の描画までにシーンが要るので、区切りを待たずにここで入れる
		ApplyRequests();
	}

	void SceneManager::Start(std::unique_ptr<IScene> first) {
		Change(std::move(first));
		ApplyRequests();
	}

	void SceneManager::Change(const std::string& name) {
		for (const auto& [registeredName, entry] : registry_) {
			if (registeredName == name) {
				Change(name, entry.defaultTransition ? entry.defaultTransition() : nullptr);
				return;
			}
		}
		OutputDebugStringA(("[SceneManager] unregistered scene: " + name + "\n").c_str());
	}

	void SceneManager::Change(const std::string& name, std::unique_ptr<ISceneTransition> transition) {
		for (const auto& [registeredName, entry] : registry_) {
			if (registeredName == name) {
				Request request;
				request.kind = Request::Kind::Change;
				request.factory = entry.factory;
				request.name = name;
				request.transition = std::move(transition);
				requests_.push_back(std::move(request));
				return;
			}
		}
		OutputDebugStringA(("[SceneManager] unregistered scene: " + name + "\n").c_str());
	}

	void SceneManager::Change(std::unique_ptr<IScene> next, std::unique_ptr<ISceneTransition> transition) {
		Request request;
		request.kind = Request::Kind::Change;
		request.scene = std::move(next);
		request.transition = std::move(transition);
		requests_.push_back(std::move(request));
	}

	void SceneManager::Push(std::unique_ptr<IScene> overlay) {
		Request request;
		request.kind = Request::Kind::Push;
		request.scene = std::move(overlay);
		requests_.push_back(std::move(request));
	}

	void SceneManager::Pop() {
		Request request;
		request.kind = Request::Kind::Pop;
		requests_.push_back(std::move(request));
	}

	void SceneManager::Update() {
		CollectRetired();

		if (!stack_.empty()) {
			for (size_t i = FirstUpdated(); i < stack_.size(); ++i) {
				IScene* scene = stack_[i].get();
				++scene->frame_;
				scene->Update();
			}
		}

		UpdateTransition();
		ApplyRequests();
	}

	void SceneManager::Draw() {
		if (!stack_.empty()) {
			for (size_t i = FirstDrawn(); i < stack_.size(); ++i) {
				stack_[i]->Draw();
			}
		}
	}

	void SceneManager::DrawUI() {
		if (!stack_.empty()) {
			for (size_t i = FirstDrawn(); i < stack_.size(); ++i) {
				stack_[i]->DrawUI();
			}
		}

		// 遷移の絵は一番上。HUD も含めて全部の上に重ねます
		if (transition_) {
			transition_->Draw(stage_, transitionFrame_);
		}
	}

	void SceneManager::DrawGameViewOverlay(float left, float top, float width, float height) {
		if (!stack_.empty()) { stack_.back()->DrawGameViewOverlay(left, top, width, height); }
	}

	void SceneManager::DrawGameViewToolbar() {
		if (!stack_.empty()) { stack_.back()->DrawGameViewToolbar(); }
	}

	void SceneManager::DrawImGui() {
#ifdef USE_IMGUI
		// 操作の言葉は日本語、パネルの名前は英語（docs/design/editor.md）
		if (EditorPanels::Begin("Scenes")) {

		ImGui::Text("積み重ね（下 → 上）");
		for (size_t i = 0; i < stack_.size(); ++i) {
			ImGui::BulletText("%s  (%d F)", stackNames_[i].c_str(), stack_[i]->frame_);
		}

		if (transition_) {
			const bool isOut = (stage_ == ISceneTransition::Stage::Out);
			ImGui::Text("切り替え: %s %d / %d  → %s", isOut ? "消える" : "現れる", transitionFrame_,
				transition_->GetFrames(stage_), isOut ? pendingName_.c_str() : "");
		} else {
			ImGui::TextDisabled("切り替え: 無し");
		}
		ImGui::TextDisabled("捨てる前（GPU を待っている）: %zu", retired_.size());

		ImGui::SeparatorText("移る");
		for (size_t i = 0; i < registry_.size(); ++i) {
			if (i > 0) {
				ImGui::SameLine();
			}
			if (ImGui::Button(registry_[i].first.c_str())) {
				Change(registry_[i].first);
			}
		}

		ImGui::End();
		}
#endif

		for (const auto& scene : stack_) {
			scene->DrawImGui();
		}
	}

	void SceneManager::Clear() {
		for (auto it = stack_.rbegin(); it != stack_.rend(); ++it) {
			(*it)->Finalize();
		}
		stack_.clear();
		stackNames_.clear();
		retired_.clear();
		requests_.clear();
		transition_.reset();
		pendingScene_.reset();
		pendingFactory_ = nullptr;
		pendingName_.clear();
	}

	void SceneManager::ApplyRequests() {
		// 処理中に積まれた予約（Initialize の中で Change した、など）は次の区切りへ回す
		std::vector<Request> requests = std::move(requests_);
		requests_.clear();

		for (Request& request : requests) {
			switch (request.kind) {
			case Request::Kind::Change:
				BeginChange(request);
				break;

			case Request::Kind::Push:
				if (!request.scene) {
					break;
				}
				if (!stack_.empty()) {
					stack_.back()->OnCovered();
				}
				request.scene->manager_ = this;
				request.scene->frame_ = 0;
				stackNames_.push_back(request.scene->GetDebugName());
				stack_.push_back(std::move(request.scene));
				stack_.back()->Initialize();
				break;

			case Request::Kind::Pop:
				if (stack_.empty()) {
					break;
				}
				stack_.back()->Finalize();
				Retire(std::move(stack_.back()));
				stack_.pop_back();
				stackNames_.pop_back();
				if (!stack_.empty()) {
					stack_.back()->OnUncovered();
				}
				break;
			}
		}
	}

	void SceneManager::BeginChange(Request& request) {
		if (transition_) {
			// 遷移の途中で別の切り替えを始めると、どちらのシーンへ行くのか決まらなくなる
			OutputDebugStringA("[SceneManager] change ignored: a transition is in progress\n");
			return;
		}

		pendingScene_ = std::move(request.scene);
		pendingFactory_ = std::move(request.factory);
		pendingName_ = request.name;
		transition_ = std::move(request.transition);

		if (!transition_) {
			SwapToPending();
			return;
		}

		// 覆う相手がいない（最初のシーン）か、覆う演出が無い。すぐ入れて、明けるところから
		if (stack_.empty() || transition_->GetFrames(ISceneTransition::Stage::Out) <= 0) {
			transition_->OnCovered();
			SwapToPending();
			stage_ = ISceneTransition::Stage::In;
			transitionFrame_ = 0;
			if (transition_->GetFrames(ISceneTransition::Stage::In) <= 0) {
				transition_.reset();
			}
			return;
		}

		stage_ = ISceneTransition::Stage::Out;
		transitionFrame_ = 0;
	}

	void SceneManager::UpdateTransition() {
		if (!transition_) {
			return;
		}

		++transitionFrame_;

		if (stage_ == ISceneTransition::Stage::Out) {
			const int frames = transition_->GetFrames(ISceneTransition::Stage::Out);
			transition_->Update(stage_, (std::min)(transitionFrame_, frames));

			if (transitionFrame_ >= frames) {
				// 覆い切った。**ここで初めて次のシーンを作ります**（重い読み込みを暗転の後ろに隠すため）
				transition_->OnCovered();
				SwapToPending();
				stage_ = ISceneTransition::Stage::In;
				transitionFrame_ = 0;
				if (transition_->GetFrames(ISceneTransition::Stage::In) <= 0) {
					transition_.reset();
				}
			}
			return;
		}

		if (transitionFrame_ > transition_->GetFrames(ISceneTransition::Stage::In)) {
			transition_.reset();
			return;
		}
		transition_->Update(stage_, transitionFrame_);
	}

	void SceneManager::SwapToPending() {
		while (!stack_.empty()) {
			stack_.back()->Finalize();
			Retire(std::move(stack_.back()));
			stack_.pop_back();
		}
		stackNames_.clear();

		std::unique_ptr<IScene> next = pendingScene_
			? std::move(pendingScene_)
			: (pendingFactory_ ? pendingFactory_() : nullptr);
		pendingFactory_ = nullptr;

		if (!next) {
			pendingName_.clear();
			return;
		}

		next->manager_ = this;
		next->frame_ = 0;
		stackNames_.push_back(pendingName_.empty() ? next->GetDebugName() : pendingName_);
		pendingName_.clear();
		stack_.push_back(std::move(next));
		stack_.back()->Initialize();
	}

	void SceneManager::Retire(std::unique_ptr<IScene> scene) {
		retired_.push_back(Retired{ std::move(scene), FrameTimer::GetInstance()->GetFrameCount() });
	}

	void SceneManager::CollectRetired() {
		// GPU は最大 kFramesInFlight フレーム遅れて描いている。外したフレームからそれだけ進めば、もう誰も使っていない
		const uint64_t now = FrameTimer::GetInstance()->GetFrameCount();
		std::erase_if(retired_, [now](const Retired& retired) { return retired.frame + DirectXCommon::kFramesInFlight <= now; });
	}

	size_t SceneManager::FirstUpdated() const {
		size_t first = stack_.size() - 1;
		while (first > 0 && stack_[first]->UpdatesBelow()) {
			--first;
		}
		return first;
	}

	size_t SceneManager::FirstDrawn() const {
		size_t first = stack_.size() - 1;
		while (first > 0 && stack_[first]->DrawsBelow()) {
			--first;
		}
		return first;
	}
}
