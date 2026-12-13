// VRR vblank timing (graphics/presentation/vrr.h) and opt-in display vblank lead (displayVblank.h).
#include "graphics/presentation/displayVblank.h"
#include "graphics/presentation/vrr.h"
#include "graphics/presentation/window/frameGenHistory.h"
#include "graphics/native_gpu/upscaler/frameGenGuard.h"
#include "graphics/host_gpu/renderer/image/imageInfo.h"

#if defined(__linux__)
#include "graphics/native_gpu/upscaler/hlxDescriptors.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <vector>

namespace {

namespace Vrr = Libs::VideoOut::Vrr;
using Libs::VideoOut::ParseFlipRateOverride;

constexpr double INF = std::numeric_limits<double>::infinity();

void Check(bool value, const char* message) {
	if (!value) {
		std::fprintf(stderr, "VideoOutVrrTests: failed: %s\n", message);
		std::abort();
	}
}

bool Near(double a, double b) {
	return std::fabs(a - b) < 1e-9;
}

void TestFlipDue() {
	Check(ParseFlipRateOverride("0") == 0 && ParseFlipRateOverride("1") == 1 && ParseFlipRateOverride("2") == 2,
	      "explicit flip divider 0, 1, or 2");
	for (const char* value : {static_cast<const char*>(nullptr), "", "auto", "-1", "3", " 1", "1 ", "01"}) {
		Check(ParseFlipRateOverride(value) == -1, "unset or malformed override preserves the guest rate");
	}
	const auto t = Vrr::MakeTiming(60, 0);
	// Rate 0: one period after the last flip; rate 1 (a title capped at 30): two.
	Check(Near(Vrr::FlipDue(1.0, 0, t), 1.0 + 1.0 / 60.0), "rate 0 waits one period");
	Check(Near(Vrr::FlipDue(1.0, 1, t), 1.0 + 2.0 / 60.0), "rate 1 waits two periods");
	Check(Near(Vrr::FlipDue(1.0, 2, t), 1.0 + 3.0 / 60.0), "rate 2 waits three periods");
	// The display's highest refresh bounds it too: a 120 Hz output on a 60 Hz display flips at 60.
	const auto fast = Vrr::MakeTiming(120, 60);
	Check(Near(Vrr::FlipDue(0.0, 0, fast), 1.0 / 60.0), "display refresh bounds the flip");
	Check(Near(Vrr::FlipDue(0.0, 1, fast), 2.0 / 120.0), "flip rate on a faster output");
}

void TestNextVblank() {
	const auto t = Vrr::MakeTiming(60, 60);
	Check(!Vrr::SpareRealSlot(true, false, 0.020, t), "leave retries to the guest");
	Check(!Vrr::SpareRealSlot(false, true, 0.020, t), "no second present at a busy tick");
	Check(!Vrr::SpareRealSlot(false, false, 0.010, Vrr::MakeTiming(120, 60)), "respect display period");
	Check(Vrr::SpareRealSlot(false, false, Vrr::NextVblank(0, INF, false, t), t), "idle tick can show the pending real");
	Check(Vrr::SpareRealSlot(false, false, Vrr::NextVblank(0, INF, true, t), t), "use a pending flip's idle timeout");
	// Nothing to show: one period, as at a fixed rate; a pending flip holds it to the lowest refresh.
	Check(Near(Vrr::NextVblank(0.0, INF, false, t), 1.0 / 60.0), "idle vblank after one period");
	Check(Near(Vrr::NextVblank(0.0, INF, true, t), 1.0 / Vrr::MIN_REFRESH_HZ), "pending flip holds to 48 Hz");
	// A ready flip due 12 ms after the last vblank comes then, not at 16.7 ms.
	Check(Near(Vrr::NextVblank(0.0, 0.012, true, t), 0.012), "flip shown when due");
	// Never two vblanks closer than the minimum gap.
	Check(Near(Vrr::NextVblank(0.0, 0.0, true, t), Vrr::MIN_VBLANK_GAP), "minimum gap between vblanks");
	// A flip due later than the idle vblank waits for the vblank after.
	Check(Near(Vrr::NextVblank(0.0, 0.030, false, t), 1.0 / 60.0), "late due flip after an idle vblank");
}

// Model fixed 2x on a 60 Hz VRR output with a queued guest flip, zero present
// cost and no overlays. Only the time of draining the previous real may move.
void TestEarlyReal() {
	const auto t = Vrr::MakeTiming(60, 60);
	for (const double ready: {1.0 / 60, 1.0 / 30, 0.036}) {
		const double due = std::max(ready, Vrr::FlipDue(0, ready > t.period ? 1 : 0, t));
		const double tick = Vrr::NextVblank(0, due, true, t);
		const bool early = Vrr::SpareRealSlot(tick >= due, false, tick, t);
		const double real = early ? tick : due;
		const double guest = early ? Vrr::NextVblank(tick, due, true, t) : tick;
		Check(Near(guest, due), "spare real leaves the guest flip on schedule in the model");
		Check(Near(real, std::min(due, t.max_hold)), "real drains on idle timeout or next flip");
		Check(early == (ready > t.period), "no spare slot at full cadence");
	}
}

// A title that flips every `frame` seconds (its frame is done `frame` after the previous one was shown,
// or after it was done when that is later), at flip rate `rate`. Returns the times its flips are shown.
std::vector<double> Simulate(double frame, int rate, const Vrr::Timing& t, double seconds, size_t* vblanks) {
	std::vector<double> shown;
	double              last_vblank = 0;
	double              last_flip   = -1.0;
	double              done        = frame;
	*vblanks                        = 0;
	while (last_vblank < seconds) {
		const double due  = std::max(done, Vrr::FlipDue(last_flip, rate, t));
		const double next = Vrr::NextVblank(last_vblank, due, true, t);
		last_vblank       = next;
		(*vblanks)++;
		if (next + 1e-12 >= due) {
			shown.push_back(next);
			last_flip = next;
			done      = std::max(done, next) + frame;
		}
	}
	return shown;
}

#if defined(__linux__)
void TestHelixDescriptors() {
	// Send real SCM_RIGHTS replies. A malformed layout can still transfer
	// kernel references to the receiver, including during truncation.
	int sockets[2];
	Check(socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sockets) == 0, "Helix socket pair");
	for (int count: {6, 3, 7}) {
		int sent[7];
		std::fill_n(sent, count, sockets[0]);
		alignas(cmsghdr) char control[CMSG_SPACE(sizeof(sent))] {};
		char byte = 0;
		iovec payload {&byte, 1};
		msghdr message {};
		message.msg_iov = &payload;
		message.msg_iovlen = 1;
		message.msg_control = control;
		message.msg_controllen = CMSG_SPACE(count * sizeof(int));
		auto* c = CMSG_FIRSTHDR(&message);
		c->cmsg_level = SOL_SOCKET;
		c->cmsg_type = SCM_RIGHTS;
		c->cmsg_len = CMSG_LEN(count * sizeof(int));
		std::memcpy(CMSG_DATA(c), sent, count * sizeof(int));
		Check(sendmsg(sockets[0], &message, 0) == 1, "send Helix test descriptors");
		int received[6] {-1, -1, -1, -1, -1, -1};
		message.msg_controllen = CMSG_SPACE(sizeof(received));
		Check(recvmsg(sockets[1], &message, MSG_CMSG_CLOEXEC) == 1, "receive Helix test descriptors");
		Check(NativeUpscaler::TakeHlxDescriptors(message, received) == (count == 6), "exactly six Helix images");
		int closed = 0;
		for (int fd: received) {
			if (fd < 0) continue;
			Check(close(fd) == 0, "received handle owned even for invalid layout");
			++closed;
		}
		Check(closed == std::min(count, 6), "all received handles accounted for");
	}
	close(sockets[0]);
	close(sockets[1]);
}
#endif

