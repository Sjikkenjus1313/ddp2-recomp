#include "ddp2/gfx_filter.h"

#include <algorithm>
#include <condition_variable>
#include <cstdlib>
#include <mutex>
#include <thread>

namespace ddp2 {

namespace {

// Ultra-fast zero-division perceptual color distance (weighted RGB approximation of YUV)
inline int color_diff_fast(uint32_t c1, uint32_t c2) {
    if (c1 == c2) return 0;
    const int dr = std::abs(static_cast<int>((c1 >> 16) & 0xFFu) - static_cast<int>((c2 >> 16) & 0xFFu));
    const int dg = std::abs(static_cast<int>((c1 >>  8) & 0xFFu) - static_cast<int>((c2 >>  8) & 0xFFu));
    const int db = std::abs(static_cast<int>((c1      ) & 0xFFu) - static_cast<int>((c2      ) & 0xFFu));
    return dr * 3 + dg * 4 + db * 2;
}

inline uint32_t blend_25_75(uint32_t a, uint32_t b) {
    const uint32_t rb = (((a & 0x00FF00FFu) + 3u * (b & 0x00FF00FFu)) >> 2) & 0x00FF00FFu;
    const uint32_t g  = (((a & 0x0000FF00u) + 3u * (b & 0x0000FF00u)) >> 2) & 0x0000FF00u;
    return 0xFF000000u | rb | g;
}

inline uint32_t blend_50_50(uint32_t a, uint32_t b) {
    return 0xFF000000u | (((a & 0x00FEFEFEu) + (b & 0x00FEFEFEu)) >> 1);
}

inline uint32_t scale_rgb_fast(uint32_t c, int mr, int mg, int mb, int add_bloom) {
    int r = ((static_cast<int>((c >> 16) & 0xFFu) * mr) >> 8) + add_bloom;
    int g = ((static_cast<int>((c >>  8) & 0xFFu) * mg) >> 8) + add_bloom;
    int b = ((static_cast<int>((c      ) & 0xFFu) * mb) >> 8) + add_bloom;
    if (r > 255) r = 255;
    if (g > 255) g = 255;
    if (b > 255) b = 255;
    return 0xFF000000u | (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(b);
}

inline int pixel_luma_fast(uint32_t c) {
    const int r = static_cast<int>((c >> 16) & 0xFFu);
    const int g = static_cast<int>((c >>  8) & 0xFFu);
    const int b = static_cast<int>(c & 0xFFu);
    return (r + g + g + b) >> 2;
}

void run_nearest_2x_rows(const uint32_t* __restrict src, int w, int /*h*/, uint32_t* __restrict dst, int y0, int y1) {
    const int dw = w * 2;
    for (int y = y0; y < y1; ++y) {
        const uint32_t* srow = src + y * w;
        uint32_t* d0 = dst + (y * 2) * dw;
        uint32_t* d1 = d0 + dw;
        for (int x = 0; x < w; ++x) {
            const uint32_t p = srow[x];
            d0[x * 2]     = p;
            d0[x * 2 + 1] = p;
            d1[x * 2]     = p;
            d1[x * 2 + 1] = p;
        }
    }
}

void run_scale2x_rows(const uint32_t* __restrict src, int w, int h, uint32_t* __restrict dst, int y0, int y1) {
    const int dw = w * 2;
    for (int y = y0; y < y1; ++y) {
        const int ym = (y > 0) ? (y - 1) : 0;
        const int yp = (y + 1 < h) ? (y + 1) : (h - 1);
        const uint32_t* r_up = src + ym * w;
        const uint32_t* r_c  = src + y  * w;
        const uint32_t* r_dn = src + yp * w;
        uint32_t* d0 = dst + (y * 2) * dw;
        uint32_t* d1 = d0 + dw;

        for (int x = 0; x < w; ++x) {
            const uint32_t E = r_c[x];
            const uint32_t B = r_up[x];
            const uint32_t H = r_dn[x];
            if (B == H) {
                d0[x * 2] = d0[x * 2 + 1] = d1[x * 2] = d1[x * 2 + 1] = E;
                continue;
            }
            const int xm = (x > 0) ? (x - 1) : 0;
            const int xp = (x + 1 < w) ? (x + 1) : (w - 1);
            const uint32_t D = r_c[xm];
            const uint32_t F = r_c[xp];
            if (D == F) {
                d0[x * 2] = d0[x * 2 + 1] = d1[x * 2] = d1[x * 2 + 1] = E;
                continue;
            }
            d0[x * 2]     = (D == B) ? D : E;
            d0[x * 2 + 1] = (B == F) ? F : E;
            d1[x * 2]     = (D == H) ? D : E;
            d1[x * 2 + 1] = (H == F) ? F : E;
        }
    }
}

void run_xbr_lite_2x_rows(const uint32_t* __restrict src, int w, int h, uint32_t* __restrict dst, int y0, int y1) {
    const int dw = w * 2;
    constexpr int kEqThresh = 90;

    for (int y = y0; y < y1; ++y) {
        const int ym = (y > 0) ? (y - 1) : 0;
        const int yp = (y + 1 < h) ? (y + 1) : (h - 1);
        const uint32_t* r_up = src + ym * w;
        const uint32_t* r_c  = src + y  * w;
        const uint32_t* r_dn = src + yp * w;
        uint32_t* d0 = dst + (y * 2) * dw;
        uint32_t* d1 = d0 + dw;

        for (int x = 0; x < w; ++x) {
            const uint32_t E = r_c[x];
            const uint32_t B = r_up[x];
            const uint32_t H = r_dn[x];
            if (B == H) {
                d0[x * 2] = d0[x * 2 + 1] = d1[x * 2] = d1[x * 2 + 1] = E;
                continue;
            }
            const int xm = (x > 0) ? (x - 1) : 0;
            const int xp = (x + 1 < w) ? (x + 1) : (w - 1);
            const uint32_t D = r_c[xm];
            const uint32_t F = r_c[xp];
            if (D == F) {
                d0[x * 2] = d0[x * 2 + 1] = d1[x * 2] = d1[x * 2 + 1] = E;
                continue;
            }

            if (color_diff_fast(B, H) <= kEqThresh || color_diff_fast(D, F) <= kEqThresh) {
                d0[x * 2] = d0[x * 2 + 1] = d1[x * 2] = d1[x * 2 + 1] = E;
                continue;
            }

            uint32_t e0 = E, e1 = E, e2 = E, e3 = E;
            const uint32_t A = r_up[xm], C = r_up[xp];
            const uint32_t G = r_dn[xm], I = r_dn[xp];

            if (color_diff_fast(D, B) <= kEqThresh) {
                const int w_edge = color_diff_fast(E, C) + color_diff_fast(E, G);
                const int w_diag = color_diff_fast(D, A) + color_diff_fast(B, A);
                const uint32_t edge_col = blend_50_50(D, B);
                e0 = (w_edge < w_diag) ? blend_25_75(E, edge_col) : blend_50_50(E, edge_col);
            }
            if (color_diff_fast(B, F) <= kEqThresh) {
                const int w_edge = color_diff_fast(E, A) + color_diff_fast(E, I);
                const int w_diag = color_diff_fast(B, C) + color_diff_fast(F, C);
                const uint32_t edge_col = blend_50_50(B, F);
                e1 = (w_edge < w_diag) ? blend_25_75(E, edge_col) : blend_50_50(E, edge_col);
            }
            if (color_diff_fast(D, H) <= kEqThresh) {
                const int w_edge = color_diff_fast(E, A) + color_diff_fast(E, I);
                const int w_diag = color_diff_fast(D, G) + color_diff_fast(H, G);
                const uint32_t edge_col = blend_50_50(D, H);
                e2 = (w_edge < w_diag) ? blend_25_75(E, edge_col) : blend_50_50(E, edge_col);
            }
            if (color_diff_fast(H, F) <= kEqThresh) {
                const int w_edge = color_diff_fast(E, C) + color_diff_fast(E, G);
                const int w_diag = color_diff_fast(H, I) + color_diff_fast(F, I);
                const uint32_t edge_col = blend_50_50(H, F);
                e3 = (w_edge < w_diag) ? blend_25_75(E, edge_col) : blend_50_50(E, edge_col);
            }

            d0[x * 2]     = e0;
            d0[x * 2 + 1] = e1;
            d1[x * 2]     = e2;
            d1[x * 2 + 1] = e3;
        }
    }
}

void run_crt_phosphor_2x_rows(const uint32_t* __restrict src, int w, int /*h*/, uint32_t* __restrict dst, int y0, int y1) {
    const int dw = w * 2;
    for (int y = y0; y < y1; ++y) {
        const uint32_t* r_c = src + y * w;
        uint32_t* d0 = dst + (y * 2) * dw;
        uint32_t* d1 = d0 + dw;

        int l_prev = pixel_luma_fast(r_c[0]);
        int l_curr = l_prev;
        for (int x = 0; x < w; ++x) {
            const uint32_t c = r_c[x];
            const int l_next = (x + 1 < w) ? pixel_luma_fast(r_c[x + 1]) : l_curr;
            const int l_nbr  = (l_prev > l_next) ? l_prev : l_next;
            const int bloom  = (l_nbr > 190) ? ((l_nbr - 190) >> 2) : 0;

            const int sl_gain = 166 + (l_curr >> 2); // 166..229 / 256
            d0[x * 2]     = scale_rgb_fast(c, 270, 252, 240, bloom);
            d0[x * 2 + 1] = scale_rgb_fast(c, 242, 266, 272, bloom);
            d1[x * 2]     = scale_rgb_fast(c, sl_gain + 6, sl_gain, sl_gain - 6, bloom >> 1);
            d1[x * 2 + 1] = scale_rgb_fast(c, sl_gain - 6, sl_gain + 4, sl_gain + 8, bloom >> 1);

            l_prev = l_curr;
            l_curr = l_next;
        }
    }
}

void dispatch_rows(GraphicsFilter filter, const uint32_t* src, int w, int h, uint32_t* dst, int y0, int y1) {
    switch (filter) {
        case GraphicsFilter::SharpPixel:
        case GraphicsFilter::SharpBilinear: run_nearest_2x_rows(src, w, h, dst, y0, y1); break;
        case GraphicsFilter::Scale2x:       run_scale2x_rows(src, w, h, dst, y0, y1); break;
        case GraphicsFilter::XbrLite2x:     run_xbr_lite_2x_rows(src, w, h, dst, y0, y1); break;
        case GraphicsFilter::CrtPhosphor:   run_crt_phosphor_2x_rows(src, w, h, dst, y0, y1); break;
    }
}

// Persistent single helper worker thread: cuts 2x HD filter time in half with zero per-frame spawn overhead
class FilterWorker {
public:
    FilterWorker() : worker_([this]() { loop(); }) {}
    ~FilterWorker() {
        {
            std::lock_guard<std::mutex> lk(mu_);
            stop_ = true;
        }
        cv_work_.notify_one();
        if (worker_.joinable()) worker_.join();
    }

    void run_parallel(GraphicsFilter filter, const uint32_t* src, int w, int h, uint32_t* dst) {
        const int mid = h / 2;
        {
            std::lock_guard<std::mutex> lk(mu_);
            job_filter_ = filter;
            job_src_ = src;
            job_w_ = w;
            job_h_ = h;
            job_dst_ = dst;
            job_y0_ = mid;
            job_y1_ = h;
            busy_ = true;
            ++gen_;
        }
        cv_work_.notify_one();

        // Main thread processes top half concurrently
        dispatch_rows(filter, src, w, h, dst, 0, mid);

        std::unique_lock<std::mutex> lk(mu_);
        cv_done_.wait(lk, [this]() { return !busy_; });
    }

private:
    void loop() {
        uint64_t seen = 0;
        for (;;) {
            GraphicsFilter f{};
            const uint32_t* s = nullptr;
            uint32_t* d = nullptr;
            int w = 0, h = 0, y0 = 0, y1 = 0;
            {
                std::unique_lock<std::mutex> lk(mu_);
                cv_work_.wait(lk, [this, seen]() { return stop_ || gen_ != seen; });
                if (stop_) return;
                seen = gen_;
                f = job_filter_; s = job_src_; d = job_dst_;
                w = job_w_; h = job_h_; y0 = job_y0_; y1 = job_y1_;
            }
            dispatch_rows(f, s, w, h, d, y0, y1);
            {
                std::lock_guard<std::mutex> lk(mu_);
                busy_ = false;
            }
            cv_done_.notify_one();
        }
    }

    std::mutex mu_;
    std::condition_variable cv_work_;
    std::condition_variable cv_done_;
    bool stop_ = false;
    bool busy_ = false;
    uint64_t gen_ = 0;
    GraphicsFilter job_filter_ = GraphicsFilter::SharpPixel;
    const uint32_t* job_src_ = nullptr;
    uint32_t* job_dst_ = nullptr;
    int job_w_ = 0, job_h_ = 0, job_y0_ = 0, job_y1_ = 0;
    std::thread worker_;
};

} // namespace

void apply_graphics_filter_2x(GraphicsFilter filter,
                              const uint32_t* src,
                              int src_w,
                              int src_h,
                              uint32_t* dst) {
    if (!src || !dst || src_w <= 0 || src_h <= 0) return;

    // Parallelize non-trivial 2x frames across 2 threads; tiny unit-test buffers run inline
    if (src_h >= 64 && filter != GraphicsFilter::SharpPixel && filter != GraphicsFilter::SharpBilinear) {
        static FilterWorker s_worker;
        s_worker.run_parallel(filter, src, src_w, src_h, dst);
        return;
    }
    dispatch_rows(filter, src, src_w, src_h, dst, 0, src_h);
}

} // namespace ddp2
