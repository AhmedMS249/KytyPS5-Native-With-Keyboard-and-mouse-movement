#include "graphics/native_gpu/upscaler/pssrGo.h"
#include <cassert>

int main() {
	NativeUpscaler::PssrGo go;
	int sends = 0;
	auto send = [&](int fd) { assert(fd == 5); ++sends; return true; };
	for (int failure = 0; failure < 5; ++failure) {
		go.Arm(65, 5);
		if (failure == 0) go.Clear();
		assert(!go.Complete(failure == 1 ? 1 : 65, failure != 2, failure == 3 ? 6 : 5, failure != 4, send));
		assert(!go.Complete(65, true, 5, true, send));
	}
	go.Arm(65, 5);
	assert(!go.Complete(65, true, 5, true, [](int) { return false; }));
	assert(!go.Complete(65, true, 5, true, send));
	go.Arm(65, 5);
	assert(go.Complete(65, true, 5, true, send));
	assert(!go.Complete(65, true, 5, true, send));
	assert(sends == 1);
}
