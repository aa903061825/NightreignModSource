#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "EmoteGif.h"
#include <Windows.h>
#include <bcrypt.h>
#include <propvarutil.h>
#include <shlwapi.h>
#include <wincodec.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "propsys.lib")
#pragma comment(lib, "ole32.lib")

namespace ew::gif {
namespace {
template<class T> void Release(T*& p) noexcept { if (p) p->Release(); p = nullptr; }
struct Com {
    HRESULT hr;
    Com() noexcept : hr(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}
    ~Com() { if (SUCCEEDED(hr)) CoUninitialize(); }
};
unsigned ReadUInt(IWICMetadataQueryReader* reader, const wchar_t* name, unsigned fallback) noexcept {
    if (!reader) return fallback;
    PROPVARIANT value; PropVariantInit(&value);
    unsigned result = fallback;
    if (SUCCEEDED(reader->GetMetadataByName(name, &value))) {
        switch (value.vt) {
        case VT_UI1: result = value.bVal; break;
        case VT_UI2: result = value.uiVal; break;
        case VT_UI4: result = value.ulVal; break;
        case VT_BOOL: result = value.boolVal ? 1u : 0u; break;
        default: break;
        }
    }
    PropVariantClear(&value);
    return result;
}
// Teammates' stickers arrive as raw bytes from whoever is in the room. Letting WIC pick a decoder from the content hands
// them to any codec installed on this PC (TIFF, JPEG XR, HEIF, camera RAW...); only the four formats the sticker library
// takes are opened, each with its own decoder.
const GUID kContainerWebp = {0xe094b0e2, 0x67f2, 0x45b3, {0xb0, 0xea, 0x11, 0x53, 0x37, 0xca, 0x7c, 0xf3}}; // GUID_ContainerFormatWebp
const GUID* StickerContainer(const std::uint8_t* b, std::size_t n) noexcept {
    if (n >= 6 && (std::memcmp(b, "GIF87a", 6) == 0 || std::memcmp(b, "GIF89a", 6) == 0)) return &GUID_ContainerFormatGif;
    if (n >= 8 && std::memcmp(b, "\x89PNG\r\n\x1a\n", 8) == 0) return &GUID_ContainerFormatPng;
    if (n >= 3 && b[0] == 0xFF && b[1] == 0xD8 && b[2] == 0xFF) return &GUID_ContainerFormatJpeg;
    if (n >= 12 && std::memcmp(b, "RIFF", 4) == 0 && std::memcmp(b + 8, "WEBP", 4) == 0) return &kContainerWebp;
    return nullptr;
}
// Frame durations (ms) from the WebP container's ANMF chunks; the Windows codec reports none.
std::vector<unsigned> WebpDurations(const std::uint8_t* b, std::size_t n) {
    std::vector<unsigned> out;
    const auto le32 = [b](std::size_t at) { return static_cast<std::size_t>(b[at] | b[at + 1] << 8 | b[at + 2] << 16 | static_cast<std::uint32_t>(b[at + 3]) << 24); };
    if (n < 12) return out;
    const std::size_t end = std::min(n, 8 + le32(4));
    for (std::size_t at = 12; at + 8 <= end;) {
        const std::size_t size = le32(at + 4);
        if (size > end - at - 8) break;
        if (std::memcmp(b + at, "ANMF", 4) == 0 && size >= 16) out.push_back(b[at + 20] | b[at + 21] << 8 | b[at + 22] << 16);
        at += 8 + size + (size & 1);
    }
    return out;
}
// Straight-alpha source-over. GIF frames are binary alpha, PNG may be partial.
void Blend(std::uint8_t* dst, const std::uint8_t* src) noexcept {
    const unsigned a = src[3];
    if (a == 255) { std::memcpy(dst, src, 4); return; }
    if (a == 0) return;
    const float sa = a / 255.0f, da = dst[3] / 255.0f, oa = sa + da * (1 - sa);
    for (int c = 0; c < 3; ++c) dst[c] = static_cast<std::uint8_t>(std::lround((src[c] * sa + dst[c] * da * (1 - sa)) / oa));
    dst[3] = static_cast<std::uint8_t>(std::lround(oa * 255));
}
// Area-average downscale with premultiplied accumulation (no dark fringes).
void Downscale(const std::uint8_t* src, unsigned sw, unsigned sh, std::uint8_t* dst, unsigned dw, unsigned dh) noexcept {
    const float fx = static_cast<float>(sw) / dw, fy = static_cast<float>(sh) / dh;
    for (unsigned y = 0; y < dh; ++y) {
        const float y0 = y * fy, y1 = (y + 1) * fy;
        for (unsigned x = 0; x < dw; ++x) {
            const float x0 = x * fx, x1 = (x + 1) * fx;
            double r = 0, g = 0, b = 0, a = 0, w = 0;
            for (unsigned sy = static_cast<unsigned>(y0); sy < sh && sy < y1; ++sy) {
                const float wy = std::min<float>(sy + 1.0f, y1) - std::max<float>(static_cast<float>(sy), y0);
                if (wy <= 0) continue;
                for (unsigned sx = static_cast<unsigned>(x0); sx < sw && sx < x1; ++sx) {
                    const float wx = std::min<float>(sx + 1.0f, x1) - std::max<float>(static_cast<float>(sx), x0);
                    if (wx <= 0) continue;
                    const std::uint8_t* p = src + (static_cast<std::size_t>(sy) * sw + sx) * 4;
                    const double ww = static_cast<double>(wx) * wy, pa = p[3] / 255.0 * ww;
                    r += p[0] * pa; g += p[1] * pa; b += p[2] * pa; a += pa; w += ww;
                }
            }
            std::uint8_t* q = dst + (static_cast<std::size_t>(y) * dw + x) * 4;
            if (a <= 1e-9 || w <= 0) { q[0] = q[1] = q[2] = q[3] = 0; continue; }
            q[0] = static_cast<std::uint8_t>(std::clamp(r / a, 0.0, 255.0));
            q[1] = static_cast<std::uint8_t>(std::clamp(g / a, 0.0, 255.0));
            q[2] = static_cast<std::uint8_t>(std::clamp(b / a, 0.0, 255.0));
            q[3] = static_cast<std::uint8_t>(std::clamp(a / w * 255.0, 0.0, 255.0));
        }
    }
}
}

bool Decode(const void* data, std::size_t size, unsigned cell, Animation& out, std::string& reason) {
    out = {}; reason.clear();
    if (!data || size < 16) { reason = "empty"; return false; }
    if (size > MaximumFileBytes) { reason = "file_too_large"; return false; }
    const GUID* format = StickerContainer(static_cast<const std::uint8_t*>(data), size);
    if (!format) { reason = "unsupported_format"; return false; }
    if (cell < 16) cell = 16;
    Com com;
    IWICImagingFactory* factory = nullptr; IStream* stream = nullptr; IWICBitmapDecoder* decoder = nullptr;
    IWICMetadataQueryReader* global = nullptr;
    bool ok = false;
    do {
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) { reason = "wic_factory"; break; }
        stream = SHCreateMemStream(static_cast<const BYTE*>(data), static_cast<UINT>(size));
        if (!stream) { reason = "stream"; break; }
        // Windows' own GIF/PNG/JPEG decoders are preferred; WebP has no built-in one, so whichever is registered for it.
        if (FAILED(factory->CreateDecoder(*format, format == &kContainerWebp ? nullptr : &GUID_VendorMicrosoftBuiltIn, &decoder)) ||
            FAILED(decoder->Initialize(stream, WICDecodeMetadataCacheOnDemand))) { reason = "not_an_image"; break; }
        GUID container{};
        if (FAILED(decoder->GetContainerFormat(&container)) || container != *format) { reason = "not_an_image"; break; }
        const bool isGif = container == GUID_ContainerFormatGif;
        UINT frames = 0;
        if (FAILED(decoder->GetFrameCount(&frames)) || frames == 0) { reason = "no_frames"; break; }
        if (frames > MaximumSourceFrames) { reason = "too_many_frames"; break; }
        std::vector<unsigned> webpDelays;
        if (format == &kContainerWebp) { webpDelays = WebpDurations(static_cast<const std::uint8_t*>(data), size); if (webpDelays.size() != frames) webpDelays.clear(); }
        unsigned canvasW = 0, canvasH = 0;
        if (isGif && SUCCEEDED(decoder->GetMetadataQueryReader(&global))) {
            canvasW = ReadUInt(global, L"/logscrdesc/Width", 0);
            canvasH = ReadUInt(global, L"/logscrdesc/Height", 0);
        }
        if (!canvasW || !canvasH) {
            IWICBitmapFrameDecode* first = nullptr; UINT w = 0, h = 0;
            if (SUCCEEDED(decoder->GetFrame(0, &first))) (void)first->GetSize(&w, &h);
            Release(first); canvasW = w; canvasH = h;
        }
        if (!canvasW || !canvasH || canvasW > MaximumSourceDimension || canvasH > MaximumSourceDimension) { reason = "bad_dimensions"; break; }
        const float scale = std::min(1.0f, static_cast<float>(cell) / static_cast<float>(std::max(canvasW, canvasH)));
        const unsigned dw = std::max(1u, static_cast<unsigned>(std::lround(canvasW * scale)));
        const unsigned dh = std::max(1u, static_cast<unsigned>(std::lround(canvasH * scale)));
        // Merge consecutive source frames when there are too many for the GPU budget.
        const unsigned step = (frames + MaximumFrames - 1) / MaximumFrames;
        std::vector<std::uint8_t> canvas(static_cast<std::size_t>(canvasW) * canvasH * 4, 0), previous, pixels;
        out.width = dw; out.height = dh; out.sourceWidth = canvasW; out.sourceHeight = canvasH; out.sourceFrames = frames;
        out.rgba.reserve(static_cast<std::size_t>(dw) * dh * 4 * ((frames + step - 1) / step));
        unsigned pendingDelay = 0; bool failed = false;
        unsigned lastDisposal = 0, lastLeft = 0, lastTop = 0, lastW = 0, lastH = 0;
        for (UINT i = 0; i < frames && !failed; ++i) {
            IWICBitmapFrameDecode* frame = nullptr; IWICFormatConverter* converter = nullptr; IWICMetadataQueryReader* meta = nullptr;
            UINT fw = 0, fh = 0;
            if (FAILED(decoder->GetFrame(i, &frame)) || FAILED(frame->GetSize(&fw, &fh)) || !fw || !fh || fw > MaximumSourceDimension || fh > MaximumSourceDimension) {
                Release(frame); if (i == 0) { reason = "frame_decode"; failed = true; } break;
            }
            unsigned left = 0, top = 0, delay = 0, disposal = 0;
            if (isGif && SUCCEEDED(frame->GetMetadataQueryReader(&meta))) {
                left = ReadUInt(meta, L"/imgdesc/Left", 0); top = ReadUInt(meta, L"/imgdesc/Top", 0);
                delay = ReadUInt(meta, L"/grctlext/Delay", 0) * 10; disposal = ReadUInt(meta, L"/grctlext/Disposal", 0);
            }
            Release(meta);
            if (!webpDelays.empty()) delay = webpDelays[i];
            // Browsers treat 0/10 ms GIF delays as 100 ms; matching that keeps stickers recognizable.
            if (delay <= 10) delay = frames == 1 ? 0 : 100;
            // Apply the previous frame's disposal before drawing this one.
            if (i > 0 && lastDisposal == 2) {
                const unsigned x0 = std::min(lastLeft, canvasW), x1 = std::min(canvasW, lastLeft + lastW);
                for (unsigned y = lastTop; y < std::min(canvasH, lastTop + lastH); ++y)
                    if (x1 > x0) std::memset(canvas.data() + (static_cast<std::size_t>(y) * canvasW + x0) * 4, 0, static_cast<std::size_t>(x1 - x0) * 4);
            } else if (i > 0 && lastDisposal == 3 && !previous.empty()) canvas = previous;
            if (disposal == 3) previous = canvas;
            pixels.assign(static_cast<std::size_t>(fw) * fh * 4, 0);
            if (FAILED(factory->CreateFormatConverter(&converter)) ||
                FAILED(converter->Initialize(frame, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
                FAILED(converter->CopyPixels(nullptr, fw * 4, static_cast<UINT>(pixels.size()), pixels.data()))) {
                Release(converter); Release(frame); if (i == 0) { reason = "pixel_convert"; failed = true; } break;
            }
            Release(converter); Release(frame);
            // Only GIF frames are patches; the other decoders hand over whole composited frames, whose clear pixels must not
            // let the previous frame show through.
            if (!isGif) { left = top = 0; std::fill(canvas.begin(), canvas.end(), std::uint8_t{0}); }
            for (unsigned y = 0; y < fh; ++y) {
                const unsigned cy = top + y; if (cy >= canvasH) break;
                for (unsigned x = 0; x < fw; ++x) {
                    const unsigned cx = left + x; if (cx >= canvasW) break;
                    Blend(canvas.data() + (static_cast<std::size_t>(cy) * canvasW + cx) * 4, pixels.data() + (static_cast<std::size_t>(y) * fw + x) * 4);
                }
            }
            lastDisposal = disposal; lastLeft = left; lastTop = top; lastW = fw; lastH = fh;
            pendingDelay += delay;
            const bool emit = (i % step) == step - 1 || i + 1 == frames;
            if (!emit) continue;
            const std::size_t at = out.rgba.size();
            out.rgba.resize(at + static_cast<std::size_t>(dw) * dh * 4);
            if (dw == canvasW && dh == canvasH) std::memcpy(out.rgba.data() + at, canvas.data(), canvas.size());
            else Downscale(canvas.data(), canvasW, canvasH, out.rgba.data() + at, dw, dh);
            out.delaysMs.push_back(pendingDelay); out.totalMs += pendingDelay; pendingDelay = 0;
        }
        if (failed || out.delaysMs.empty()) { if (reason.empty()) reason = "no_frames"; break; }
        if (out.delaysMs.size() == 1) { out.delaysMs[0] = 0; out.totalMs = 0; }
        ok = true;
    } while (false);
    Release(global); Release(decoder); Release(stream); Release(factory);
    if (!ok) out = {};
    return ok;
}

namespace {
bool SetMeta(IWICMetadataQueryWriter* w, const wchar_t* name, VARTYPE vt, unsigned value) noexcept {
    PROPVARIANT v; PropVariantInit(&v); v.vt = vt;
    if (vt == VT_UI1) v.bVal = static_cast<UCHAR>(value); else if (vt == VT_UI2) v.uiVal = static_cast<USHORT>(value); else v.boolVal = value ? VARIANT_TRUE : VARIANT_FALSE;
    return SUCCEEDED(w->SetMetadataByName(name, &v));
}
bool SetBytes(IWICMetadataQueryWriter* w, const wchar_t* name, const void* bytes, ULONG count) noexcept {
    PROPVARIANT v; PropVariantInit(&v); v.vt = VT_UI1 | VT_VECTOR; v.caub.cElems = count; v.caub.pElems = static_cast<UCHAR*>(const_cast<void*>(bytes));
    return SUCCEEDED(w->SetMetadataByName(name, &v));
}
// Still -> 32-bit PNG; animation -> GIF with a palette per frame, every frame a whole canvas cleared before the next.
bool Encode(IWICImagingFactory* factory, const Animation& a, std::vector<std::uint8_t>& out, std::string& reason) {
    const bool gif = a.FrameCount() > 1;
    IStream* stream = SHCreateMemStream(nullptr, 0); IWICBitmapEncoder* encoder = nullptr; IWICMetadataQueryWriter* global = nullptr;
    bool ok = stream && SUCCEEDED(factory->CreateEncoder(gif ? GUID_ContainerFormatGif : GUID_ContainerFormatPng, &GUID_VendorMicrosoftBuiltIn, &encoder)) &&
        SUCCEEDED(encoder->Initialize(stream, WICBitmapEncoderNoCache));
    if (!ok) reason = "encoder";
    if (ok && gif) {
        static const char loop[] = "NETSCAPE2.0"; static const std::uint8_t forever[] = {3, 1, 0, 0, 0};
        ok = SUCCEEDED(encoder->GetMetadataQueryWriter(&global)) && SetBytes(global, L"/appext/Application", loop, 11) && SetBytes(global, L"/appext/Data", forever, 5);
        if (ok) { (void)SetMeta(global, L"/logscrdesc/Width", VT_UI2, a.width); (void)SetMeta(global, L"/logscrdesc/Height", VT_UI2, a.height); }
        if (!ok) reason = "gif_loop";
    }
    const UINT stride = a.width * 4, bytes = stride * a.height;
    std::vector<std::uint8_t> bgra(bytes);
    for (std::size_t i = 0; ok && i < a.FrameCount(); ++i) {
        std::memcpy(bgra.data(), a.Frame(i), bytes);
        for (std::size_t p = 0; p < bgra.size(); p += 4) std::swap(bgra[p], bgra[p + 2]);
        IWICBitmap* bitmap = nullptr; IWICBitmapFrameEncode* frame = nullptr; IWICPalette* palette = nullptr; IWICFormatConverter* indexed = nullptr;
        IWICMetadataQueryWriter* meta = nullptr;
        WICPixelFormatGUID format = gif ? GUID_WICPixelFormat8bppIndexed : GUID_WICPixelFormat32bppBGRA;
        ok = SUCCEEDED(factory->CreateBitmapFromMemory(a.width, a.height, GUID_WICPixelFormat32bppBGRA, stride, bytes, bgra.data(), &bitmap)) &&
            SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->SetSize(a.width, a.height)) &&
            SUCCEEDED(frame->SetPixelFormat(&format));
        if (ok && gif) {
            // Optimal 255 colours plus one clear entry; under half opacity becomes clear.
            WICColor colors[256]{}; UINT count = 0, clear = 256;
            ok = format == GUID_WICPixelFormat8bppIndexed && SUCCEEDED(factory->CreatePalette(&palette)) && SUCCEEDED(palette->InitializeFromBitmap(bitmap, 256, TRUE)) &&
                SUCCEEDED(palette->GetColors(256, colors, &count)) && SUCCEEDED(factory->CreateFormatConverter(&indexed)) &&
                SUCCEEDED(indexed->Initialize(bitmap, GUID_WICPixelFormat8bppIndexed, WICBitmapDitherTypeNone, palette, 50.0, WICBitmapPaletteTypeCustom)) &&
                SUCCEEDED(frame->SetPalette(palette)) && SUCCEEDED(frame->GetMetadataQueryWriter(&meta));
            for (UINT c = 0; ok && c < count && clear == 256; ++c) if ((colors[c] >> 24) == 0) clear = c;
            // GIF counts in 1/100 s; under 2 reads as 100 ms in browsers and in Decode.
            ok = ok && SetMeta(meta, L"/grctlext/Delay", VT_UI2, std::max(2u, (a.delaysMs[i] + 5) / 10)) && SetMeta(meta, L"/grctlext/Disposal", VT_UI1, 2) &&
                (clear == 256 || (SetMeta(meta, L"/grctlext/TransparencyFlag", VT_BOOL, 1) && SetMeta(meta, L"/grctlext/TransparentColorIndex", VT_UI1, clear))) &&
                SUCCEEDED(frame->WriteSource(indexed, nullptr));
        } else if (ok) ok = SUCCEEDED(frame->WriteSource(bitmap, nullptr));
        ok = ok && SUCCEEDED(frame->Commit());
        if (!ok && reason.empty()) reason = "encode_frame";
        Release(meta); Release(indexed); Release(palette); Release(frame); Release(bitmap);
    }
    STATSTG stat{};
    ok = ok && SUCCEEDED(encoder->Commit()) && SUCCEEDED(stream->Stat(&stat, STATFLAG_NONAME)) && stat.cbSize.QuadPart > 0 && stat.cbSize.QuadPart <= 64ull * 1024 * 1024;
    if (ok) {
        out.resize(static_cast<std::size_t>(stat.cbSize.QuadPart)); ULONG read = 0; LARGE_INTEGER zero{};
        ok = SUCCEEDED(stream->Seek(zero, STREAM_SEEK_SET, nullptr)) && SUCCEEDED(stream->Read(out.data(), static_cast<ULONG>(out.size()), &read)) && read == out.size();
    }
    if (!ok) { out.clear(); if (reason.empty()) reason = "encode_commit"; }
    Release(global); Release(encoder); Release(stream);
    return ok;
}
}

bool IsWebp(const void* data, std::size_t size) noexcept {
    return data && StickerContainer(static_cast<const std::uint8_t*>(data), size) == &kContainerWebp;
}
bool ConvertWebp(const void* data, std::size_t size, std::vector<std::uint8_t>& out, const wchar_t*& extension, std::string& reason) {
    out.clear(); extension = nullptr; reason.clear();
    if (!IsWebp(data, size)) { reason = "not_webp"; return false; }
    Com com;
    IWICImagingFactory* factory = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) { reason = "wic_factory"; return false; }
    bool ok = false;
    // Twice the wheel's 160 px cell first; smaller only when the GIF would not fit.
    for (unsigned cell : {320u, 240u, 160u}) {
        Animation a;
        if (!Decode(data, size, cell, a, reason) || !Encode(factory, a, out, reason)) break;
        if (out.size() <= MaximumFileBytes) { extension = a.FrameCount() > 1 ? L".gif" : L".png"; ok = true; break; }
        reason = "converted_too_large";
    }
    Release(factory);
    if (!ok) out.clear();
    return ok;
}