void TestTemporalHistory() {
	namespace Guard = NativeUpscaler::FrameGenGuard;
	for (auto [h, packed]: {std::pair{720u, 720u}, {1080u, 1080u}, {1296u, 648u}, {1440u, 720u}}) {
		const auto factor = Guard::GuideFactor(h, 1080);
		Check(Guard::PackedExtent(h, factor) == packed && Guard::PackedExtent(h * 16 / 9, factor) == packed * 16 / 9,
		      "live guide capacity matches the packed preset");
	}
	Check(Guard::CanShareGuides(1, false, 1920,1080, 1920,1080, 1920,1080,22, 1920,1080,29), "1:1 HLX and FG guides");
	Check(Guard::CanShareGuides(1, false, 1280,720, 1280,720, 1920,1080,22, 1920,1080,29), "subrect in larger allocation");
	Check(!Guard::CanShareGuides(2, false, 2560,1440, 2560,1440, 2560,1440,22, 2560,1440,29), "reduced guides need nearest depth");
	Check(!Guard::CanShareGuides(1, true, 1920,1080, 1920,1080, 1920,1080,22, 1920,1080,29), "linear depth requires conversion");
	Check(!Guard::CanShareGuides(1, false, 1280,720, 1920,1080, 1920,1080,22, 1920,1080,29), "partial input cannot cover HLX");
	Check(!Guard::CanShareGuides(1, false, 1920,1080, 1920,1080, 1920,1080,22, 1280,720,29), "motion capacity too small");
	Check(!Guard::CanShareGuides(1, false, 1920,1080, 1920,1080, 1920,1080,22, 1920,1080,71), "unsupported motion output");
	namespace H = Libs::Graphics::FrameGen::History;
	NativeUpscaler::FgFrame a {}, b {};
	a.seq=5; a.frame_ms=33.3f; a.fov_y=0.8f;
	a.buffer_generation=1;
	a.depth.width=960; a.depth.height=540;
	a.render_w=1920; a.render_h=1080; a.output_w=3840; a.output_h=2160;
	a.hudless_ok=true; b=a; b.seq++;
	Check(H::Continuous(a,b), "consecutive valid guides");
	b.reset=true; Check(!H::Continuous(a,b), "scene reset breaks history");
	b=a; b.seq+=2; Check(!H::Continuous(a,b), "missed boundary breaks history");
	b=a; b.seq++; b.buffer_generation++; Check(!H::Continuous(a,b), "replacement guide allocation breaks history");
	b=a; b.seq++; b.render_w=1664; Check(!H::Continuous(a,b), "render size change breaks history");
	b=a; b.seq++; b.hudless_ok=false; Check(!H::Continuous(a,b), "HUD source change breaks history");
	b=a; b.seq++; b.frame_ms=std::numeric_limits<float>::quiet_NaN();
	Check(!H::Valid(b) && !H::Continuous(a,b), "nonfinite timing rejected");
	b=a; b.seq++; b.mv_scale[0]=std::numeric_limits<float>::infinity();
	Check(!H::Valid(b), "nonfinite motion metadata rejected");
}

