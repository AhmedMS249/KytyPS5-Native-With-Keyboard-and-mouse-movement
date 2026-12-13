// Live render-size changes under Helix (upscaler/liveResizeGuard.h): reuse across a resize, the jitter predictor's
// generations, the in-place decision for GTA VI's live presets, and the per-size evidence counters. Pure, so it runs
// everywhere. Sizes are GTA VI's live presets at its 4K output (LevelSize: 3840 - 128 L, 2160 - 72 L):
// Ultra Performance 1280x720, Performance 1920x1080, Balanced 2304x1296, Quality 2560x1440.
#include "graphics/native_gpu/upscaler/liveResizeGuard.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string_view>

using namespace NativeUpscaler::LiveGuard;

namespace {

int g_checks = 0;
void Check(bool value, const char* message) {
	++g_checks;
	if (!value) {
		std::fprintf(stderr, "NativeGpuLiveResizeGuardTests: failed: %s\n", message);
		std::abort();
	}
}

// ---- reuse ----------------------------------------------------------------------------------------------------------
void TestReuse() {
	const Stamp s {7, 100.0, true};
	Check(Reusable(s, 7, 100.2, 0.5), "same generation, recent: reused");
	Check(!Reusable(s, 8, 100.2, 0.5), "another generation (a resize in between): never reused, however recent");
	Check(!Reusable(s, 7, 100.5, 0.5), "0.5 s old: not reused");
	Check(!Reusable(s, 7, 99.0, 0.5), "a clock before the stamp: not reused");
	Check(!Reusable(Stamp {7, 100.0, false}, 7, 100.1, 0.5), "invalidated: not reused");
}

// ---- jitter predictor -----------------------------------------------------------------------------------------------
// A 32-phase Halton(2,3) sequence centred on the pixel, as FidelityFX's jitter (pixels), here written as GTA VI's
// constants are: NDC-like, so they shrink with the render width (the image-measured scale is -960 at 1920).
double Halton(int i, int b) {
	double f = 1, r = 0;
	while (i > 0) {
		f /= b;
		r += f * (i % b);
		i /= b;
	}
	return r;
}
float Phase(int k, int axis) { return static_cast<float>(Halton(k % 32 + 1, axis == 0 ? 2 : 3) - 0.5); }
float Ndc(int k, int axis, unsigned size) { return Phase(k, axis) * 2.0f / static_cast<float>(size); }

void TestJitterPrediction() {
	JitterRing ring;
	uint64_t   index = 0;
	for (int k = 0; k < 80; k++, index++) {
		float j[2] = {Ndc(k, 0, 1920), Ndc(k, 1, 1080)};
		Check(ring.RecordOrPredict(index, 1, true, j), "record");
	}
	float j[2] {};
	bool  predicted = false;
	Check(ring.RecordOrPredict(index, 1, false, j, &predicted) && predicted, "an unread invocation is predicted from its generation");
	Check(j[0] == Ndc(80, 0, 1920) && j[1] == Ndc(80, 1, 1080), "the prediction is the sequence's next value");
}

// The regression: a live resize 1080p -> 720p changes the constants (NDC at another size). A ring without generations
// (every sample in one generation) mixes both sizes; with them, nothing from 1080p is used at 720p.
void TestJitterAcrossResize() {
	for (bool tagged: {false, true}) {
		JitterRing ring;
		uint64_t   index = 0;
		for (int k = 0; k < 96; k++, index++) {
			float j[2] = {Ndc(k, 0, 1920), Ndc(k, 1, 1080)};
			ring.RecordOrPredict(index, 1, true, j);
		}
		const uint64_t gen = tagged ? 2 : 1;
		// 40 invocations at 720p (fewer than 2 x 32 + 1): the period cannot be confirmed within the new size.
		for (int k = 96; k < 136; k++, index++) {
			float j[2] = {Ndc(k, 0, 1280), Ndc(k, 1, 720)};
			ring.RecordOrPredict(index, gen, true, j);
		}
		float j[2] {};
		bool  predicted = false;
		const bool got = ring.RecordOrPredict(index, gen, false, j, &predicted);
		Check(!got && !predicted, tagged ? "after a resize, no prediction until the new size's sequence is confirmed"
		                                 : "values of two sizes never confirm a period (exact floats)");
		// 64 more at 720p: the new generation's own period is found.
		for (int k = 137; k < 201; k++) {
			float v[2] = {Ndc(k, 0, 1280), Ndc(k, 1, 720)};
			ring.RecordOrPredict(++index, gen, true, v);
		}
		++index;
		Check(ring.RecordOrPredict(index, gen, false, j, &predicted) && predicted, "the new size's sequence predicts again");
		Check(j[0] == Ndc(201, 0, 1280) && j[1] == Ndc(201, 1, 720), "with the new size's values");
	}
	// Constants that do not change with the size (pixel units) and a sequence that continues across the resize: values
	// of both sizes are identical, so an untagged ring keeps predicting (correctly, in that case). The tagged ring is
	// conservative: it waits for 2P samples of the new size (unread frames get no jitter meanwhile; GTA VI's constants
	// are NDC-like, so it has nothing to lose there). Exact-float period checks already reject a restarted sequence.
	for (bool tagged: {false, true}) {
		JitterRing ring;
		uint64_t   index = 0;
		for (int k = 0; k < 100; k++, index++) {
			float j[2] = {Phase(k, 0), Phase(k, 1)};
			ring.RecordOrPredict(index, 1, true, j);
		}
		const uint64_t gen = tagged ? 2 : 1;
		for (int k = 100; k < 110; k++, index++) {
			float j[2] = {Phase(k, 0), Phase(k, 1)};
			ring.RecordOrPredict(index, gen, true, j);
		}
		float j[2] {};
		const bool got = ring.RecordOrPredict(index, gen, false, j);
		Check(got == !tagged, tagged ? "tagged: no prediction from the previous size's samples" : "untagged: predicts across sizes");
		if (got) Check(j[0] == Phase(110, 0) && j[1] == Phase(110, 1), "(continuing size-independent sequence: right value)");
		// A sequence restarted at the resize (phase 0 at index 100): neither ring predicts from mixed samples.
		JitterRing restart;
		index = 0;
		for (int k = 0; k < 100; k++, index++) {
			float v[2] = {Phase(k, 0), Phase(k, 1)};
			restart.RecordOrPredict(index, 1, true, v);
		}
		for (int k = 0; k < 10; k++, index++) {
			float v[2] = {Phase(k, 0), Phase(k, 1)};
			restart.RecordOrPredict(index, gen, true, v);
		}
		Check(!restart.RecordOrPredict(index, gen, false, j), "a restarted sequence is never predicted from the old phases");
	}
}

void TestJitterClear() {
	JitterRing ring;
	for (uint64_t i = 0; i < 80; i++) {
		float j[2] = {Phase(static_cast<int>(i), 0), Phase(static_cast<int>(i), 1)};
		ring.RecordOrPredict(i, 1, true, j);
	}
	ring.Clear();
	float j[2] {};
	Check(!ring.RecordOrPredict(80, 1, false, j), "a cleared ring predicts nothing");
}

// ---- in-place decision ----------------------------------------------------------------------------------------------
InPlaceInput Gta(uint32_t layout_w, uint32_t layout_h, uint32_t from_h, uint32_t to_h) {
	InPlaceInput in;
	in.wanted       = true;
	in.same_backend = true;
	in.helper_ready = true;
	in.fg_idle      = true;
	in.layout_flags = 0x8u | 0x10u | 0x40u; // GTA VI's composite route: inverted, infinite, dynamic resolution (no HDR)
	in.cur_w = from_h * 16u / 9u, in.cur_h = from_h;
	in.new_w = to_h * 16u / 9u, in.new_h = to_h;
	in.color = in.depth = in.motion = {layout_w, layout_h};
	in.reactive = {1, 1};
	in.output   = {3840, 2160};
	return in;
}
void TestInPlace() {
	Check(Gta(1920, 1080, 1080, 720).new_w == 1280 && Gta(1920, 1080, 1080, 1296).new_w == 2304, "16:9 preset widths");
	Check(DecideInPlace(Gta(1920, 1080, 1080, 720)) == InPlace::Ok, "1080 start -> 720: fits the layout");
	Check(DecideInPlace(Gta(1920, 1080, 720, 1080)) == InPlace::Ok, "back to 1080 inside a 1080 layout");
	Check(DecideInPlace(Gta(2560, 1440, 1440, 1080)) == InPlace::Ok, "1440 start -> 1080");
	Check(DecideInPlace(Gta(2560, 1440, 1440, 1296)) == InPlace::Ok, "1440 start -> 1296");
	Check(DecideInPlace(Gta(1920, 1080, 1080, 1440)) == InPlace::ExceedsLayout, "1080 layout -> 1440: restart path");
	Check(DecideInPlace(Gta(1920, 1080, 1080, 1296)) == InPlace::ExceedsLayout, "1080 layout -> 1296: restart path");
	Check(DecideInPlace(Gta(1920, 1080, 1080, 1080)) == InPlace::SameSize, "no size change");
	auto in = Gta(1920, 1080, 1080, 720);
	in.wanted = false;
	Check(DecideInPlace(in) == InPlace::NotWanted, "opt-in only");
	in = Gta(1920, 1080, 1080, 720);
	in.same_backend = false;
	Check(DecideInPlace(in) == InPlace::BackendChange, "an upscaler change restarts");
	in = Gta(1920, 1080, 1080, 720);
	in.helper_ready = false;
	Check(DecideInPlace(in) == InPlace::HelperNotReady, "no running, healthy helper: restart path");
	in = Gta(1920, 1080, 1080, 720);
	in.fg_idle = false;
	Check(DecideInPlace(in) == InPlace::FgBusy, "frame generation still owns resources");
	in = Gta(1920, 1080, 1080, 720);
	in.layout_flags &= ~kFlagDynamicResolution;
	Check(DecideInPlace(in) == InPlace::NoDynamicResolution, "a layout without dynamic resolution keeps one size");
	in = Gta(1920, 1080, 1080, 720);
	in.depth = {1280, 720};
	in.new_h = 720, in.new_w = 1280;
	Check(DecideInPlace(in) == InPlace::Ok, "exactly the new size fits");
	in.motion = {1279, 720};
	Check(DecideInPlace(in) == InPlace::ExceedsLayout, "every input region must hold it");
	in = Gta(1920, 1080, 1080, 1296);
	in.depth = in.motion = {2560, 1440};
	Check(DecideInPlace(in) == InPlace::ExceedsLayout, "the colour region alone too small");
	in = Gta(1920, 1080, 1080, 720);
	in.reactive = {1920, 1080};
	Check(DecideInPlace(in) == InPlace::Ok, "a colour-sized history mask region holds it");
	in = Gta(1280, 720, 720, 1080);
	in.reactive = {1, 1};
	Check(DecideInPlace(in) == InPlace::ExceedsLayout, "720 layout -> 1080");
	in = Gta(1920, 1080, 1080, 720);
	in.reactive = {1280, 720};
	in.color = in.depth = in.motion = {1920, 1080};
	in.new_w = 1920, in.new_h = 1080, in.cur_w = 1280, in.cur_h = 720;
	Check(DecideInPlace(in) == InPlace::ExceedsLayout, "a mask region too small for the size");
	in = Gta(1920, 1080, 1080, 720);
	in.output = {2560, 1440};
	Check(DecideInPlace(in) == InPlace::OutputChanged, "only at the 4K output the live presets are defined for");
	Check(std::string_view(InPlaceName(InPlace::ExceedsLayout)) == "exceeds_layout", "names");
	Check(PackSize(1280, 720) == ((1280u << 16u) | 720u), "packed size");
}

// ---- evidence -------------------------------------------------------------------------------------------------------
void TestJitterRange() {
	struct Case {
		double      scale;
		const char* verdict;
	};
	for (const Case c: {Case {1.0, "ok"}, Case {1.3333, "too_large"}, Case {0.6667, "too_small"}, Case {0.0, "zero"}}) {
		JitterRange r;
		bool ready = false;
		for (int k = 0; k < 256; k++) {
			ready = r.Add(static_cast<float>(Phase(k, 0) * c.scale), static_cast<float>(Phase(k, 1) * c.scale));
			if (k < 255) Check(!ready, "a verdict only after 256 samples");
		}
		Check(ready, "verdict ready at 256");
		Check(std::string_view(r.Verdict()) == c.verdict, c.verdict);
		Check(!r.Add(0.1f, 0.1f), "the verdict is announced once per generation");
	}
	JitterRange r;
	Check(std::string_view(r.Verdict()) == "none", "no samples");
	r.Add(NAN, 0.1f);
	Check(r.Bad() == 1 && r.Count() == 0, "a non-finite sample is counted apart");
}

void TestRoutes() {
	RouteCounts c;
	for (int i = 0; i < 10; i++) c.Add(Route::Armed);
	for (int i = 0; i < 8; i++) c.Add(Route::Hlx);
	for (int i = 0; i < 5; i++) c.Add(Route::WaitSize);
	c.Add(Route::LiveTransition);
	Check(c.Invocations() == 16, "TAA invocations: armed + waits + transition");
	Check(c.Lost() == 2, "armed frames whose composite did not draw HLX");
	Check(std::fabs(c.HlxShare() - 0.5) < 1e-9, "HLX share of the invocations");
	RouteCounts e;
	e.Add(Route::Hlx);
	Check(e.Lost() == 0 && e.HlxShare() == 0.0, "a composite counted in the next window never underflows");
	Check(std::string_view(RouteName(Route::WaitHelper)) == "wait_helper", "route names");
}

} // namespace

int main() {
	TestReuse();
	TestJitterPrediction();
	TestJitterAcrossResize();
	TestJitterClear();
	TestInPlace();
	TestJitterRange();
	TestRoutes();
	std::printf("NativeGpuLiveResizeGuardTests: %d checks passed\n", g_checks);
	return 0;
}
