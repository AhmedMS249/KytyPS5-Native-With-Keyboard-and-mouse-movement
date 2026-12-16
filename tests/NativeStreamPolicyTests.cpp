#include "graphics/native_gpu/nativeStreamFlush.h"
#include <cassert>
using namespace Libs::Graphics::NativeGpu;

int main() {
	for (unsigned i = 0; i < 64; ++i)
		assert(CanRehead(i & 1, i & 2, i & 4, i & 8, i & 16, i & 32) == (i == 3));
}
