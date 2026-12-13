#pragma once
// Live render-size changes under Helix (GTA VI's composite route): what may be reused across a resize, whether the
// running helper can take the new size in place, and the per-size evidence a live test needs (jitter range, which
// route each frame took). Header-only and pure, so the decisions are unit-tested (tests/NativeGpuLiveResizeGuardTests.cpp).
//
// A "render generation" changes on an explicit render or output size change (a preset applied, a live resize
// confirmed), never on a title's own dynamic resolution: those titles change size every few frames and keep their
// history and caches. Anything that holds descriptors, constants or predictions of one generation (the last readable
// TAA descriptors, the composite's table and constants, the jitter predictor's samples) is never served to another.
#include <array>
#include <cmath>
#include <cstdint>

namespace NativeUpscaler::LiveGuard {

// ---- reuse of the last good capture -------------------------------------------------------------------------------
struct Stamp {
	uint64_t generation = 0;
	double   time       = 0;
	bool     valid      = false;
};
// A stored capture may stand in for an unreadable one: only of this generation and while recent.
inline bool Reusable(const Stamp& s, uint64_t generation, double now, double max_age) {
	return s.valid && s.generation == generation && now >= s.time && now - s.time < max_age;
}

// ---- the jitter predictor -----------------------------------------------------------------------------------------
// GTA VI's TAA constants are read every invocation; when a read fails, the title's sequence (exact floats, period
// P <= 32) predicts it from the last 2P invocations. Samples carry their generation: after a resize no prediction is
// made until 2P samples of the new generation exist (the title's constants change with the render size).
class JitterRing {
public:
	struct Sample {
		uint64_t index      = ~0ull;
		uint64_t generation = 0;
		float    x = 0, y = 0;
	};
	static constexpr uint64_t kMaxPeriod = 32;

