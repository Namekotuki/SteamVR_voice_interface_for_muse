#pragma once
// sRGB -> linear conversion for overlay uploads on Linux/SteamOS.
//
// The software framebuffer (src/canvas.hpp palette, avatar image,
// laser/cursor art) holds display-ready sRGB-encoded values: the
// same values that look correct on Windows, where the D3D11
// R8G8B8A8_UNORM texture is submitted with ColorSpace_Auto and
// SteamVR treats it as gamma-encoded.
//
// On the Linux OpenGL import path that assumption broke twice:
// with ColorSpace_Auto (b11) and again with an explicit
// ColorSpace_Gamma declaration (b12), the standalone UI rendered
// much brighter / washed-out than Windows -- the signature of
// sRGB values being treated as linear and gamma-encoded a second
// time. The declaration is evidently not honoured on that path,
// so instead of declaring harder, the pixels themselves are
// converted to linear on upload and declared ColorSpace_Linear:
// whichever conversion SteamVR then applies to linear input
// lands back on the intended display values.
//
// The conversion is the exact piecewise sRGB EOTF (not a plain
// gamma-2.2 approximation) because the compositor's linear ->
// display step is sRGB-based; matching it makes the round trip
// land on the original palette values, especially in the dark
// navy background where gamma 2.2 and sRGB differ most in
// relative terms. A 256-entry LUT keeps it free at upload time:
// the GL path applies it in the same pass as the row flip, the
// SetOverlayRaw fallback in one extra pass over the frame.
//
// Alpha is NOT converted: it is coverage, not colour, and the
// framebuffer stores straight (non-premultiplied) alpha.
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace muse_voice {

// One sRGB-encoded channel value -> linear-light value, both
// 0..255. Exact sRGB EOTF:
//   c <= 0.04045 : c / 12.92
//   else         : ((c + 0.055) / 1.055) ^ 2.4
// Rounded to nearest; 0 -> 0 and 255 -> 255 exactly.
inline uint8_t srgbChannelToLinear(uint8_t v) {
    const double c = v / 255.0;
    const double lin = c <= 0.04045
                           ? c / 12.92
                           : std::pow((c + 0.055) / 1.055, 2.4);
    const long out = std::lround(lin * 255.0);
    if (out < 0) return 0;
    if (out > 255) return 255;
    return (uint8_t)out;
}

// Precomputed table for all 256 inputs; built once, then every
// upload is three table lookups per pixel.
inline const std::array<uint8_t, 256>& srgbToLinearLut() {
    static const std::array<uint8_t, 256> lut = [] {
        std::array<uint8_t, 256> t{};
        for (int i = 0; i < 256; ++i)
            t[(size_t)i] = srgbChannelToLinear((uint8_t)i);
        return t;
    }();
    return lut;
}

// Convert an RGBA buffer (4 bytes/pixel) from sRGB-encoded to
// linear values. src and dst may alias (in-place). Alpha bytes
// are copied unchanged.
inline void convertRgbaSrgbToLinear(const uint8_t* src,
                                    uint8_t* dst, size_t pixels) {
    const std::array<uint8_t, 256>& lut = srgbToLinearLut();
    for (size_t i = 0; i < pixels; ++i) {
        dst[i * 4 + 0] = lut[src[i * 4 + 0]];
        dst[i * 4 + 1] = lut[src[i * 4 + 1]];
        dst[i * 4 + 2] = lut[src[i * 4 + 2]];
        dst[i * 4 + 3] = src[i * 4 + 3];
    }
}

}  // namespace muse_voice
