// Feed a synthetic helper boundary to the real Linux translator. No socket, KFD
// or guest memory is needed. Check both outcomes of the Done flag.
#include "graphics/native_gpu/nativePm4.h"
#include "graphics/native_gpu/nativePassCapture.h"
#include "graphics/native_gpu/nativeUpscaler.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

using namespace Libs::Graphics::NativeGpu;
namespace {
constexpr uint64_t kFlag = 0x4010010000ull;
constexpr uint64_t kReplacement = 0x4020012800ull;
bool admit, early;
void Check(bool ok, const char* why) {
	if (!ok) {
		std::fprintf(stderr, "HLX packets failed: %s\n", why);
		std::abort();
	}
}
struct Oracle: LabelOracle {
	bool GpuWritable(uint64_t) override { return true; }
	Plan PlanWait(const WaitCond&) override { return Plan::Split; }
};
} // namespace

namespace NativePassCapture {
bool Active() { return false; }
bool AllDraws() { return false; }
void Submit(const Pass&) {}
}
namespace Libs::Graphics::NativeGpu {
bool CmdTrapOn() { return false; }
void CmdTrapNote(uint64_t, uint64_t) {}
}
namespace NativeUpscaler {
bool TaaWanted() { return true; }
bool CompositeDrawCount(uint32_t n) { return n == 3; }
bool CompositeShaderMatch(uint64_t) { return true; }
uint32_t CompositeUserData() { return 2; }
bool TakeComposite(uint64_t, uint64_t, const uint32_t*, uint32_t, Boundary* job, uint64_t* replacement) {
	if (!admit) return false;
	job->id = job->gate_ref = 17;
	job->gate = 0x100000;
	job->success_flag = kFlag;
	job->use = 0x123456789ull;
	AppendOnSuccess(job->after, kFlag, {0xc0031502u, 1, 1, 1, 0x45});
	*replacement = kReplacement;
	return true;
}
bool Enabled() { return false; }
bool DepthTargetWanted() { return false; }
void NoteDepthTarget(uint64_t, uint32_t, uint32_t, uint32_t) {}
bool FgWatchDisplay() { return false; }
bool FgNoteDisplayWrite(uint64_t) { return false; }
bool FgHudlessWanted() { return false; }
bool FgHudlessShaderMatch(uint64_t) { return false; }
bool FgHudlessDraw(uint64_t, const uint32_t*, uint32_t, std::vector<uint32_t>&, uint64_t&) { return false; }
bool FgHudlessReplayDraw(uint64_t, const uint32_t*, uint32_t, std::vector<uint32_t>&) { return false; }
bool FgHudlessReplayCopy(uint64_t, uint32_t, uint32_t, uint32_t, std::vector<uint32_t>&) { return false; }
bool FgPssrHudlessCopy(uint64_t, uint32_t, uint32_t, std::vector<uint32_t>&, uint64_t&) { return false; }
bool PssrStageBlitCapture(uint64_t, uint64_t, uint32_t, uint32_t, std::vector<uint32_t>&, uint64_t&) { return false; }
bool PssrSceneBlit(uint64_t) { return false; }
void PssrEdgeAA(uint64_t, uint64_t, uint32_t, uint32_t, std::vector<uint32_t>&) {}
bool PssrPacket(uint64_t, const uint32_t*, uint32_t, bool, bool, bool, Boundary*) { return false; }
uint64_t ObservePssrPass(uint64_t, uint64_t, uint32_t) { return 0; }
uint64_t StallStampAddr(uint64_t, unsigned) { return 0; }
bool SkipFsr3Dispatch(uint64_t) { return false; }
bool TaaDispatchInterested(uint64_t, bool) { return false; }
void TaaCapture(uint64_t, uint64_t, const uint32_t*, uint32_t, bool) {}
void TaaNoteIndirect(uint64_t, bool) {}
bool TaaBoundaryBeforeDispatch() { return false; }
bool TaaRasterShaderMatch(uint64_t) { return false; }
bool TaaRasterConsumerMatch(uint64_t) { return false; }
void TaaRasterCapture(uint64_t, const uint32_t*, uint32_t, uint64_t) {}
bool TakeRasterBoundary(uint64_t, uint64_t, const uint32_t*, uint32_t, uint64_t, uint64_t, uint32_t, uint32_t, Boundary*) { return false; }
bool TakeBoundary(uint64_t, uint64_t, bool, Boundary* job) {
	job->use = 0x23456789aull;
	job->before = {0xc0031502u, 21, 1, 1, 0x45};
	if (!early) {
		job->id = job->gate_ref = 18;
		job->gate = 0x100000;
		job->after = {0xc0031502u, 22, 1, 1, 0x45};
		job->inspect = {0xc0031502u, 23, 1, 1, 0x45};
	}
	return true;
}
} // namespace NativeUpscaler

