#include "Picture.h"

#define NOMINMAX
#include <windows.h>
#include <wincodec.h>
#include <emmintrin.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

namespace titleart {
namespace {

template <class T> struct Com {
    T* p = nullptr;
    ~Com() { if (p) p->Release(); }
    T** operator&() { return &p; }
    T* operator->() const { return p; }
    operator T*() const { return p; }
};

// BT.601 全范围（JPEG 那样），定点 16 位。游戏按全范围显示标题视频：探针的校色块 Y 16 显示成 18、235 显示成 236，
// 纯红 (Y 81, Cr 240) 显示成 (239, 15, 15)。按有限范围编的话黑只能到 16，压暗压不下去。
inline uint8_t Y601(int r, int g, int b) { return uint8_t((19595 * r + 38470 * g + 7471 * b + 32768) >> 16); }
inline uint8_t Cb601(int r, int g, int b) { return uint8_t(std::min(255, (-11059 * r - 21709 * g + 32768 * b + (128 << 16) + 32768) >> 16)); }
inline uint8_t Cr601(int r, int g, int b) { return uint8_t(std::min(255, (32768 * r - 27439 * g - 5329 * b + (128 << 16) + 32768) >> 16)); }

}  // namespace

bool LoadPicture(const std::wstring& file, uint32_t cw, uint32_t ch, Picture& out, std::string& error) {
    const auto t0 = std::chrono::steady_clock::now();
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    std::vector<uint8_t> bgra;
    {
        Com<IWICImagingFactory> fac;
        Com<IWICBitmapDecoder> dec;
        Com<IWICBitmapFrameDecode> frame;
        Com<IWICFormatConverter> conv;
        Com<IWICBitmapScaler> scaler;
        Com<IWICBitmapClipper> clip;
        UINT iw = 0, ih = 0;
        HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&fac));
        if (SUCCEEDED(hr)) hr = fac->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec);
        if (SUCCEEDED(hr)) hr = dec->GetFrame(0, &frame);
        if (SUCCEEDED(hr)) hr = frame->GetSize(&iw, &ih);
        if (SUCCEEDED(hr) && (iw == 0 || ih == 0)) hr = E_FAIL;
        // 先转 BGRA 再缩放（有的解码器直接缩放会丢透明或出错）
        if (SUCCEEDED(hr)) hr = fac->CreateFormatConverter(&conv);
        if (SUCCEEDED(hr)) hr = conv->Initialize(frame, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom);
        const double scale = std::max(double(cw) / iw, double(ch) / ih);
        const UINT sw = std::max<UINT>(cw, UINT(std::ceil(iw * scale))), sh = std::max<UINT>(ch, UINT(std::ceil(ih * scale)));
        if (SUCCEEDED(hr)) hr = fac->CreateBitmapScaler(&scaler);
        if (SUCCEEDED(hr)) hr = scaler->Initialize(conv, sw, sh, WICBitmapInterpolationModeHighQualityCubic);
        if (SUCCEEDED(hr)) hr = fac->CreateBitmapClipper(&clip);
        const WICRect rect{ INT((sw - cw) / 2), INT((sh - ch) / 2), INT(cw), INT(ch) };
        if (SUCCEEDED(hr)) hr = clip->Initialize(scaler, &rect);
        if (SUCCEEDED(hr)) {
            bgra.resize(size_t(cw) * ch * 4);
            hr = clip->CopyPixels(nullptr, cw * 4, UINT(bgra.size()), bgra.data());
        }
        if (FAILED(hr)) {
            char buf[64];
            snprintf(buf, sizeof buf, "WIC 0x%08lx", hr);
            error = buf;
        }
    }
    if (SUCCEEDED(co)) CoUninitialize();
    if (!error.empty()) return false;

    // 半透明的图垫黑底
    out.y = { cw, ch, std::vector<uint8_t>(size_t(cw) * ch) };
    out.cb = { cw / 2, ch / 2, std::vector<uint8_t>(size_t(cw / 2) * (ch / 2)) };
    out.cr = { cw / 2, ch / 2, std::vector<uint8_t>(size_t(cw / 2) * (ch / 2)) };
    auto rgb = [&](uint32_t x, uint32_t r, int& R, int& G, int& B) {
        const uint8_t* p = &bgra[(size_t(r) * cw + x) * 4];
        const int a = p[3] + (p[3] >> 7);
        B = p[0] * a >> 8; G = p[1] * a >> 8; R = p[2] * a >> 8;
    };
    for (uint32_t r = 0; r < ch; r++) {
        uint8_t* yrow = &out.y.px[size_t(r) * cw];
        for (uint32_t x = 0; x < cw; x++) { int R, G, B; rgb(x, r, R, G, B); yrow[x] = Y601(R, G, B); }
    }
    for (uint32_t r = 0; r < ch / 2; r++) {
        for (uint32_t x = 0; x < cw / 2; x++) {
            int R = 0, G = 0, B = 0;
            for (int dy = 0; dy < 2; dy++) for (int dx = 0; dx < 2; dx++) { int r1, g1, b1; rgb(x * 2 + dx, r * 2 + dy, r1, g1, b1); R += r1; G += g1; B += b1; }
            out.cb.px[size_t(r) * (cw / 2) + x] = Cb601((R + 2) >> 2, (G + 2) >> 2, (B + 2) >> 2);
            out.cr.px[size_t(r) * (cw / 2) + x] = Cr601((R + 2) >> 2, (G + 2) >> 2, (B + 2) >> 2);
        }
    }
    // 菜单那块（画面中下，四周放出推移的余量）有多亮
    {
        uint32_t hist[256] = {}, n = 0;
        for (uint32_t r = uint32_t(ch * 0.62); r < uint32_t(ch * 0.95); r++)
            for (uint32_t x = uint32_t(cw * 0.32); x < uint32_t(cw * 0.68); x++, n++) hist[out.y.px[size_t(r) * cw + x]]++;
        uint32_t seen = 0, v = 0;
        while (v < 255 && (seen += hist[v]) < n * 3 / 4) v++;
        out.menu_luma = v;
    }
    out.file = file;
    out.load_ms =std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return true;
}

