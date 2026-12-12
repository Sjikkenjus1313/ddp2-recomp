#pragma once

#include "ddp2/qol.h"

#include <cstdint>

namespace ddp2 {

/// Apply a 2x real-time pixel enhancement filter from `src` (src_w x src_h ARGB8888)
/// into `dst` (2*src_w x 2*src_h ARGB8888), parallelized across a persistent worker thread.
/// Supported 2x filters: SharpBilinear (2x pixel-double for GPU linear), Scale2x, XbrLite2x, CrtPhosphor.
/// For SharpPixel, performs a crisp 2x nearest-neighbor copy.
void apply_graphics_filter_2x(GraphicsFilter filter,
                              const uint32_t* src,
                              int src_w,
                              int src_h,
                              uint32_t* dst);

} // namespace ddp2