bool Sha256(const void* data, std::size_t size, Hash& out) noexcept {
    out = {};
    return BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, static_cast<PUCHAR>(const_cast<void*>(data)), static_cast<ULONG>(size), out.data(), static_cast<ULONG>(out.size())) >= 0;
}
std::string HashHex(const Hash& hash) {
    static const char* digits = "0123456789abcdef";
    std::string s; s.reserve(64);
    for (auto b : hash) { s.push_back(digits[b >> 4]); s.push_back(digits[b & 15]); }
    return s;
}
bool ParseHashHex(const char* text, Hash& out) noexcept {
    if (!text) return false;
    for (std::size_t i = 0; i < 32; ++i) {
        unsigned v = 0;
        for (int k = 0; k < 2; ++k) {
            const char c = text[i * 2 + k]; v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= static_cast<unsigned>(c - 'A' + 10);
            else return false;
        }
        out[i] = static_cast<std::uint8_t>(v);
    }
    return true;
}
std::size_t FrameAt(const std::uint32_t* delays, std::size_t count, std::uint32_t totalMs, std::uint64_t elapsedMs) noexcept {
    if (!delays || count <= 1 || totalMs == 0) return 0;
    std::uint64_t t = elapsedMs % totalMs;
    for (std::size_t i = 0; i < count; ++i) { if (t < delays[i]) return i; t -= delays[i]; }
    return count - 1;
}
std::size_t FrameAt(const Animation& a, std::uint64_t elapsedMs) noexcept {
    return FrameAt(a.delaysMs.data(), a.delaysMs.size(), a.totalMs, elapsedMs);
}
}