static void CheckDispatch(bool fast, bool compute, bool guides) {
	early = guides;
	Oracle oracle;
	Pm4Translator t;
	t.SetTranslateFast(fast);
	t.SetComputeRing(compute);
	t.SetNativeLabels(&oracle, 0x400000fff410ull);
	t.SetFenceAddress(0x2000001000ull);
	const uint32_t dcb[] = {0xc0031502u, 8, 8, 1, 0x45};
	const auto r = t.Translate(dcb);
	Check(r.ok && ValidateNativeIb(r.ib, false, nullptr, compute ? NativeIbKind::Compute : NativeIbKind::Gfx), "valid dispatch IB");
	unsigned boundary = 0, last = 0;
	for (const auto& segment: r.segments) for (const auto& point: segment.points) {
		if (point.kind == TrackerPoint::Kind::UpscalerBoundary) boundary = point.dw;
		if (point.kind == TrackerPoint::Kind::HlxUse) {
			Check(!last && point.addr == 0x23456789aull, "full-width dispatch token once");
			last = point.dw;
		}
	}
	size_t pack = 0, unpack = 0, inspect = 0, barrier = 0;
	for (size_t i = 0; i < r.ib.size();) {
		const auto op = (r.ib[i] >> 8) & 255;
		const size_t n = r.ib[i] == 0xffff1000 ? 1 : 2 + ((r.ib[i] >> 16) & 0x3fff);
		Check(i + n <= r.ib.size(), "dispatch packet bounds");
		if (op == 0x15 && n == 5) {
			switch (r.ib[i+1]) {
				case 21: pack = i; break;
				case 22: unpack = i; break;
				case 23: inspect = i; break;
			}
		}
		if (op == 0x3c && n == 7 && i < last && (r.ib[i+2] | (uint64_t(r.ib[i+3]) << 32)) == 0x2000001000ull) {
			Check(i >= 8 && ((r.ib[i-8] >> 8) & 255) == 0x49 && r.ib[i-3] == r.ib[i+4], "wait matches release");
			barrier = i;
		}
		i += n;
	}
	if (guides) {
		Check(pack && !boundary && !unpack && !inspect && pack < barrier && barrier < last, "early EOP without a helper gate");
	} else {
		Check(pack && pack < boundary && boundary < unpack && unpack < inspect && inspect < barrier && barrier < last,
		      "final EOP follows gated unpack, inspection and visibility barrier");
	}
}

int main() {
	for (bool fast: {false, true}) for (bool compute: {false, true}) for (bool guides: {false, true})
		CheckDispatch(fast, compute, guides);
	for (bool fast: {false, true}) for (bool accepted: {false, true}) {
		admit = accepted;
		Oracle oracle;
		Pm4Translator t;
		t.SetTranslateFast(fast);
		t.SetNativeLabels(&oracle, 0x400000fff410ull);
		t.SetFenceAddress(0x2000001000ull);
		const uint32_t dcb[] = {0xc0027600, 0xe, 0x123400, 0x11, 0xc0012d00, 3, 2};
		const auto result = t.Translate(dcb);
		Check(result.ok && ValidateNativeIb(result.ib, false, nullptr, NativeIbKind::Gfx), "valid translation");
		uint32_t boundary = 0, last = 0;
		for (const auto& segment: result.segments) for (const auto& point: segment.points) {
			if (point.kind == TrackerPoint::Kind::UpscalerBoundary) boundary = point.dw;
			if (point.kind == TrackerPoint::Kind::HlxUse) {
				Check(!last && point.addr == 0x123456789ull, "one full-width token");
				last = point.dw;
			}
		}
		const auto& ib = result.ib;
		for (bool done: {false, true}) {
			unsigned draws = 0, hud = 0;
			uint32_t ud[2] {};
			for (size_t i = 0; i < ib.size();) {
				const auto op = (ib[i] >> 8) & 255;
				const size_t n = ib[i] == 0xffff1000 ? 1 : 2 + ((ib[i] >> 16) & 0x3fff);
				Check(i + n <= ib.size(), "packet bounds");
				if (op == 0x22 && n == 5 && (ib[i+1] | (uint64_t(ib[i+2]) << 32)) == kFlag && !done) {
					i += n + ib[i+4];
					continue;
				}
				if (op == 0x76 && !(ib[i] & 2)) for (size_t j = 2; j < n; ++j) {
					const auto reg = ib[i+1] + j - 2;
					if (reg == 14 || reg == 15) ud[reg - 14] = ib[i+j];
				}
				if (op == 0x15) ++hud;
				if (op == 0x2d) {
					++draws;
					Check((ud[0] | (uint64_t(ud[1]) << 32)) == (accepted && done ? kReplacement : 0x1100123400ull), "draw input");
					Check(accepted ? boundary && boundary < i && last > i + n : !boundary && !last, "pack < draw < final EOP");
				}
				i += n;
			}
			Check(draws == 1 && hud == unsigned(accepted && done), "one title draw, successful HUD only");
			Check(ud[0] == 0x123400 && ud[1] == 0x11, "title registers restored");
		}
	}
	std::puts("NativeGpuHlxPacketTests: passed");
}