	// Records this invocation's jitter (have), or predicts it into j. Returns whether j holds a value; *predicted
	// says it came from the sequence. The caller serialises calls.
	bool RecordOrPredict(uint64_t index, uint64_t generation, bool have, float* j, bool* predicted = nullptr) {
		if (predicted != nullptr) *predicted = false;
		if (have) {
			ring_[index % ring_.size()] = {index, generation, j[0], j[1]};
			return true;
		}
		auto at = [&](uint64_t i) -> const Sample* {
			const Sample& e = ring_[i % ring_.size()];
			return e.index == i && e.generation == generation ? &e : nullptr;
		};
		for (uint64_t period = 2; period <= kMaxPeriod && index >= 2 * period + 1; period++) {
			bool ok = true;
			for (uint64_t k = 1; k <= period && ok; k++) {
				const Sample* a = at(index - k);
				const Sample* b = at(index - k - period);
				ok              = a != nullptr && b != nullptr && a->x == b->x && a->y == b->y;
			}
			const Sample* p = ok ? at(index - period) : nullptr;
			if (p != nullptr) {
				j[0]                        = p->x;
				j[1]                        = p->y;
				ring_[index % ring_.size()] = {index, generation, j[0], j[1]};
				if (predicted != nullptr) *predicted = true;
				return true;
			}
		}
		return false;
	}
	void Clear() { ring_ = {}; }

private:
	std::array<Sample, 128> ring_ {}; // >= 2 * kMaxPeriod + 1 and a power of two
	static_assert(sizeof(ring_) / sizeof(Sample) >= 2 * kMaxPeriod + 1);
};

// ---- in-place resize (KYTY_GTA_LIVE_INPLACE=1) --------------------------------------------------------------------
// The helper's imported textures are sized once (its layout); FSR 4 takes any render size up to the layout's colour
// extent (maxRenderSize) per dispatch with the dynamic-resolution flag, and HLX DLSS re-creates its NGX feature when
// the render size changes (Ensure). So a smaller-or-equal render size at the same output needs no new helper.
struct Extent {
	uint32_t w = 0, h = 0;
	[[nodiscard]] bool Holds(uint32_t tw, uint32_t th) const { return tw != 0 && th != 0 && tw <= w && th <= h; }
};
struct InPlaceInput {
	bool     wanted        = false; // the opt-in
	bool     same_backend  = false; // the request keeps the running upscaler
	bool     helper_ready  = false; // connected, healthy, not retiring
	bool     fg_idle       = false; // frame generation drained (the transaction drains it first)
	uint32_t layout_flags  = 0;     // as sent to the helper
	uint32_t cur_w = 0, cur_h = 0;  // the current preset's render size
	uint32_t new_w = 0, new_h = 0;  // the requested one
	Extent   color, depth, motion;  // the helper's input regions
	Extent   reactive;              // 1x1 = no mask region (nothing to hold)
	Extent   output;                // the helper's output region
	uint32_t want_out_w = 3840, want_out_h = 2160;
};
enum class InPlace : int { Ok = 0, NotWanted, BackendChange, HelperNotReady, FgBusy, SameSize, NoDynamicResolution, ExceedsLayout, OutputChanged };
inline const char* InPlaceName(InPlace v) {
	switch (v) {
		case InPlace::Ok: return "ok";
		case InPlace::NotWanted: return "not_wanted";
		case InPlace::BackendChange: return "backend_change";
		case InPlace::HelperNotReady: return "helper_not_ready";
		case InPlace::FgBusy: return "fg_busy";
		case InPlace::SameSize: return "same_size";
		case InPlace::NoDynamicResolution: return "no_dynamic_resolution_flag";
		case InPlace::ExceedsLayout: return "exceeds_layout";
		case InPlace::OutputChanged: return "output_changed";
	}
	return "?";
}
constexpr uint32_t kFlagDynamicResolution = 0x40u; // FFX_UPSCALE_ENABLE_DYNAMIC_RESOLUTION
inline InPlace DecideInPlace(const InPlaceInput& in) {
	if (!in.wanted) return InPlace::NotWanted;
	if (!in.same_backend) return InPlace::BackendChange;
	if (!in.helper_ready) return InPlace::HelperNotReady;
	if (!in.fg_idle) return InPlace::FgBusy;
	if (in.new_w == in.cur_w && in.new_h == in.cur_h) return InPlace::SameSize;
	if ((in.layout_flags & kFlagDynamicResolution) == 0) return InPlace::NoDynamicResolution;
	if (!in.color.Holds(in.new_w, in.new_h) || !in.depth.Holds(in.new_w, in.new_h) || !in.motion.Holds(in.new_w, in.new_h) ||
	    (in.reactive.w > 1 && !in.reactive.Holds(in.new_w, in.new_h))) {
		return InPlace::ExceedsLayout;
	}
	if (in.output.w != in.want_out_w || in.output.h != in.want_out_h) return InPlace::OutputChanged;
	return InPlace::Ok;
}

// The first helper frame at a new render size may re-create HLX DLSS's NGX feature (seconds once, like a start):
// that one frame gets the start's reply window, every other frame keeps the normal one. Armed with the packed size;
// taken by the first frame of exactly that size.
inline uint32_t PackSize(uint32_t w, uint32_t h) { return (w << 16u) | (h & 0xffffu); }

// ---- evidence per render generation (KYTY_GTA_IMAGE_PROBE=1) -----------------------------------------------------
// The jitter HLX gets, in render pixels: a Halton-like sequence lies in (-0.5, 0.5) at every render size. A wrong
// unit conversion shows as a range scaled by the error (e.g. 1.33x at 1440p if the constant were in pixels, not NDC).
class JitterRange {
public:
	static constexpr uint32_t kSamples = 256;
	void Reset() { *this = {}; }
	// Returns true once per generation, when the verdict is ready.
	bool Add(float jx, float jy) {
		if (!std::isfinite(jx) || !std::isfinite(jy)) {
			bad_++;
			return false;
		}
		max_x_ = std::fmax(max_x_, std::fabs(jx));
		max_y_ = std::fmax(max_y_, std::fabs(jy));
		zero_ += (jx == 0.0f && jy == 0.0f) ? 1u : 0u;
		return ++n_ == kSamples;
	}
	[[nodiscard]] const char* Verdict() const {
		if (n_ == 0) return "none";
		if (zero_ == n_) return "zero";
		if (max_x_ > 0.56f || max_y_ > 0.56f) return "too_large";
		if (max_x_ < 0.38f || max_y_ < 0.38f) return "too_small";
		return "ok";
	}
	[[nodiscard]] float MaxX() const { return max_x_; }
	[[nodiscard]] float MaxY() const { return max_y_; }
	[[nodiscard]] uint32_t Count() const { return n_; }
	[[nodiscard]] uint32_t Bad() const { return bad_; }

private:
	float    max_x_ = 0, max_y_ = 0;
	uint32_t n_ = 0, zero_ = 0, bad_ = 0;
};

// Which way each TAA invocation of the composite route went. "armed" invocations skipped the title's TAA (copy4_scale
// stands in) and must each end in an HLX composite; armed - hlx over a window is the number of frames that showed the
// unresolved scene instead (a composite rejected or never seen). The waits kept the title's TAA.
enum class Route : unsigned {
	Armed = 0,      // TAA replaced, composite armed for HLX
	Hlx,            // the composite drew HLX's output
	WaitSize,       // render size is not the preset's (title TAA kept): e.g. a resize the preset does not know
	WaitHelper,     // helper not verified / unhealthy / retiring / not ready (title TAA kept)
	LiveTransition, // the live transaction kept the title's TAA
	Count
};
inline const char* RouteName(Route r) {
	switch (r) {
		case Route::Armed: return "armed";
		case Route::Hlx: return "hlx";
		case Route::WaitSize: return "wait_size";
		case Route::WaitHelper: return "wait_helper";
		case Route::LiveTransition: return "live_transition";
		case Route::Count: break;
	}
	return "?";
}
struct RouteCounts {
	std::array<uint64_t, static_cast<unsigned>(Route::Count)> n {};
	void Add(Route r) { n[static_cast<unsigned>(r)]++; }
	[[nodiscard]] uint64_t Get(Route r) const { return n[static_cast<unsigned>(r)]; }
	// TAA invocations seen (the HLX composites are an outcome of the armed ones)
	[[nodiscard]] uint64_t Invocations() const { return Get(Route::Armed) + Get(Route::WaitSize) + Get(Route::WaitHelper) + Get(Route::LiveTransition); }
	// armed frames whose composite did not take HLX's output (they showed the unresolved scene)
	[[nodiscard]] uint64_t Lost() const { return Get(Route::Armed) > Get(Route::Hlx) ? Get(Route::Armed) - Get(Route::Hlx) : 0; }
	// the share of TAA invocations that ended as HLX frames
	[[nodiscard]] double HlxShare() const { return Invocations() ? static_cast<double>(Get(Route::Hlx)) / static_cast<double>(Invocations()) : 0.0; }
};

} // namespace NativeUpscaler::LiveGuard