void Sample(const Plane& src, double ox, double oy, uint8_t* tmp, uint32_t tp, uint32_t w, uint32_t h, int alpha) {
    if (src.w < w || src.h < h || src.w < 2 || src.h < 2) return;
    ox = std::clamp(ox, 0.0, double(src.w - w));
    oy = std::clamp(oy, 0.0, double(src.h - h));
    int x0 = int(ox), y0 = int(oy);
    int ax = int(std::lround((ox - x0) * 256)), ay = int(std::lround((oy - y0) * 256));
    if (ax == 256) { ax = 0; x0++; }
    if (ay == 256) { ay = 0; y0++; }
    // 最右／最下一列没有下一个像素时不插值
    if (uint32_t(x0) + w >= src.w) { ax = 0; x0 = int(src.w - w); }
    if (uint32_t(y0) + h >= src.h) { ay = 0; y0 = int(src.h - h); }
    const __m128i zero = _mm_setzero_si128();
    const __m128i wx0 = _mm_set1_epi16(short(256 - ax)), wx1 = _mm_set1_epi16(short(ax));
    const __m128i wy0 = _mm_set1_epi16(short(256 - ay)), wy1 = _mm_set1_epi16(short(ay));
    const __m128i wa0 = _mm_set1_epi16(short(256 - alpha)), wa1 = _mm_set1_epi16(short(alpha));
    const bool blend = alpha < 256;
    for (uint32_t r = 0; r < h; r++) {
        const uint8_t* r0 = &src.px[size_t(y0 + r) * src.w + x0];
        const uint8_t* r1 = ay ? r0 + src.w : r0;
        uint8_t* d = tmp + size_t(r) * tp;
        uint32_t x = 0;
        if (!ax && !ay && !blend) { memcpy(d, r0, w); continue; }
        for (; x + 16 <= w && (!ax || x + 17 <= src.w - x0); x += 16) {
            auto row = [&](const uint8_t* p, __m128i& lo, __m128i& hi) {
                const __m128i a = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p + x));
                lo = _mm_unpacklo_epi8(a, zero); hi = _mm_unpackhi_epi8(a, zero);
                if (ax) {
                    const __m128i b = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p + x + 1));
                    lo = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(lo, wx0), _mm_mullo_epi16(_mm_unpacklo_epi8(b, zero), wx1)), 8);
                    hi = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(hi, wx0), _mm_mullo_epi16(_mm_unpackhi_epi8(b, zero), wx1)), 8);
                }
            };
            __m128i lo, hi;
            row(r0, lo, hi);
            if (ay) {
                __m128i lo1, hi1;
                row(r1, lo1, hi1);
                lo = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(lo, wy0), _mm_mullo_epi16(lo1, wy1)), 8);
                hi = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(hi, wy0), _mm_mullo_epi16(hi1, wy1)), 8);
            }
            if (blend) {
                const __m128i old = _mm_loadu_si128(reinterpret_cast<const __m128i*>(d + x));
                lo = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(_mm_unpacklo_epi8(old, zero), wa0), _mm_mullo_epi16(lo, wa1)), 8);
                hi = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(_mm_unpackhi_epi8(old, zero), wa0), _mm_mullo_epi16(hi, wa1)), 8);
            }
            _mm_storeu_si128(reinterpret_cast<__m128i*>(d + x), _mm_packus_epi16(lo, hi));
        }
        for (; x < w; x++) {
            const uint32_t xn = std::min<uint32_t>(x0 + x + 1, src.w - 1) - x0;
            const int a = (r0[x] * (256 - ax) + r0[xn] * ax) >> 8;
            const int b = (r1[x] * (256 - ax) + r1[xn] * ax) >> 8;
            int v = (a * (256 - ay) + b * ay) >> 8;
            if (blend) v = (d[x] * (256 - alpha) + v * alpha) >> 8;
            d[x] = uint8_t(v);
        }
    }
}

