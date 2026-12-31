#pragma once

#include <stdbool.h>
#include <stdint.h>

// One 40 px capture indicator shared by LVGL and the panel's direct blits.
// Its lifetime is the SDK's actual mic flag, independent of page/voice mode.
enum { MO_MIC_X = 240, MO_MIC_Y = 46, MO_MIC_R = 20, MO_MIC_MINT = 0x7fb9 };

static inline void mo_capture_paint(uint8_t *dst, int stride, int x, int y,
                                    int w, int rows, bool swapped)
{
    if (x >= MO_MIC_X + MO_MIC_R || x + w <= MO_MIC_X - MO_MIC_R ||
        y >= MO_MIC_Y + MO_MIC_R || y + rows <= MO_MIC_Y - MO_MIC_R) return;
    // Half of the grille, cradle and stand. Bit zero is next to the axis.
    static const uint16_t glyph[] = {
        0x003, 0x00f, 0x01f, 0x01f, 0x01f, 0x01f, 0x01f,
        0x01f, 0x31f, 0x71f, 0x71f, 0x71f, 0x71f, 0x70f,
        0x383, 0x380, 0x1c0, 0x0f0, 0x07f, 0x03f, 0x00f,
        0x003, 0x003, 0x003, 0x003, 0x03f, 0x03f, 0x03f
    };
    int lo = x > MO_MIC_X - MO_MIC_R ? x : MO_MIC_X - MO_MIC_R;
    int hi = x + w < MO_MIC_X + MO_MIC_R ? x + w : MO_MIC_X + MO_MIC_R;
    int first = y > MO_MIC_Y - MO_MIC_R ? y : MO_MIC_Y - MO_MIC_R;
    int last = y + rows < MO_MIC_Y + MO_MIC_R ? y + rows : MO_MIC_Y + MO_MIC_R;
    for (int v = first; v < last; ++v) {
        int dy = 2 * (v - MO_MIC_Y) + 1;
        unsigned line = (unsigned)(v - MO_MIC_Y + 14);
        uint16_t bits = line < sizeof glyph / sizeof *glyph ? glyph[line] : 0;
        uint8_t *p = dst + (v - y) * stride + (lo - x) * 2;
        for (int u = lo; u < hi; ++u, p += 2) {
            int dx = 2 * (u - MO_MIC_X) + 1;
            if (dx * dx + dy * dy > 4 * MO_MIC_R * MO_MIC_R) continue;
            int bit = u < MO_MIC_X ? MO_MIC_X - u - 1 : u - MO_MIC_X;
            uint16_t px = bits & (1u << bit) ? MO_MIC_MINT : 0x18c4;
            p[swapped ? 0 : 1] = px >> 8;
            p[swapped ? 1 : 0] = (uint8_t)px;
        }
    }
}
