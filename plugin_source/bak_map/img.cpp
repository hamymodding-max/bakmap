/* img.cpp — the only place GDI+ is used: decode a PNG thumbnail and blit it.
   Win32's LoadImage cannot read PNG, and hand-rolling WIC/COM in C is far more
   code than this, so the image loader is a thin C++ TU called through extern "C".
   Every entry point is NULL-safe and returns failure rather than throwing. */
#include <windows.h>
#include <gdiplus.h>
#include "bak_image.h"

using namespace Gdiplus;

static ULONG_PTR g_token = 0;
static bool g_ok = false;

extern "C" int bakimg_init(void)
{
    if (g_ok) return 1;
    GdiplusStartupInput in;
    Status st = GdiplusStartup(&g_token, &in, NULL);
    g_ok = (st == Ok);
    return g_ok ? 1 : 0;
}

extern "C" void *bakimg_load(const char *utf8Path)
{
    if (!g_ok || !utf8Path || !utf8Path[0]) return NULL;
    WCHAR wpath[MAX_PATH];
    if (MultiByteToWideChar(CP_UTF8, 0, utf8Path, -1, wpath, MAX_PATH) <= 0) return NULL;
    Bitmap *bmp = Bitmap::FromFile(wpath, FALSE);
    if (!bmp || bmp->GetLastStatus() != Ok) { delete bmp; return NULL; }
    return (void *)bmp;
}

extern "C" void bakimg_size(void *img, int *w, int *h)
{
    Bitmap *b = (Bitmap *)img;
    if (w) *w = 0;
    if (h) *h = 0;
    if (!b) return;
    if (w) *w = (int)b->GetWidth();
    if (h) *h = (int)b->GetHeight();
}

/* aspect-preserving centred blit into the given box */
extern "C" void bakimg_draw(void *img, void *hdcv, int x, int y, int w, int h)
{
    Bitmap *b = (Bitmap *)img;
    if (!g_ok || !b || w <= 0 || h <= 0) return;
    Graphics g((HDC)hdcv);
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    UINT bw = b->GetWidth(), bh = b->GetHeight();
    if (!bw || !bh) return;
    float s = (float)w / (float)bw;
    float sy = (float)h / (float)bh;
    if (sy < s) s = sy;
    int dw = (int)(bw * s + 0.5f), dh = (int)(bh * s + 0.5f);
    Rect dest(x + (w - dw) / 2, y + (h - dh) / 2, dw, dh);
    g.DrawImage(b, dest, 0, 0, (INT)bw, (INT)bh, UnitPixel);
}

extern "C" void bakimg_free(void *img)
{
    delete (Bitmap *)img;
}
