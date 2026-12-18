// 标题背景用的图：WIC 读进来，按视频画面铺满（cover，居中裁），转成 YUV420（BT.601 全范围，游戏就是这么显示的），
// 取它的一块（可以带小数偏移）、压暗菜单那块，再写到 Bink 的平面里。推移只平移，每帧权重一样，所以双线性很便宜（SSE2，一次 16 个像素）。
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace titleart {

struct Plane {
    uint32_t w = 0, h = 0;
    std::vector<uint8_t> px;
};

struct Picture {
    Plane y, cb, cr;          // y: 画布大小；cb/cr: 一半
    std::wstring file;
    double load_ms = 0;
    double menu_luma = 0;     // 菜单那块（含推移余量）亮度 Y 的 75 分位
};

// 读图并铺满 canvas_w × canvas_h（canvas 比视频大 margin 倍，留出推移的余量）。失败返回 false（解不了的格式、文件没了）。
bool LoadPicture(const std::wstring& file, uint32_t canvas_w, uint32_t canvas_h, Picture& out, std::string& error);

// 压暗：标题菜单自带上下两条暗条（原视频那里几乎全黑，看不出来），亮一点的图上会露出来。
// 形状 M（0–255）= 下面渐暗 + 菜单后面一团高斯，固定在画面上（不跟着推移）；只存有压暗的行（top 起）。
struct Mask {
    uint32_t w = 0, h = 0, top = 0;
    std::vector<uint8_t> y, c;   // c: 色度平面那么大
};
void BuildMask(uint32_t w, uint32_t h, Mask& out);

// 每张图压多少（0–1）：菜单那块压到原视频那么暗；shade 是下限（启动器首页的压暗）。
double DarkFor(const Picture& pic, double shade);

// tmp 里的一帧按 M × strength 压暗（我们自己的内存，可读）
void ApplyMask(uint8_t* y, uint32_t y_pitch, uint8_t* cb, uint8_t* cr, uint32_t c_pitch, const Mask& mask, double strength);

// 目标平面（游戏给 Bink 的缓冲，可能是写合并内存：只写不读）
struct Target {
    uint8_t* px;
    uint32_t pitch, w, h;
};

// 从 src 的 (ox, oy)（像素，可带小数）取 dst.w × dst.h 写进 tmp（我们自己的内存）。
// alpha < 256 时和 tmp 里已有的按 alpha 混合（淡入）。
void Sample(const Plane& src, double ox, double oy, uint8_t* tmp, uint32_t tmp_pitch, uint32_t w, uint32_t h, int alpha);

// tmp → 游戏的平面，按行拷
void Store(const uint8_t* tmp, uint32_t tmp_pitch, const Target& dst);

}  // namespace titleart
