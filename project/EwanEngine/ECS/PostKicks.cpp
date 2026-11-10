#include "PostKicks.h"
#include "GameClock.h"
#include <algorithm>
#include <array>

namespace EwanEngine {

	namespace {
		constexpr std::array<const char*, static_cast<size_t>(PostKicks::Target::kCount)> kNames = {
			"radialBlur", "chromaticAberration", "vignette", "grain", "flash",
		};
	}

	bool PostKicks::Parse(std::string_view name, Target& out) {
		for (size_t i = 0; i < kNames.size(); ++i) {
			if (name == kNames[i]) { out = static_cast<Target>(i); return true; }
		}
		return false;
	}

	const char* PostKicks::Name(Target target) {
		const size_t i = static_cast<size_t>(target);
		return i < kNames.size() ? kNames[i] : "";
	}

	const char* PostKicks::Names() {
		return "radialBlur, chromaticAberration, vignette, grain, flash";
	}

	float PostKicks::Entry::Current() const {
		const float left = 1.0f - elapsed / seconds;
		return left <= 0.0f ? 0.0f : strength * left * left;
	}

	void PostKicks::Kick(Target target, float strength, float seconds, const MyMath::Vector3& color) {
		if (strength <= 0.0f) { return; }
		Entry entry;
		entry.target = target;
		entry.strength = strength;
		// 0 秒でも1回は描かれるように、最短は1刻み
		entry.seconds = (std::max)(seconds, kFixedDeltaTime);
		entry.color = color;
		entries_.push_back(entry);
	}

	void PostKicks::Advance(float seconds) {
		if (seconds <= 0.0f) { return; }
		for (Entry& e : entries_) { e.elapsed += seconds; }
		std::erase_if(entries_, [](const Entry& e) { return e.elapsed >= e.seconds; });
	}

	float PostKicks::Value(Target target) const {
		float value = 0.0f;
		for (const Entry& e : entries_) {
			if (e.target == target) { value = (std::max)(value, e.Current()); }
		}
		return value;
	}

	MyMath::Vector3 PostKicks::FlashColor() const {
		MyMath::Vector3 color = { 1.0f, 1.0f, 1.0f };
		float best = 0.0f;
		for (const Entry& e : entries_) {
			if (e.target == Target::kFlash && e.Current() > best) { best = e.Current(); color = e.color; }
		}
		return color;
	}
}
