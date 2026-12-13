#pragma once

#include "graphics/shader/shaderBindings.h"

#include <cmath>
#include <cstdint>

namespace NativeUpscaler::Temporal {

// FidelityFX 2.4 creation flags. The six-image helper also translates HDR,
// depth inversion and automatic exposure to NGX feature flags.
constexpr uint32_t kHdr = 1, kInverted = 8, kInfinite = 16, kAutoExposure = 32, kDynamic = 64, kPerceptual = 256;
inline uint32_t DisplayFlags(uint32_t flags, bool fsr, bool srgb) {
	return (flags & ~(kHdr | kAutoExposure | kPerceptual)) | (fsr && srgb ? kPerceptual : 0u);
}

inline bool ValidOffsets(float x, float y, float mx, float my) {
	return std::isfinite(x) && std::isfinite(y) && std::fabs(x) <= 0.5f && std::fabs(y) <= 0.5f &&
	       std::isfinite(mx) && std::isfinite(my) && mx != 0 && my != 0;
}

using Texture = Libs::Graphics::ShaderTextureResource;
inline bool SingleView(const Texture& t, uint32_t w, uint32_t h) {
	return !t.IsNull() && t.Type() == Libs::Graphics::Prospero::ImageType::kColor2D && !t.BaseLevel() && !t.LastLevel() &&
	       !t.BaseArray5() && !t.Depth() && t.Width5() + 1u >= w && t.Height5() + 1u >= h;
}

inline bool GtaViews(const Texture& c, const Texture& d, const Texture& m, const Texture& o, uint32_t w, uint32_t h) {
	if (w < 32 || h < 18 || w > 2560 || h > 1440) return false;
	const Texture* views[] = {&c, &d, &m, &o};
	constexpr uint32_t formats[] = {71, 22, 29, 71};
	for (unsigned i = 0; i < 4; ++i) {
		const auto& t = *views[i];
		if (!SingleView(t, w, h) || t.Width5() + 1u != w || t.Height5() + 1u != h ||
		    static_cast<uint32_t>(t.Format()) != formats[i]) return false;
		for (unsigned j = 0; j < i; ++j) if (t.Base40() == views[j]->Base40()) return false;
	}
	return d.DstSelX() == 4 && m.DstSelX() == 4 && m.DstSelY() == 5;
}

// Track only frames actually handed to the helper. Missing one invocation
// breaks current -> previous reprojection even if the gap is less than 100 ms.
struct History {
	uint64_t source = 0, owner = 0;
	uint32_t width = 0, height = 0;
	double   time = 0;

	bool Reset(const History& next, bool requested) const {
		return requested || !source || next.source != source + 1 || owner != next.owner ||
		       width != next.width || height != next.height || next.time <= time || next.time - time > 0.1;
	}
	float FrameMs(double now) const {
		const double elapsed = now - time;
		return time > 0 && elapsed > 0.001 && elapsed < 0.1 ? static_cast<float>(elapsed * 1000) : 1000.0f / 60;
	}
};

} // namespace NativeUpscaler::Temporal
