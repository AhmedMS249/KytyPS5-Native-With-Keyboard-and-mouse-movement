#include "graphics/native_gpu/nativeStreamFlush.h"
#include <cassert>
using namespace Libs::Graphics::NativeGpu;

int main() {
	assert(StreamIbConsumed(23, 23, 5, 6, 7));
	assert(!StreamIbConsumed(23, 24, 5, 6, 7));
	assert(!StreamIbConsumed(0, 0, 5, 6, 7));
	assert(!StreamIbConsumed(23, 23, 0, 6, 7));
	assert(!StreamIbConsumed(23, 23, 5, 5, 7));
	assert(!StreamIbConsumed(23, 23, 5, 7, 7));
	assert(!StreamIbConsumed(23, 23, UINT32_MAX, 1, 2));
	for (unsigned i = 0; i < 64; ++i)
		assert(CanRehead(i & 1, i & 2, i & 4, i & 8, i & 16, i & 32) == (i == 3));
}
