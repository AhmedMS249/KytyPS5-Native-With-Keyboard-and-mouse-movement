#include "graphics/native_gpu/upscaler/pssrLive.h"
#include "loader/gtaPssr.h"
#include <cstdio>
#include <cstdlib>

using namespace NativeUpscaler::PssrLive;
namespace {
int checks = 0;
void Check(bool ok, const char* message) {
	++checks;
	if (!ok) {
		std::fprintf(stderr, "FAILED %s\n", message);
		std::exit(1);
	}
}
void Prove(Transaction& t, Input& i, Choice c) {
	for (int k = 0; k < 3; ++k) t.Observe(++i.last_id, c, true);
}
}

int main() {
	using namespace Loader::GtaPssr;
	auto load = ScaleLoad();
	uint64_t address = 0;
	std::memcpy(&address, load.data() + 2, 8);
	Check(address == uintptr_t(&scale_bits) && kSize + load.size() + load.back() == 0x62e6c07, "mode 5 load and original arithmetic");
	Renderer r {0, 0x30, 5, 2560, 1440, 3840, 2160, 3840, 2160, 0x2d80};
	Check(!r.Ready() && r.Ready(true), "quality only in live session");
	r.pages++;
	Check(!r.Ready(true), "no larger pool");
	Check(!SupportedSize(2944, 1656) && !SupportedSize(1920, 1296), "unsupported title dimensions");
	Transaction t;
	const Choice boot {}, fg {1080, true, true}, fsr {1080, false, false}, balanced {1296, true, false};
	Input i {1, 1080, true, true, false, false, false, true, false, false, 0, true, 0, 0};
	Check(!t.Request(fg), "no request before boot proof");
	Prove(t, i, boot);
	Check(t.Step(i) == Action::Commit && !t.Request({1656, true, false}), "boot and reject high preset");
	Check(t.Request(fg) && !t.Request(fsr) && t.Step(i) == Action::StartFg, "serialize FG");
	i.fg_on = true;
	i.fg_idle = false;
	Prove(t, i, fg);
	Check(t.Step(i) == Action::Frame && t.committed == boot, "no commit until matched presents");
	i.pairs = 3;
	Check(t.Step(i) == Action::Commit && t.committed == fg, "confirmed FG");
	Check(t.Request(boot) && t.Step(i) == Action::StopFg, "stop FG");
	i.fg_on = false;
	Check(t.Step(i) == Action::Frame && t.phase == Phase::DrainFg, "hold until GPU idle");
	i.fg_idle = true;
	t.Step(i);
	Prove(t, i, boot);
	Check(t.Step(i) == Action::Commit && t.Request(fsr), "off then request FSR");
	Check(t.Step(i) == Action::Retire && t.Step(i) == Action::Spatial, "no overlapping helpers");
	i.stopped = true;
	Check(t.Step(i) == Action::Start, "start only after teardown");
	i.start_failed = true;
	Check(t.Step(i) == Action::Rollback && t.target == boot, "start failure rolls back");
	Check(t.Step(i) == Action::Retire && t.Step(i) == Action::Start, "rollback through drain");
	i.start_failed = i.stopped = false;
	t.Step(i);
	Prove(t, i, boot);
	Check(t.Step(i) == Action::Commit && t.rollback && t.committed == boot, "reconfirm old network");
	Check(t.Request(balanced) && t.Step(i) == Action::Retire, "begin title resize");
	i.stopped = true;
	Check(t.Step(i) == Action::Resize, "title reset");
	i.resize_reply = 1;
	Check(t.Step(i) == Action::Spatial, "engine ack alone insufficient");
	i.height = balanced.height;
	Check(t.Step(i) == Action::Start, "new packet");
	i.stopped = false;
	t.Step(i);
	Prove(t, i, boot);
	Check(t.Step(i) == Action::Frame && t.committed == boot, "reject old output");
	t.Observe(++i.last_id, balanced, false);
	t.Observe(i.last_id, balanced, true);
	Check(!t.verified, "duplicate cannot repair failed proof");
	Prove(t, i, balanced);
	Check(t.Step(i) == Action::Commit, "commit only verified dimensions");
	// BC-250 FG memory/GTT start and keep guards.
	Check(FgStartSafe(1600, 11400, 14336, 0.2, 284), "BC-250 healthy headroom allows FG start");
	Check(!FgStartSafe(899, 11400, 14336, 0.2, 284), "low MemAvailable blocks FG start");
	Check(!FgStartSafe(1600, 13050, 14336, 0.2, 284), "high GTT near ceiling blocks FG start");
	Check(!FgStartSafe(1600, 11400, 14336, 5.5, 284), "high PSI blocks FG start");
	Check(!FgStartSafe(-1, 11400, 14336, 0.0, 284) && !FgStartSafe(1600, -1, 14336, 0.0, 284), "missing telemetry blocks FG start");
	Check(FgKeepSafe(600, 13400, 14336), "steady FG safe inside hysteresis band");
	Check(!FgKeepSafe(500, 13400, 14336), "low MemAvailable pauses steady FG");
	Check(!FgKeepSafe(1200, 13600, 14336), "GTT above keep ceiling pauses steady FG");
	// 1296 -> 1440 reset takes >10s on BC-250; verify extended 25s resize deadline holds without timing out.
	const Choice quality {1440, true, false};
	Check(t.Request(quality) && t.Step(i) == Action::Retire, "begin 1440 resize");
	i.stopped = true;
	Check(t.Step(i) == Action::Resize, "enter resize");
	i.now += 15.0;
	i.resize_reply = 0;
	Check(t.Step(i) == Action::Spatial && t.phase == Phase::Resize, "15s reset still within 25s deadline");
	i.resize_reply = 1;
	i.height = quality.height;
	Check(t.Step(i) == Action::Start, "1440 resize completes after 15s");
	i.stopped = false;
	t.Step(i);
	Prove(t, i, quality);
	Check(t.Step(i) == Action::Commit && t.committed == quality, "commit 1440");
	// Memory guard refusal during StartFg triggers immediate rollback instead of waiting for deadline.
	const Choice quality_fg {1440, true, true};
	Check(t.Request(quality_fg) && t.Step(i) == Action::StartFg, "request FG on 1440");
	i.fg_mem_blocked = true;
	Check(t.Step(i) == Action::Rollback && t.target == quality, "memory-blocked FG rolls back immediately");
	i.fg_mem_blocked = false;
	t.Step(i);
	Prove(t, i, quality);
	Check(t.Step(i) == Action::Commit && t.rollback && t.committed == quality, "restored after FG memory refusal");
	t.Request(boot);
	t.Step(i);
	i.quarantine = true;
	Check(t.Step(i) == Action::Failed && !t.Request(fg), "lost GPU retirement never triggers eviction");
	std::printf("NativePssrLiveTests: %d checks passed\n", checks);
}