void TestNativeVideoOutUpload() {
	using namespace Libs::Graphics;
	using F = vk::Format;
	ImageInfo info {};
	info.data = {0x10000, 0x2000000};
	info.extent = {3840, 2160, 1};
	info.resources = {1, 1};
	info.tile_mode = Prospero::TileMode::kRenderTarget;
	info.guest_format = Prospero::BufferFormat::k8_8_8_8Srgb;
	info.pixel_format = F::eR8G8B8A8Srgb;
	info.bytes_per_block = 4;
	Check(CanUploadNativeVideoOut(info, F::eR8G8B8A8Unorm), "direct snapshot preserves the encoded sRGB bytes");
	Check(!CanUploadNativeVideoOut(info, F::eB8G8R8A8Unorm), "direct snapshot cannot reorder 8-bit channels");
	info.metadata.compression = VideoOutCompression::Dcc256_256_0;
	Check(!CanUploadNativeVideoOut(info, F::eR8G8B8A8Unorm), "direct snapshot requires an uncompressed source");
	info.metadata.compression = VideoOutCompression::Uncompressed;
	info.resources.layers = 2;
	Check(!CanUploadNativeVideoOut(info, F::eR8G8B8A8Unorm), "direct snapshot requires one layer");
	info.resources.layers = 1;
	info.guest_format = Prospero::BufferFormat::k10_10_10_2UNorm;
	info.pixel_format = F::eA2R10G10B10UnormPack32;
	Check(CanUploadNativeVideoOut(info, info.pixel_format), "direct snapshot accepts identical packed formats");
	Check(!CanUploadNativeVideoOut(info, F::eA2B10G10R10UnormPack32), "packed channel conversion still needs a blit");
}

void TestTitles() {
	const auto t       = Vrr::MakeTiming(60, 60);
	size_t     vblanks = 0;
	// A title that takes 28 ms a frame: every frame 28 ms apart, where a fixed 60 Hz vblank shows
	// them 33.3 ms apart.
	auto shown = Simulate(0.028, 0, t, 10.0, &vblanks);
	for (size_t i = 1; i < shown.size(); i++) {
		Check(Near(shown[i] - shown[i - 1], 0.028), "28 ms frames shown 28 ms apart");
	}
	// Capped at 30 by its flip rate, a title faster than that still flips at 30.
	shown = Simulate(0.010, 1, t, 10.0, &vblanks);
	for (size_t i = 1; i < shown.size(); i++) {
		Check(Near(shown[i] - shown[i - 1], 2.0 / 60.0), "rate 1 stays at 30 Hz");
	}
	Check(vblanks <= static_cast<size_t>(10.0 * 60.0) + 2, "a 30 Hz title sees at most 60 vblanks a second");
	// At rate 0 a title faster than the output stays at the output's rate.
	shown = Simulate(0.005, 0, t, 10.0, &vblanks);
	for (size_t i = 1; i < shown.size(); i++) {
		Check(Near(shown[i] - shown[i - 1], 1.0 / 60.0), "rate 0 stays at 60 Hz");
	}
	// A late 36 ms frame of a title capped at 30 is shown at 36 ms, not at the 50 ms vblank.
	shown = Simulate(0.036, 1, t, 10.0, &vblanks);
	for (size_t i = 1; i < shown.size(); i++) {
		Check(Near(shown[i] - shown[i - 1], 0.036), "36 ms frames shown 36 ms apart");
	}
}