void Store(const uint8_t* tmp, uint32_t tp, const Target& dst) {
    for (uint32_t r = 0; r < dst.h; r++) memcpy(dst.px + size_t(r) * dst.pitch, tmp + size_t(r) * tp, dst.w);
}

// 形状
// 下面从 45% 渐暗到 85%（最多 0.75），菜单后面一团高斯（中心 0.5, 0.79，半宽 0.26 × 0.16），两者叠起来
void BuildMask(uint32_t w, uint32_t h, Mask& out) {
    auto smooth = [](double t) { t = std::clamp(t, 0.0, 1.0); return t * t * (3 - 2 * t); };
    auto rowPart = [&](double v, double& mb, double& gy) {
        mb = 0.75 * smooth((v - 0.45) / 0.4);
        const double dv = (v - 0.79) / 0.16;
        gy = std::exp(-dv * dv);
    };
    auto colPart = [](double u) { const double du = (u - 0.5) / 0.26; return std::exp(-du * du); };
    // 最暗的一列（正中）都不到半级的行不用管
    uint32_t top = 0;
    for (; top < h; top++) {
        double mb, gy;
        rowPart((top + 0.5) / h, mb, gy);
        if (1 - (1 - mb) * (1 - gy) >= 0.5 / 255) break;
    }
    top &= ~1u;
    out.w = w; out.h = h; out.top = top;
    out.y.assign(size_t(w) * (h - top), 0);
    out.c.assign(size_t(w / 2) * ((h - top) / 2), 0);
    auto fill = [&](uint8_t* dst, uint32_t pw, uint32_t r0, uint32_t r1, double sx, double sy, double off) {
        std::vector<double> gx(pw);
        for (uint32_t x = 0; x < pw; x++) gx[x] = colPart((x * sx + off) / w);
        for (uint32_t r = r0; r < r1; r++) {
            double mb, gy;
            rowPart((r * sy + off) / h, mb, gy);
            uint8_t* row = dst + size_t(r - r0) * pw;
            for (uint32_t x = 0; x < pw; x++) row[x] = uint8_t(std::lround(255 * (1 - (1 - mb) * (1 - gy * gx[x]))));
        }
    };
    fill(out.y.data(), w, top, h, 1, 1, 0.5);
    fill(out.c.data(), w / 2, top / 2, h / 2, 2, 2, 1.0);
}