// The fixed-rate timer's opt-in lead to the display's vblank (graphics/presentation/displayVblank.h).
void TestDisplayVblank() {
	namespace Dv = Libs::VideoOut::DisplayVblank;

	// Opt-in policy: unset, empty, zero, negative, or invalid values stay disabled (0.0).
	Check(Dv::ParseLeadMs(nullptr) == 0.0, "unset KYTY_VBLANK_LEAD_MS defaults to disabled (0.0)");
	Check(Dv::ParseLeadMs("") == 0.0, "empty KYTY_VBLANK_LEAD_MS defaults to disabled (0.0)");
	Check(Dv::ParseLeadMs("0") == 0.0, "zero KYTY_VBLANK_LEAD_MS stays disabled");
	Check(Dv::ParseLeadMs("-2.5") == 0.0, "negative KYTY_VBLANK_LEAD_MS clamps to disabled");
	Check(Dv::ParseLeadMs("invalid") == 0.0, "invalid KYTY_VBLANK_LEAD_MS clamps to disabled");
	Check(Near(Dv::ParseLeadMs("6"), 0.006), "explicit positive KYTY_VBLANK_LEAD_MS enables lead in seconds");
	Check(Near(Dv::ParseLeadMs("1.5"), 0.0015), "fractional positive KYTY_VBLANK_LEAD_MS parses cleanly");

	const double p60 = 1.0 / 60.0;
	Check(Near(Dv::Grid(p60, p60), p60), "a 60 Hz output follows a 60 Hz display");
	Check(Near(Dv::Grid(p60, 1.0 / 59.94), 1.0 / 59.94), "and one a little slower");
	Check(Near(Dv::Grid(p60, 1.0 / 120.0), 1.0 / 120.0), "a 60 Hz output on a 120 Hz display ticks at every second vblank");
	Check(Near(Dv::Grid(1.0 / 120.0, p60), p60 / 2.0), "a 120 Hz output on a 60 Hz display ticks twice a refresh");
	Check(Dv::Grid(p60, 1.0 / 50.0) == 0 && Dv::Grid(p60, 1.0 / 144.0) == 0, "an output the display's rate does not divide is left alone");
	Check(Dv::Grid(p60, 0) == 0, "no display period, no grid");

	// A timer with its own phase reaches the lead and stays there, a step of at most half a millisecond at a time.
	const Dv::Reading display {100.0, 1.0 / 59.95};
	const double      lead  = 0.006;
	double            tick  = 100.0 + 0.0129; // 4 ms short of the lead
	double            worst = 0;
	for (int i = 0; i < 120; i++) {
		const double step = Dv::Correction(tick, p60, display, lead, 0.0005);
		worst             = std::max(worst, std::fabs(step));
		tick += p60 + step;
	}
	const double phase = std::remainder(tick - (display.vblank - lead), display.period);
	Check(worst <= 0.0005 + 1e-12, "the vblanks never jump");
	Check(std::fabs(phase) < 50e-6, "the ticks keep the lead, following the display's rate");
	Check(Dv::Correction(tick, p60, Dv::Reading {100.0, 1.0 / 50.0}, lead, 0.0005) == 0, "no correction without a grid");

	// VRR / FrameGen coexistence: dynamic FSR 3 FG pauses VRR pacing so fixed-rate ticks run.
	Check(Vrr::ShouldPaceVrr(true, false, false), "VRR active when enabled, unpegged, and FG inactive");
	Check(!Vrr::ShouldPaceVrr(true, true, false), "VRR paused when title pegs fixed rate");
	Check(!Vrr::ShouldPaceVrr(true, false, true), "VRR paused when dynamic FSR 3 FG is active");
	Check(!Vrr::ShouldPaceVrr(false, false, false), "VRR stays off when disabled");
}

} // namespace

int main() {
	TestFlipDue();
	TestNextVblank();
	TestEarlyReal();
	TestTitles();
#if defined(__linux__)
	TestHelixDescriptors();
#endif
	TestTemporalHistory();
	TestNativeVideoOutUpload();
	TestDisplayVblank();
	std::printf("VideoOutVrrTests: ok\n");
	return 0;
}