double DarkFor(const Picture& pic, double shade) {
    // 原视频菜单那块显示成 5–10。暗条是盖在上面的约 60% 黑，底子要暗到这样才看不出来
    constexpr double kTarget = 8;
    const double need = pic.menu_luma > kTarget ? 1 - kTarget / pic.menu_luma : 0;
    return std::max(std::min(need, 0.95), 0.35 * std::clamp(shade, 0.0, 1.0));
}

// keep = 65535 - M × s（s 0–257）；Y' = Y·keep，C' = 128 + (C-128)·keep，都取整
void ApplyMask(uint8_t* y, uint32_t yp, uint8_t* cb, uint8_t* cr, uint32_t cp, const Mask& m, double strength) {
    const int s = std::clamp(int(std::lround(strength * 257)), 0, 257);
    if (!s || !m.w) return;
    const __m128i zero = _mm_setzero_si128(), ones = _mm_set1_epi16(-1), vs = _mm_set1_epi16(short(s));
    const __m128i c128 = _mm_set1_epi16(128), c64 = _mm_set1_epi16(64);
    auto keepOf = [&](const uint8_t* mp, __m128i& lo, __m128i& hi) {
        const __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(mp));
        lo = _mm_sub_epi16(ones, _mm_mullo_epi16(_mm_unpacklo_epi8(v, zero), vs));
        hi = _mm_sub_epi16(ones, _mm_mullo_epi16(_mm_unpackhi_epi8(v, zero), vs));
    };
    auto luma = [&](__m128i p, __m128i k) {   // Y<<8 × keep >> 16 = 8.8 定点
        return _mm_srli_epi16(_mm_add_epi16(_mm_mulhi_epu16(_mm_slli_epi16(p, 8), k), c128), 8);
    };
    auto chroma = [&](__m128i p, __m128i k) {   // 有符号：(C-128)<<8 × keep/2 >> 16 = 1.7 定点
        p = _mm_slli_epi16(_mm_sub_epi16(p, c128), 8);
        return _mm_add_epi16(_mm_srai_epi16(_mm_add_epi16(_mm_mulhi_epi16(p, _mm_srli_epi16(k, 1)), c64), 7), c128);
    };
    auto keep1 = [&](uint8_t mv) { return 65535 - mv * s; };
    for (uint32_t r = m.top; r < m.h; r++) {
        uint8_t* d = y + size_t(r) * yp;
        const uint8_t* mp = &m.y[size_t(r - m.top) * m.w];
        uint32_t x = 0;
        for (; x + 16 <= m.w; x += 16) {
            __m128i klo, khi;
            keepOf(mp + x, klo, khi);
            const __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(d + x));
            _mm_storeu_si128(reinterpret_cast<__m128i*>(d + x), _mm_packus_epi16(luma(_mm_unpacklo_epi8(v, zero), klo), luma(_mm_unpackhi_epi8(v, zero), khi)));
        }
        for (; x < m.w; x++) d[x] = uint8_t((((d[x] * keep1(mp[x])) >> 8) + 128) >> 8);
    }
    const uint32_t cw = m.w / 2;
    for (uint32_t r = m.top / 2; r < m.h / 2; r++) {
        const uint8_t* mp = &m.c[size_t(r - m.top / 2) * cw];
        for (uint8_t* plane : { cb, cr }) {
            uint8_t* d = plane + size_t(r) * cp;
            uint32_t x = 0;
            for (; x + 16 <= cw; x += 16) {
                __m128i klo, khi;
                keepOf(mp + x, klo, khi);
                const __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(d + x));
                _mm_storeu_si128(reinterpret_cast<__m128i*>(d + x), _mm_packus_epi16(chroma(_mm_unpacklo_epi8(v, zero), klo), chroma(_mm_unpackhi_epi8(v, zero), khi)));
            }
            for (; x < cw; x++) d[x] = uint8_t(128 + (((((d[x] - 128) * 256 * (keep1(mp[x]) >> 1)) >> 16) + 64) >> 7));
        }
    }
}

}  // namespace titleart
